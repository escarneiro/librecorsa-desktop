/**
 * The trace file: a table of doubles, one row per physics tick, that the C++ port is compared with (README.md beside
 * this file has the layout). Nothing in it depends on when it was recorded, so two recordings of the same physics on the
 * same Node are the same bytes.
 */
import { readFileSync, writeFileSync } from "node:fs";
import { endianness } from "node:os";

const MAGIC = "LCTRACE1";
const PREFIX_BYTES = 12;

/** "bool" is 0 or 1; "string" is an index into the header's `strings`; absent values are NaN in every kind */
export type ColumnKind = "number" | "bool" | "string";

export interface TraceColumn {
  name: string;
  kind: ColumnKind;
}

export interface TraceInfo {
  scenario: string;
  description: string;
  car: string;
  ground: string;
  /** Simulated time between rows (s) */
  tickS: number;
  /** `PHYSICS_VERSION` of the web game the trace is from */
  physicsVersion: number;
  /** The JavaScript engine's maths is part of the result */
  node: string;
  v8: string;
}

export interface TraceHeader extends TraceInfo {
  rows: number;
  /** Columns that hold one value from the first row to the last, stored once */
  constants: TraceColumn[];
  /** The columns of the rows */
  columns: TraceColumn[];
  strings: string[];
}

export interface Trace {
  header: TraceHeader;
  /** The constants' values, then row after row, `columns.length` doubles each */
  data: Float64Array;
}

const doublesIn = (h: TraceHeader): number => h.constants.length + h.rows * h.columns.length;

/** A trace from whole rows of `columns`: those that never change, to the bit, become constants */
export function packTrace(info: TraceInfo, columns: readonly TraceColumn[], rows: readonly Float64Array[], strings: string[]): Trace {
  const varies = columns.map((_, c) => rows.some((r) => !Object.is(r[c], rows[0][c])));
  const constant = columns.flatMap((_, c) => (varies[c] ? [] : [c]));
  const varying = columns.flatMap((_, c) => (varies[c] ? [c] : []));
  const header: TraceHeader = { ...info, rows: rows.length, constants: constant.map((c) => columns[c]), columns: varying.map((c) => columns[c]), strings };
  const data = new Float64Array(doublesIn(header));
  let at = 0;
  for (const c of constant) data[at++] = rows[0][c];
  for (const row of rows) for (const c of varying) data[at++] = row[c];
  return { header, data };
}

export function encodeTrace({ header, data }: Trace): Buffer {
  if (endianness() !== "LE") throw new Error("Traces are little-endian: record them on a little-endian computer");
  if (data.length !== doublesIn(header)) throw new Error("Trace data doesn't fit its header");
  // Spaces after the JSON put the doubles on an 8-byte boundary, so a reader can map the file
  let json = JSON.stringify(header);
  const bytes = PREFIX_BYTES + Buffer.byteLength(json);
  json += " ".repeat((8 - (bytes % 8)) % 8);
  const head = Buffer.alloc(PREFIX_BYTES);
  head.write(MAGIC, 0, "latin1");
  head.writeUInt32LE(Buffer.byteLength(json), 8);
  return Buffer.concat([head, Buffer.from(json), Buffer.from(data.buffer, data.byteOffset, data.byteLength)]);
}

export function decodeTrace(file: Buffer): Trace {
  if (file.length < PREFIX_BYTES || file.toString("latin1", 0, 8) !== MAGIC) throw new Error("Not a trace file");
  const dataAt = PREFIX_BYTES + file.readUInt32LE(8);
  const header = JSON.parse(file.toString("utf8", PREFIX_BYTES, dataAt)) as TraceHeader;
  const count = doublesIn(header);
  if (file.length !== dataAt + count * 8) throw new Error("Trace file cut short or too long");
  const bytes = new Uint8Array(file.subarray(dataAt));
  return { header, data: new Float64Array(bytes.buffer, 0, count) };
}

export const writeTrace = (path: string, trace: Trace): void => writeFileSync(path, encodeTrace(trace));
export const readTrace = (path: string): Trace => decodeTrace(readFileSync(path));

/** One column's values, for checks */
export function columnOf({ header, data }: Trace, name: string): Float64Array {
  const constant = header.constants.findIndex((c) => c.name === name);
  if (constant >= 0) return new Float64Array(header.rows).fill(data[constant]);
  const at = header.columns.findIndex((c) => c.name === name);
  if (at < 0) throw new Error(`No column ${name}`);
  return Float64Array.from({ length: header.rows }, (_, r) => data[header.constants.length + r * header.columns.length + at]);
}

/** Where two traces of one scenario first part, in words */
export function firstDifference(a: Trace, b: Trace): string {
  const names = (t: Trace): string => [...t.header.constants, ...t.header.columns].map((c) => c.name).sort().join();
  if (names(a) !== names(b)) return "they record different fields";
  const rows = Math.min(a.header.rows, b.header.rows);
  let first = { row: rows, name: "", was: 0, now: 0 };
  for (const { name } of [...a.header.columns, ...b.header.columns]) {
    const [x, y] = [columnOf(a, name), columnOf(b, name)];
    const row = x.findIndex((v, i) => i < first.row && !Object.is(v, y[i]));
    if (row >= 0) first = { row, name, was: x[row], now: y[row] };
  }
  for (const { name } of a.header.constants) {
    const [was, now] = [columnOf(a, name)[0], columnOf(b, name)[0]];
    if (first.row > 0 && !Object.is(was, now)) first = { row: 0, name, was, now };
  }
  if (first.name) return `row ${first.row} (${(first.row * a.header.tickS).toFixed(3)} s), ${first.name}: ${first.was} then, ${first.now} now`;
  if (a.header.rows !== b.header.rows) return `${a.header.rows} rows then, ${b.header.rows} now`;
  return "the same values, but another header (Node or physics version, column order)";
}
