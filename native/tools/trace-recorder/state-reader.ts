/**
 * Reads a simulation object's state as a flat list of numbers. It walks the object's own fields instead of naming them,
 * so private state and fields added later are recorded too. The columns are fixed by the first read; a later value that
 * no longer fits them (a list that grew, an object where a number was) is an error, never a silently wrong column.
 */
import type { ColumnKind, TraceColumn } from "./trace-format";

type Fields = Record<string, unknown>;

/** Lists longer than this are tables or histories, not state worth a column each */
const MAX_LIST = 16;

export interface ReadRule {
  /** Fields left out */
  skip: ReadonlySet<string>;
  /** Plain objects walked into; any other object is left out */
  enter: ReadonlySet<string>;
}

interface Leaf {
  column: TraceColumn;
  read: () => unknown;
}

const isNumberList = (v: unknown): v is ArrayLike<number> =>
  (Array.isArray(v) && v.every((x) => typeof x === "number")) || (ArrayBuffer.isView(v) && !(v instanceof DataView));

const kindOf = (v: unknown): ColumnKind => (typeof v === "boolean" ? "bool" : typeof v === "string" ? "string" : "number");

export class StateReader {
  private readonly leaves: Leaf[] = [];

  /** `strings` is shared by every reader of a trace: it numbers the words met, in order */
  constructor(private readonly strings: string[]) {}

  get columns(): TraceColumn[] {
    return this.leaves.map((l) => l.column);
  }

  /** One value under a name of its own */
  value(name: string, read: () => unknown): this {
    this.leaves.push({ column: { name, kind: kindOf(read()) }, read });
    return this;
  }

  /** Every field of `target` the rule lets through, as `prefix.field` */
  fields(prefix: string, target: object, rule: ReadRule): this {
    const of = target as Fields;
    for (const key of Object.keys(of)) {
      if (rule.skip.has(key)) continue;
      const name = `${prefix}.${key}`;
      const v = of[key];
      if (v === null || v === undefined || typeof v === "number" || typeof v === "boolean" || typeof v === "string") {
        this.value(name, () => of[key]);
      } else if (typeof v !== "object") {
        continue;
      } else if ("isVector3" in v || "isQuaternion" in v) {
        // Through the field each time: the object itself may be swapped for another
        for (const axis of "isQuaternion" in v ? ["x", "y", "z", "w"] : ["x", "y", "z"]) this.value(`${name}.${axis}`, () => (of[key] as Fields)[axis]);
      } else if (isNumberList(v)) {
        const length = v.length;
        if (length > MAX_LIST) continue;
        for (let i = 0; i < length; i++) {
          this.value(`${name}[${i}]`, () => {
            const list = of[key] as ArrayLike<number>;
            if (list.length !== length) throw new Error(`${name} changed length from ${length} to ${list.length}`);
            return list[i];
          });
        }
      } else if (rule.enter.has(key)) {
        this.fields(name, v, rule);
      }
    }
    return this;
  }

  /** The values now, written to `out` from `at` on */
  read(out: Float64Array, at: number): void {
    for (const { column, read } of this.leaves) out[at++] = this.encode(column, read());
  }

  private encode(column: TraceColumn, v: unknown): number {
    if (v === null || v === undefined) return Number.NaN;
    if (typeof v === "number") return v;
    if (typeof v === "boolean") {
      column.kind = "bool";
      return v ? 1 : 0;
    }
    if (typeof v === "string") {
      column.kind = "string";
      const known = this.strings.indexOf(v);
      return known >= 0 ? known : this.strings.push(v) - 1;
    }
    throw new Error(`${column.name} turned into ${typeof v}: the recorder can't hold it`);
  }
}
