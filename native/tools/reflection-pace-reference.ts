/**
 * When the web version draws which side of the car's surroundings, for tests/reflection_pace_test.cpp: its
 * CarReflectionProbe (src/lib/render/car-reflection-probe.ts) run on made-up drives with nothing to draw to.
 *
 * From the repository's root:
 *   npx tsx native/tools/reflection-pace-reference.ts > native/tests/reflection_pace_reference.json
 */
import * as THREE from "three";
import { CarReflectionProbe } from "../../src/lib/render/car-reflection-probe";

function mulberry32(seed: number): () => number {
  let a = seed >>> 0;
  return () => {
    a = (a + 0x6d2b79f5) >>> 0;
    let t = a;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}
const random = mulberry32(20261226);
const pick = <T>(from: readonly T[]): T => from[Math.floor(random() * from.length)];

const renderer = {
  xr: { enabled: false }, autoClear: true, shadowMap: { autoUpdate: true, needsUpdate: false }, coordinateSystem: THREE.WebGLCoordinateSystem,
  getRenderTarget: () => null, setRenderTarget: () => {}, render: () => {}, compile: () => {},
};

function drive() {
  const probe = new CarReflectionProbe(renderer as never, new THREE.Scene(), { mobile: false });
  let sides: number[] = [];
  let blurs = false;
  Object.assign(probe as object, { filmFace: (i: number) => sides.push(i), filter: () => (blurs = true) });
  const cube = (probe as unknown as { cubeCamera: { update: () => void } }).cubeCamera;
  cube.update = () => sides.push(0, 1, 2, 3, 4, 5);
  const car = new THREE.Vector3(random() * 100, random() * 10, random() * 100);
  let now = random() * 1e5;
  let frameMs = pick([1000 / 144, 1000 / 60, 1000 / 30, 4]);
  let speed = pick([0, 0, 5, 60]);
  const share = pick([0, 0.5, 1]);
  let quality = pick(["medium", "high"] as const) as "medium" | "high" | "off";
  probe.setQuality(quality);
  return Array.from({ length: 400 }, () => {
    if (random() < 0.01) frameMs = pick([1000 / 144, 1000 / 60, 1000 / 30, 4, 70]);
    if (random() < 0.015) speed = pick([0, 0.2, 1, 40, 80]);
    if (random() < 0.01) probe.setQuality((quality = pick(["medium", "high", "off"] as const)));
    const ms = frameMs * (random() < 0.02 ? 12 : 0.9 + random() * 0.2);
    now += ms;
    car.x += (speed * share * ms) / 1000;
    car.z += (speed * (1 - share) * ms) / 1000;
    car.y += (random() - 0.5) * 0.01;
    sides = [];
    blurs = false;
    probe.update(car, null, 1, now);
    return [now, car.x, car.y, car.z, ["off", "medium", "high"].indexOf(quality), sides[0] ?? 0, sides.length, blurs ? 1 : 0];
  });
}

console.log(JSON.stringify(Array.from({ length: 30 }, drive)));
