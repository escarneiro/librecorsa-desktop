/**
 * What the web version's chase camera does on a made-up drive, for `tests/drive_test.cpp` to compare the native one
 * with. From the repository's root:
 *
 *   npx tsx native/tools/chase-reference.ts > native/tests/chase_reference.inc
 */
import * as THREE from "three";
import { DynamicChaseCamera } from "../../src/lib/render/chase-camera";

const FRAMES = 400;
const camera = new DynamicChaseCamera();
const position = new THREE.Vector3(10, 0, -20);
const lines = ["// Made by tools/chase-reference.ts. Don't edit.", "", "constexpr ChaseFrame kChaseFrames[] = {"];
const list = (...n: number[]) => `{${n.map((x) => (Object.is(x, -0) ? "-0.0" : Number.isInteger(x) ? `${x}.0` : `${x}`)).join(", ")}}`;

for (let i = 0; i < FRAMES; i++) {
  const t = i / 60;
  // Frames of uneven length; at rest first, then fast, with hills, banking past 45 degrees and a spin; once it is put elsewhere
  const dt = [1 / 60, 1 / 144, 0.03, 0.2][i % 4 === 3 && i % 40 !== 39 ? 0 : i % 40 === 39 ? 3 : i % 4];
  const speed = i < 30 ? 0 : Math.min(70, (i - 30) * 0.4);
  const yaw = 0.8 * Math.sin(t * 0.9) + (i > 300 ? (i - 300) * 0.05 : 0);
  const turn = new THREE.Quaternion().setFromEuler(new THREE.Euler(0.15 * Math.sin(t * 2), yaw, 0.9 * Math.sin(t * 0.7), "YXZ"));
  const way = 0.8 * Math.sin(t * 0.9 - 0.1);
  const velocity = new THREE.Vector3(Math.sin(way) * speed, 3 * Math.sin(t * 2), Math.cos(way) * speed);
  position.addScaledVector(velocity, dt);
  if (i === 200) position.x += 500;
  const [forward, side, up] = [Math.sin(t * 3), 1.5 * Math.sin(t * 1.3), 1 + 0.8 * Math.sin(t * 9)];
  const out = camera.update(dt, {
    carPos: position, carQuaternion: turn, carVelocity: velocity, longitudinalG: forward, lateralG: side, verticalG: up,
    wheelbaseM: 3.0988, cgHeightM: 0.562109, rideHeightOffsetM: 0, kerbShakeM: 0, manualOverrideActive: i >= 100 && i < 260,
  });
  const v = (a: THREE.Vector3) => list(a.x, a.y, a.z);
  lines.push(`    {${dt}, ${v(position)}, ${list(turn.x, turn.y, turn.z, turn.w)}, ${v(velocity)}, ${list(forward, side, up)},`);
  lines.push(`     ${v(out.position)}, ${v(out.lookAt)}, ${v(out.up)}, ${out.fovDeg}},`);
}
console.log([...lines, "};"].join("\n"));
