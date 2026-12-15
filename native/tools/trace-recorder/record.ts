/**
 * Records the web game's physics for the native port to be compared with.
 *
 *   npx tsx native/tools/trace-recorder/record.ts [--out native/traces] [--check] [scenario ...]
 *
 * `--check` writes nothing: it records again and fails unless the files already there hold the same bytes, naming the
 * first step and value that differ.
 */
import { createHash } from "node:crypto";
import { existsSync, mkdirSync, readFileSync } from "node:fs";
import path from "node:path";
import { parseArgs } from "node:util";
import { SCENARIOS } from "./scenarios";
import { encodeTrace, firstDifference, readTrace, writeTrace } from "./trace-format";

const { values, positionals } = parseArgs({
  options: {
    out: { type: "string", default: path.resolve(__dirname, "../../traces") },
    check: { type: "boolean", default: false },
  },
  allowPositionals: true,
});
const unknown = positionals.filter((n) => !SCENARIOS.some((s) => s.name === n));
if (unknown.length) {
  console.error(`No scenario ${unknown.join(", ")}. There are: ${SCENARIOS.map((s) => s.name).join(", ")}`);
  process.exit(2);
}
if (!values.check) mkdirSync(values.out, { recursive: true });

let failed = 0;
for (const s of SCENARIOS.filter((x) => !positionals.length || positionals.includes(x.name))) {
  const trace = s.record();
  const { problem, summary } = s.expect(trace);
  if (problem) {
    console.error(`FAIL  ${s.name}: ${problem} (${summary})`);
    failed++;
    continue;
  }
  const file = path.join(values.out, `${s.name}.lctrace`);
  if (values.check) {
    const same = existsSync(file) && encodeTrace(trace).equals(readFileSync(file));
    const why = same ? "" : existsSync(file) ? firstDifference(readTrace(file), trace) : `no ${file} to compare with`;
    console.log(same ? `SAME  ${s.name}` : `DIFF  ${s.name}: ${why}`);
    if (!same) failed++;
    continue;
  }
  writeTrace(file, trace);
  const bytes = readFileSync(file);
  if (!encodeTrace(readTrace(file)).equals(bytes)) throw new Error(`${file} doesn't read back as it was written`);
  const { rows, columns, constants } = trace.header;
  console.log(`${s.name.padEnd(13)} ${rows} rows × ${columns.length} columns + ${constants.length} constant, ${(bytes.length / 1e6).toFixed(1)} MB, sha256 ${createHash("sha256").update(bytes).digest("hex").slice(0, 16)}`);
  console.log(`${"".padEnd(13)} ${summary}`);
}
if (failed) process.exit(1);
