/**
 * Fingerprints of JavaScript's Math functions, for `tests/jsmath_test.cpp` to compare `core/jsmath` with. From the
 * repository's root:
 *
 *   npx tsx native/tools/jsmath-reference.ts > native/tests/jsmath_reference.inc
 */
import { inputAt, printFingerprints } from "./fingerprint";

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

printFingerprints("jsmath-reference.ts", 200_000, {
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
  cbrt: one(Math.cbrt),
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
});
