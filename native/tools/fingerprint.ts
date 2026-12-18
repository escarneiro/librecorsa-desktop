/**
 * Fingerprints of functions: each is called with the same made-up inputs here and in C++ (`tests/fingerprint.hpp`, to
 * be kept alike), and the results' bits are hashed, so one wrong bit in any result changes the fingerprint.
 */
const view = new DataView(new ArrayBuffer(8));
const fromWords = (hi: number, lo: number): number => {
  view.setUint32(0, hi);
  view.setUint32(4, lo);
  return view.getFloat64(0);
};

/** xorshift32 */
let state = 0;
const next = (): number => {
  state ^= state << 13;
  state ^= state >>> 17;
  state ^= state << 5;
  return state >>> 0;
};

const SPECIAL = [0, -0, 1, -1, 0.5, -0.5, 2, -2, Infinity, -Infinity, NaN, 5e-324, -5e-324, Number.MAX_VALUE, -Number.MAX_VALUE, Math.PI, Math.PI / 2, -Math.PI / 4, 1e22, 709.7827, -745.14, 3, 10, 0.1];

/** The next input, by `i`: any double, one of a middling size, one in ±10, one in ±1, or a special value */
export function inputAt(i: number): number {
  const hi = next();
  const lo = next();
  if (i % 16 === 15) return SPECIAL[hi % SPECIAL.length];
  if (i % 4 === 0) return fromWords(hi, lo);
  if (i % 4 === 1) return fromWords(((hi & 0x800fffff) | ((983 + ((hi >>> 20) & 63)) << 20)) >>> 0, lo);
  const unit = hi / 4294967296 - 0.5;
  return i % 4 === 2 ? unit * 20 : unit * 2;
}

/** One from `low` to `high` */
export function within(low: number, high: number): number {
  const hi = next();
  next();
  return low + (hi / 4294967296) * (high - low);
}

/** The same, but now and then a special value */
export function around(low: number, high: number): number {
  const hi = next();
  const lo = next();
  return lo % 64 === 0 ? SPECIAL[hi % SPECIAL.length] : low + (hi / 4294967296) * (high - low);
}

/** Prints C++: how many times each function was called, and the fingerprint of its results */
export function printFingerprints(tool: string, count: number, functions: Record<string, (i: number) => number | readonly number[]>): void {
  console.log(`// Made by tools/${tool} with Node ${process.versions.node}, V8 ${process.versions.v8}: don't edit`);
  console.log(`constexpr int kReferenceCount = ${count};`);
  console.log("constexpr Reference kReferences[] = {");
  for (const [name, f] of Object.entries(functions)) {
    state = 0x9e3779b9;
    let a = 0x811c9dc5;
    let b = 0x1234567;
    for (let i = 0; i < count; i++) {
      for (const y of [f(i)].flat()) {
        // NaN has many bit patterns, and JavaScript doesn't say which it uses
        view.setFloat64(0, y);
        for (const word of Number.isNaN(y) ? [0x7ff80000, 0] : [view.getUint32(0), view.getUint32(4)]) {
          a = Math.imul(a ^ word, 0x01000193);
          a ^= a >>> 15;
          b = Math.imul(b ^ word, 0x5bd1e995);
          b ^= b >>> 13;
        }
      }
    }
    console.log(`    {"${name}", 0x${(a >>> 0).toString(16).padStart(8, "0")}u, 0x${(b >>> 0).toString(16).padStart(8, "0")}u},`);
  }
  console.log("};");
}
