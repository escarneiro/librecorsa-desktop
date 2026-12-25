/**
 * What the web's falling rain (src/lib/render/rain-fx.ts) and the headlights' beams in it (headlight-cones.ts) hand to
 * their shaders in made-up drives, the dry room in closed cars, which part of a streak falls outside it, and how many
 * streaks there are, for `tests/rain_look_test.cpp`.
 *
 * Run on upstream's code, from the root of a checkout of its main with this file in its `native/tools/`:
 *
 *   npx tsx native/tools/rain-reference.ts > native/tests/rain_reference.json
 */
import * as THREE from "three";
import { registerModCars, type CarDefinition } from "../../src/lib/cars/car-registry";
import type { HeadlightBeam } from "../../src/lib/render/car-headlights";
import { HeadlightCones } from "../../src/lib/render/headlight-cones";
import { clipRainStreakAgainstCockpit, cockpitRainVolumeFor, createRainFx, rainStreakCountFor } from "../../src/lib/render/rain-fx";

let seed = 20261226;
const random = () => {
  // mulberry32
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const within = (lo: number, hi: number) => lo + (hi - lo) * random();
const chance = (p: number) => random() < p;
const place = (far: number) => new THREE.Vector3(within(-far, far), within(0, 6), within(-far, far));

const CLASSES = ["gt3", "hypercar", "proto", "stock", "classic", "road", "f1", "fs"] as const;
registerModCars(CLASSES.map((classId) => ({ id: `mod:made.up/${classId}`, classId, mod: {} }) as unknown as CarDefinition));
const flat = (v: ReturnType<typeof cockpitRainVolumeFor>) => (v ? [...v.min, ...v.max, ...v.windscreenPlane] : null);
const rooms = Array.from({ length: 80 }, (_v, i) => {
  const classId = CLASSES[i % 8];
  const eye = i < 8 ? null : chance(0.1) ? { x: 0.7, y: 0.2, z: 1 } : { x: within(-0.6, 0.6), y: within(0.5, 1.4), z: within(-1, 0.4) };
  return { classId, eye: eye && [eye.x, eye.y, eye.z], room: flat(cockpitRainVolumeFor(`mod:made.up/${classId}` as never, eye)) };
});

const streaks = Array.from({ length: 1500 }, (_v, i) => {
  const volume = cockpitRainVolumeFor(`mod:made.up/${CLASSES[i % 6]}` as never, null)!;
  const head = [within(-1.2, 1.2), within(-0.2, 2), within(-2, 1.4)] as const;
  const long = chance(0.3) ? 0.1 : 1.6;
  // Now and then straight down, along or across
  const tail = [head[0] + (chance(0.3) ? 0 : within(-long, long)), head[1] + (chance(0.2) ? 0 : within(-long, long)), head[2] + (chance(0.3) ? 0 : within(-long, long))] as const;
  const { t0, t1 } = clipRainStreakAgainstCockpit(head, tail, volume);
  return [i % 6, ...head, ...tail, t0, t1];
});

const counts = Array.from({ length: 200 }, () => {
  const q = Math.floor(random() * 3);
  const quality = (["low", "medium", "high"] as const)[q];
  const rain = chance(0.1) ? within(0, 0.002) : within(-0.1, 1.2);
  const scale = within(0.4, 1.1);
  return [rain, q, scale, rainStreakCountFor(rain, quality, scale)];
});

const beamsOf = (n: number): HeadlightBeam[] =>
  Array.from({ length: n }, () => ({
    pos: place(200), dir: (chance(0.05) ? new THREE.Vector3(0, -1, 0) : place(1).setY(within(-0.3, 0.1))).normalize(),
    intensity: chance(0.1) ? 0 : within(20, 1200), range: chance(0.1) ? within(5, 30) : within(60, 400),
  }));
const beamsOut = (beams: HeadlightBeam[]) => beams.map((b) => [...b.pos.toArray(), ...b.dir.toArray(), b.intensity, b.range]);

const drives = Array.from({ length: 12 }, () => {
  const rainFx = createRainFx(new THREE.Scene());
  const u = (rainFx.object.material as THREE.ShaderMaterial).uniforms;
  const camera = new THREE.PerspectiveCamera(within(20, 80), 16 / 9, 0.1, 1000);
  const height = Math.round(within(300, 2200));
  rainFx.setViewportHeight(height);
  const eye = place(500);
  const before = eye.clone();
  const speed = place(60);
  const velocity = new THREE.Vector3();
  let rain = 0;
  let day = random();
  const frames = [];
  for (let f = 0; f < 60; f++) {
    // As the drive session does; none pass while it is paused, but for the long ones that wind the clock on
    const dt = f === 0 ? 0 : chance(0.05) ? 0 : chance(0.1) ? 25 : within(0.004, 0.05);
    if (chance(0.15)) rain = chance(0.4) ? 0 : within(-0.1, 1.1);
    if (chance(0.1)) day = within(-0.1, 1.1);
    if (dt > 0) eye.addScaledVector(speed, dt);
    if (chance(0.04)) eye.copy(place(500));
    if (dt > 0) velocity.subVectors(eye, before).divideScalar(dt).clampLength(0, 110);
    before.copy(eye);
    camera.position.copy(eye);
    camera.updateMatrixWorld(true);
    const beams = beamsOf(Math.floor(within(0, 6)));
    const sun = { dir: place(1).normalize(), share: within(-0.2, 1.2) };
    const wind = [within(-12, 12), within(-12, 12)];
    rainFx.setLight({ beams, beamCount: beams.length, lamp: null, sunDir: sun.dir, sunShare: sun.share });
    rainFx.update(dt, rain, camera, velocity, day, wind[0], wind[1], 0);
    frames.push({
      dt, rain, day, eye: eye.toArray(), beams: beamsOut(beams), sun: [...sun.dir.toArray(), sun.share], wind,
      seen: rainFx.object.visible
        ? [
            u.uTime.value, ...u.uVel.value.toArray(), u.uPixelAngle.value, ...u.uWindXZ.value.toArray(), u.uOpacity.value, u.uBeamScale.value,
            ...u.uAmbient.value.toArray(), ...u.uSunDir.value.toArray(), ...u.uSunColor.value.toArray(),
            ...u.uBeamPos.value.flatMap((v: THREE.Vector4) => (v.w > 0 ? v.toArray() : [0, 0, 0, 0])),
            ...u.uBeamDir.value.flatMap((v: THREE.Vector4, i: number) => (u.uBeamPos.value[i].w > 0 ? v.toArray() : [0, 0, 0, 0])),
          ]
        : null,
    });
  }
  return { fov: camera.fov, height, frames };
});

const cones = new HeadlightCones({ touch: false });
const shafts = Array.from({ length: 200 }, (_v, i) => {
  const quality = (["low", "medium", "high"] as const)[i % 3];
  cones.setQuality(quality);
  const beams = beamsOf(Math.floor(within(0, 6)));
  const rain = random();
  const day = chance(0.5) ? within(0, 0.1) : within(0, 0.5);
  cones.update(beams, beams.length, rain, day);
  const strengths = cones.mesh.geometry.getAttribute("aCone").array;
  return {
    beams: beamsOut(beams), rain, day, quality: i % 3,
    cones: Array.from({ length: cones.mesh.count }, (_c, k) => [
      ...Array.from(cones.mesh.instanceMatrix.array.slice(k * 16, k * 16 + 16)), strengths[k * 2], strengths[k * 2 + 1],
    ]),
  };
});
process.stdout.write(`${JSON.stringify({ rooms, streaks, counts, drives, shafts })}\n`);
