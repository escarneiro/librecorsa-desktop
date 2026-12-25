/**
 * The water that the web's car throws up from a wet road (src/lib/render/tyre-spray.ts) in made-up drives, frame by
 * frame, with every chance drawn from a known row of numbers; what its shader is told of the light; and the picture its
 * wisps come from. For `tests/tyre_spray_test.cpp` and `tests/spray_look_test.cpp`.
 *
 * Run on upstream's code, from the root of a checkout of its main with this file in its `native/tools/`:
 *
 *   npx tsx native/tools/tyre-spray-reference.ts > native/tests/tyre_spray_reference.json
 */
import * as THREE from "three";
import { sprayAmount, TyreSpray } from "../../src/lib/render/tyre-spray";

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
const random = mulberry32(20261229);
const between = (lo: number, hi: number) => lo + (hi - lo) * random();
const chance = (p: number) => random() < p;

const amounts = Array.from({ length: 400 }, () => {
  const v = [between(0, 60), between(0, 0.8), between(-0.5, 3)] as const;
  return [...v, sprayAmount(...v)];
});

function drive(quality: "low" | "medium" | "high", frames: number, fast: number) {
  const spray = new TyreSpray({ touch: false });
  spray.setQuality(quality);
  const seed = Math.floor(random() * 4294967296);
  const chances = mulberry32(seed);
  const at = new THREE.Vector3(between(-60, 60), between(-3, 3), between(-60, 60));
  let yaw = between(-3, 3);
  let speed = fast;
  let wetness = 1;
  let lamp = 0.3;
  let onRoad = 1;
  const air = { water: between(0, 3), wind: [between(-8, 8), between(-8, 8)] };
  const frameRate = between(25, 240);
  const out = [];
  for (let f = 0; f < frames; f++) {
    const dt = chance(0.02) ? 0 : chance(0.02) ? between(0.05, 0.3) : between(0.7, 1.3) / frameRate;
    if (chance(0.03)) speed = chance(0.2) ? between(-12, 12) : between(20, 75);
    if (chance(0.03)) wetness = chance(0.2) ? between(0, 0.2) : between(0.2, 1);
    if (chance(0.03)) lamp = [0.3, 1, 1.7][Math.floor(random() * 3)];
    if (chance(0.05)) onRoad = Math.floor(random() * 5) / 4;
    if (chance(0.02)) air.water = between(0, 3);
    yaw += between(-0.6, 0.6) * dt;
    const q = new THREE.Quaternion().setFromEuler(new THREE.Euler(between(-0.04, 0.04), yaw, between(-0.04, 0.04), "YXZ"));
    at.x += Math.sin(yaw) * speed * dt;
    at.z += Math.cos(yaw) * speed * dt;
    const wheels = [[-0.8, 1.6], [0.8, 1.6], [-0.8, -1.4], [0.8, -1.4]].map(([x, z]) => new THREE.Vector3(x, 0, z).applyQuaternion(q).add(at));
    const ahead = new THREE.Vector3(0, 0, 1).applyQuaternion(q);
    const drives = !chance(0.03);
    spray.setConditions(air.water, air.wind[0], air.wind[1]);
    const usual = Math.random;
    Math.random = chances;
    // As SimVisualFxManager does for the player's car
    if (drives && onRoad > 0) spray.emitCar("player", dt, wheels, ahead, ahead.clone().multiplyScalar(speed), wetness, lamp, onRoad);
    spray.step(dt);
    Math.random = usual;
    const n = spray.activeCount;
    const c = Array.from(spray.mesh.geometry.getAttribute("aCenter").array.slice(0, n * 4));
    const p = Array.from(spray.mesh.geometry.getAttribute("aPuff").array.slice(0, n * 4));
    // Whole now and then; else how many there are and one of them
    const puffs = f % 40 === 39 ? Array.from({ length: n }, (_v, i) => i) : n > 0 ? [Math.floor(random() * n)] : [];
    out.push({
      dt, wheels: wheels.flatMap((w) => w.toArray()), ahead: ahead.toArray(), speed, wetness, lamp, onRoad: drives ? onRoad : 0,
      water: air.water, wind: [...air.wind], n, puffs: puffs.map((i) => [i, ...c.slice(i * 4, i * 4 + 4), ...p.slice(i * 4, i * 4 + 4)]),
    });
  }
  return { quality, seed, frames: out };
}
const drives = [drive("high", 700, 70), drive("high", 300, 40), drive("medium", 500, 65), drive("low", 500, 65)];

const place = (far: number) => new THREE.Vector3(between(-far, far), between(0, 6), between(-far, far));
const lit = new TyreSpray({ touch: false });
const uniforms = lit.lightUniforms;
const lights = Array.from({ length: 100 }, () => {
  const beams = Array.from({ length: Math.floor(between(0, 6)) }, () => ({ pos: place(200), dir: place(1).normalize(), intensity: between(20, 1200), range: between(60, 400) }));
  const day = between(-0.1, 1.1);
  const sun = { dir: place(1).normalize(), share: between(-0.2, 1.2) };
  lit.setLight({ beams, beamCount: beams.length, lamp: null, sunDir: sun.dir, sunShare: sun.share }, day);
  const at = uniforms.uBeamPos.value as THREE.Vector4[];
  return {
    day, beams: beams.map((b) => [...b.pos.toArray(), ...b.dir.toArray(), b.intensity, b.range]), sun: [...sun.dir.toArray(), sun.share],
    told: [
      ...(uniforms.uAmbient.value as THREE.Color).toArray(), uniforms.uBeamScale.value, ...(uniforms.uSunDir.value as THREE.Vector3).toArray(),
      ...(uniforms.uSunColor.value as THREE.Color).toArray(), ...(uniforms.uGlow.value as THREE.Color).toArray(),
      ...at.flatMap((v) => v.toArray()), ...(uniforms.uBeamDir.value as THREE.Vector4[]).flatMap((v, i) => (at[i].w > 0 ? v.toArray() : [0, 0, 0, 0])),
    ],
  };
});
const wisps = Array.from((uniforms.uNoise.value as THREE.DataTexture).image.data as Uint8Array);
process.stdout.write(`${JSON.stringify({ amounts, drives, lights, wisps })}\n`);
