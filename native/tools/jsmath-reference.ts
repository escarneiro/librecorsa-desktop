/**
 * Fingerprints of JavaScript's Math functions, for `tests/jsmath_test.cpp` to compare `core/jsmath` with. From the
 * repository's root:
 *
 *   npx tsx native/tools/jsmath-reference.ts > native/tests/jsmath_reference.inc
 *
 * Both sides make the same inputs (`inputAt` here and there must stay alike) and hash the results' bits, so one wrong
 * bit in any result changes the fingerprint.
 */
const COUNT = 200_000;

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

/** Any double, one of a middling size, one in ±10, one in ±1, or a special value */
function inputAt(i: number): number {
  const hi = next();
  const lo = next();
  if (i % 16 === 15) return SPECIAL[hi % SPECIAL.length];
  if (i % 4 === 0) return fromWords(hi, lo);
  if (i % 4 === 1) return fromWords(((hi & 0x800fffff) | ((983 + ((hi >>> 20) & 63)) << 20)) >>> 0, lo);
  const unit = hi / 4294967296 - 0.5;
  return i % 4 === 2 ? unit * 20 : unit * 2;
}

const EXPONENTS = [0.5, 2, 1.5, 3, -1, 0.25, 0.7, 1.7];
/** Mostly powers of positive numbers, half of them with exponents as physics code has */
function powAt(i: number): number {
  const x = inputAt(i);
  const y = inputAt(i + 1);
  return Math.pow(i % 4 === 0 ? x : Math.abs(x), i & 4 ? EXPONENTS[(i >>> 3) & 7] : y);
}

const one = (f: (x: number) => number) => (i: number): number => f(inputAt(i));
const two = (f: (x: number, y: number) => number) => (i: number): number => {
  const x = inputAt(i);
  return f(x, inputAt(i));
};

const FUNCTIONS: Record<string, (i: number) => number> = {
  sin: one(Math.sin),
  cos: one(Math.cos),
  tan: one(Math.tan),
  asin: one(Math.asin),
  acos: one(Math.acos),
  atan: one(Math.atan),
  tanh: one(Math.tanh),
  atanh: one(Math.atanh),
  exp: one(Math.exp),
  log: one(Math.log),
  log2: one(Math.log2),
  log10: one(Math.log10),
  round: one(Math.round),
  sign: one(Math.sign),
  atan2: two(Math.atan2),
  min: two(Math.min),
  max: two(Math.max),
  pow: powAt,
  hypot2: two((x, y) => Math.hypot(x, y)),
  hypot3: (i) => {
    const x = inputAt(i);
    const y = inputAt(i);
    return Math.hypot(x, y, inputAt(i));
  },
  hypot4: (i) => {
    const x = inputAt(i);
    const y = inputAt(i);
    const z = inputAt(i);
    return Math.hypot(x, y, z, inputAt(i));
  },
};

console.log(`// Made by tools/jsmath-reference.ts with Node ${process.versions.node}, V8 ${process.versions.v8}: don't edit`);
console.log(`constexpr int kReferenceCount = ${COUNT};`);
console.log("constexpr Reference kReferences[] = {");
for (const [name, f] of Object.entries(FUNCTIONS)) {
  state = 0x9e3779b9;
  let a = 0x811c9dc5;
  let b = 0x1234567;
  for (let i = 0; i < COUNT; i++) {
    const y = f(i);
    // NaN has many bit patterns, and JavaScript doesn't say which it uses
    view.setFloat64(0, y);
    for (const word of Number.isNaN(y) ? [0x7ff80000, 0] : [view.getUint32(0), view.getUint32(4)]) {
      a = Math.imul(a ^ word, 0x01000193);
      a ^= a >>> 15;
      b = Math.imul(b ^ word, 0x5bd1e995);
      b ^= b >>> 13;
    }
  }
  console.log(`    {"${name}", 0x${(a >>> 0).toString(16).padStart(8, "0")}u, 0x${(b >>> 0).toString(16).padStart(8, "0")}u},`);
}
console.log("};");
