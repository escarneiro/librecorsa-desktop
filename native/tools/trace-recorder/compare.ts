/**
 * Compares two traces and says where they part: the first step, the fields, and by how much.
 *
 *   npx tsx native/tools/trace-recorder/compare.ts [--only wheel.LF.] [--limit 20] expected.lctrace actual.lctrace
 *
 * Fields are matched by name and compared to the last bit: -0 is not 0, and absent (NaN) equals absent. Those that only
 * one trace has are listed but are not a difference, so that a port which isn't finished can be compared.
 * Exit code: 0 the same, 1 different, 2 not comparable.
 */
import { parseArgs } from "node:util";
import { readTrace, type Trace, type TraceColumn } from "./trace-format";

const SAME = 0;
const DIFFERENT = 1;
const UNUSABLE = 2;

type Value = number | boolean | string | null;

/** A column as its values, whether the file keeps it in rows or once */
function fieldReader({ header, data }: Trace, name: string): ((row: number) => Value) | null {
  const meaning = ({ kind }: TraceColumn, v: number): Value => {
    if (Number.isNaN(v)) return null;
    if (kind === "bool") return v !== 0;
    if (kind === "number") return v;
    // Each trace numbers its words itself
    const word = header.strings[v];
    if (word === undefined) throw new Error(`${name} has no word number ${v}`);
    return word;
  };
  const constant = header.constants.findIndex((c) => c.name === name);
  if (constant >= 0) return () => meaning(header.constants[constant], data[constant]);
  const at = header.columns.findIndex((c) => c.name === name);
  if (at < 0) return null;
  const first = header.constants.length + at;
  return (row) => meaning(header.columns[at], data[first + row * header.columns.length]);
}

const bits = new DataView(new ArrayBuffer(8));
/** A double's place among all doubles in order, both zeros at 0 */
const placeOf = (v: number): bigint => {
  bits.setFloat64(0, Math.abs(v));
  const n = bits.getBigInt64(0);
  return v < 0 ? -n : n;
};
const ulpsBetween = (a: number, b: number): bigint => {
  const d = placeOf(a) - placeOf(b);
  return d < 0n ? -d : d;
};

interface Difference {
  name: string;
  row: number;
  expected: Value;
  actual: Value;
  /** The largest over all rows, numbers only */
  largest: number;
  largestRow: number;
  rows: number;
}

function compareField(name: string, expected: (row: number) => Value, actual: (row: number) => Value, rows: number): Difference | null {
  let found: Difference | null = null;
  for (let row = 0; row < rows; row++) {
    const a = expected(row);
    const b = actual(row);
    if (Object.is(a, b)) continue;
    found ??= { name, row, expected: a, actual: b, largest: 0, largestRow: row, rows: 0 };
    found.rows++;
    const size = typeof a === "number" && typeof b === "number" ? Math.abs(b - a) : 0;
    if (size > found.largest) {
      found.largest = size;
      found.largestRow = row;
    }
  }
  return found;
}

const show = (v: Value): string => (v === null ? "absent" : Object.is(v, -0) ? "-0" : String(v));

function sizeOf({ expected: a, actual: b }: Difference): string {
  if (typeof a !== "number" || typeof b !== "number") return "";
  if (a === b) return " (only the sign of zero)";
  return Number.isFinite(b - a) ? ` (off by ${Math.abs(b - a).toPrecision(3)}, ${ulpsBetween(a, b)} ulp)` : "";
}

function main(): number {
  const { values, positionals } = parseArgs({
    options: { only: { type: "string", multiple: true, default: [] }, limit: { type: "string", default: "20" } },
    allowPositionals: true,
  });
  const limit = Number(values.limit);
  if (positionals.length !== 2 || !Number.isInteger(limit) || limit < 1) throw new Error("usage: compare.ts [--only PREFIX]... [--limit N] expected.lctrace actual.lctrace");
  const [expected, actual] = positionals.map(readTrace);
  const [was, now] = [expected.header, actual.header];
  for (const key of ["scenario", "car", "ground", "tickS"] as const) {
    if (was[key] !== now[key]) throw new Error(`Not the same ${key}: ${was[key]} and ${now[key]}`);
  }

  const namesIn = (t: Trace): string[] =>
    [...t.header.columns, ...t.header.constants].map((c) => c.name).filter((n) => !values.only.length || values.only.some((p) => n.startsWith(p)));
  const onlyIn = (names: string[], other: Trace): string[] => names.filter((n) => !fieldReader(other, n));
  const rows = Math.min(was.rows, now.rows);
  const differences: Difference[] = [];
  let compared = 0;
  for (const name of namesIn(expected)) {
    const a = fieldReader(expected, name);
    const b = fieldReader(actual, name);
    if (!a || !b) continue;
    compared++;
    const d = compareField(name, a, b, rows);
    if (d) differences.push(d);
  }
  if (!compared || !rows) throw new Error("There is nothing to compare: no field or no row in common");

  console.log(`${compared} fields over ${rows} rows compared`);
  for (const [names, where] of [[onlyIn(namesIn(expected), actual), "expected"], [onlyIn(namesIn(actual), expected), "actual"]] as const) {
    if (names.length) console.log(`${names.length} fields only in ${where}: ${names.slice(0, 5).join(", ")}${names.length > 5 ? ", ..." : ""}`);
  }
  if (was.rows !== now.rows) console.log(`Different lengths: ${was.rows} rows expected, ${now.rows} found`);
  if (!differences.length) {
    console.log("Those values are the same to the last bit");
    return was.rows === now.rows ? SAME : DIFFERENT;
  }

  // A stable sort: fields that part in the same row stay in the trace's order
  differences.sort((a, b) => a.row - b.row);
  const first = differences[0].row;
  console.log(`First difference at row ${first} (${(first * was.tickS).toFixed(3)} s), in ${differences.filter((d) => d.row === first).length} of the ${differences.length} fields that differ:`);
  for (const d of differences.slice(0, limit)) {
    console.log(`  row ${d.row}  ${d.name}: expected ${show(d.expected)}, found ${show(d.actual)}${sizeOf(d)}`);
    console.log(`      in ${d.rows} rows${d.largest > 0 ? `, at most ${d.largest.toPrecision(3)} at row ${d.largestRow}` : ""}`);
  }
  if (differences.length > limit) console.log(`  and ${differences.length - limit} more (--limit)`);
  return DIFFERENT;
}

try {
  process.exitCode = main();
} catch (e) {
  console.error(e instanceof Error ? e.message : e);
  process.exitCode = UNUSABLE;
}
