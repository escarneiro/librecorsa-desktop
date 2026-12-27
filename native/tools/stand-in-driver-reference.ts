/**
 * How the web version's stand-in driver (src/lib/render/driver-figure.ts) holds the steering wheel in made-up cars and
 * drives, and which of its limbs a camera's near plane cuts, for tests/stand_in_driver_test.cpp.
 *
 * From the repository's root:
 *   npx tsx native/tools/stand-in-driver-reference.ts > native/tests/stand_in_driver_reference.json
 */
import * as THREE from "three";
import { createDriverFigure, setDriverBodyShown } from "../../src/lib/render/driver-figure";

let a = 77;
function random(): number {
  a = (a + 0x6d2b79f5) >>> 0;
  let t = a;
  t = Math.imul(t ^ (t >>> 15), t | 1);
  t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
}
const between = (low: number, high: number) => low + random() * (high - low);

const NAMES = ["DRIVER_UPPER_ARM_L", "DRIVER_FOREARM_L", "DRIVER_GLOVE_L", "DRIVER_UPPER_ARM_R", "DRIVER_FOREARM_R", "DRIVER_GLOVE_R"];
// The figure sits still while it is hidden
setDriverBodyShown(true);

const cars = Array.from({ length: 30 }, () => {
  const eye = [between(-0.45, 0.45), between(0.8, 1.25), between(-0.5, 0.3)];
  const helmet = new THREE.Vector3(eye[0], eye[1] + 0.005, eye[2] - 0.055);
  const wheel = new THREE.Object3D();
  // Mostly where a wheel is, and some out of reach or close to the chest
  const far = random() < 0.2 ? between(0.1, 0.9) : between(0.38, 0.5);
  wheel.position.set(eye[0] + between(-0.03, 0.03), eye[1] - between(0.2, 0.4), eye[2] + far);
  wheel.quaternion.setFromEuler(new THREE.Euler(between(0.1, 0.6), between(-0.05, 0.05), 0));
  const body = new THREE.Object3D();
  body.add(wheel);
  const { group, update } = createDriverFigure({ helmet, wheel, frame: body });
  const limbs = NAMES.map((name) => group.getObjectByName(name) as THREE.Mesh);
  let steer = 0;
  let to = 0;
  const frames = Array.from({ length: 80 }, () => {
    if (random() < 0.12) to = between(-1, 1) * (random() < 0.4 ? 9 : 3);
    const dt = random() < 0.05 ? 0 : random() < 0.05 ? 0.4 : between(0.005, 0.04);
    steer += Math.max(-1, Math.min(1, to - steer)) * between(0, 0.6);
    const broken = random() < 0.01;
    update(broken ? NaN : steer, dt);
    // A camera somewhere near an arm, and what of them it cuts
    const camera = new THREE.PerspectiveCamera(between(30, 90), between(1, 2.4), between(0.03, 0.3), 100);
    const near = limbs[Math.floor(random() * 6)].position;
    camera.position.set(near.x + between(-0.3, 0.3), near.y + between(-0.3, 0.3), near.z + between(-0.3, 0.3));
    camera.quaternion.setFromEuler(new THREE.Euler(between(-3, 3), between(-3, 3), 0));
    camera.updateMatrixWorld(true);
    group.updateMatrixWorld(true);
    const cut = [0, 1, 3, 4].map((i) => {
      const geometry = limbs[i].geometry;
      limbs[i].onBeforeRender(null as never, null as never, camera, geometry, null as never, null as never);
      const skipped = geometry.drawRange.count === 0;
      limbs[i].onAfterRender(null as never, null as never, camera, geometry, null as never, null as never);
      return Number(skipped);
    });
    const p = camera.projectionMatrix.elements;
    return { steer: broken ? null : steer, dt, parts: limbs.map((m) => [...m.position.toArray(), ...m.quaternion.toArray()]), camera: camera.matrixWorld.toArray(), near: [camera.near / p[0], camera.near / p[5], camera.near], cut };
  });
  return { eye, wheel: [...wheel.position.toArray(), ...wheel.quaternion.toArray()], frames };
});
process.stdout.write(JSON.stringify({ names: NAMES, cars }, (_, v) => (typeof v === "number" ? Number(v.toPrecision(9)) : v)) + "\n");
