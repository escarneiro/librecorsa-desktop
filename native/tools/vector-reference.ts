/**
 * Fingerprints of Three.js's vectors, quaternions and matrices, for `tests/vector_test.cpp` to compare `core/` with.
 * Only what the physics uses is here. From the repository's root:
 *
 *   npx tsx native/tools/vector-reference.ts > native/tests/vector_reference.inc
 */
import { Euler, MathUtils, Matrix4, Quaternion, Vector3 } from "three";
import { inputAt, printFingerprints } from "./fingerprint";

const vector = (i: number) => new Vector3(inputAt(i), inputAt(i), inputAt(i));
const turn = (i: number) => new Quaternion(inputAt(i), inputAt(i), inputAt(i), inputAt(i));
/** Mostly as real ones are; every other one has any last row */
function matrix(i: number): Matrix4 {
  const m = new Matrix4();
  for (let k = 0; k < 16; k++) m.elements[k] = inputAt(i);
  if (i & 16) [m.elements[3], m.elements[7], m.elements[11], m.elements[15]] = [0, 0, 0, 1];
  return m;
}
const parts = (v: Vector3) => [v.x, v.y, v.z];
const turnParts = (q: Quaternion) => [q.x, q.y, q.z, q.w];

printFingerprints("vector-reference.ts", 100_000, {
  add: (i) => parts(vector(i).add(vector(i))),
  subtract: (i) => parts(vector(i).sub(vector(i))),
  scale: (i) => parts(vector(i).multiplyScalar(inputAt(i))),
  divide: (i) => parts(vector(i).divideScalar(inputAt(i))),
  addScaled: (i) => parts(vector(i).addScaledVector(vector(i), inputAt(i))),
  dot: (i) => vector(i).dot(vector(i)),
  cross: (i) => parts(vector(i).cross(vector(i))),
  lengthSquared: (i) => vector(i).lengthSq(),
  length: (i) => vector(i).length(),
  distance: (i) => vector(i).distanceTo(vector(i)),
  normalized: (i) => parts(vector(i).normalize()),
  lerp: (i) => parts(vector(i).lerp(vector(i), inputAt(i))),
  aroundAxis: (i) => turnParts(new Quaternion().setFromAxisAngle(vector(i), inputAt(i))),
  fromAngles: (i) => turnParts(new Quaternion().setFromEuler(new Euler(inputAt(i), inputAt(i), inputAt(i), "YXZ"))),
  turnMultiply: (i) => turnParts(turn(i).multiply(turn(i))),
  turnInverted: (i) => turnParts(turn(i).invert()),
  turnLength: (i) => turn(i).length(),
  turnNormalized: (i) => turnParts(turn(i).normalize()),
  rotated: (i) => parts(vector(i).applyQuaternion(turn(i))),
  matrixMultiply: (i) => matrix(i).multiply(matrix(i)).elements,
  placement: (i) => new Matrix4().compose(vector(i), turn(i), vector(i)).elements,
  rotation: (i) => new Matrix4().makeRotationFromQuaternion(turn(i)).elements,
  matrixInverted: (i) => matrix(i).invert().elements,
  transformed: (i) => parts(vector(i).applyMatrix4(matrix(i))),
  column: (i) => parts(new Vector3().setFromMatrixColumn(matrix(i), i % 3)),
  clamp: (i) => MathUtils.clamp(inputAt(i), inputAt(i), inputAt(i)),
  mix: (i) => MathUtils.lerp(inputAt(i), inputAt(i), inputAt(i)),
  smoothStep: (i) => MathUtils.smoothstep(inputAt(i), inputAt(i), inputAt(i)),
});
