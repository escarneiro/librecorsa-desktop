/**
 * What the web's effects over the whole picture come to, for tests/after_effects_test.cpp: how much a low sun dazzles
 * (sun-glare.ts), eased as golden-hour-environment.ts does it, and the camera's effects at speed (camera-feel.ts).
 *
 * From the repository's root:
 *   npx tsx native/tools/after-effects-reference.ts > native/tests/after_effects_reference.json
 */
import { cameraFeelFrame, NO_CAMERA_FEEL } from "../../src/lib/render/camera-feel";
import { easeSunGlare, sunGlareBloomThreshold, sunGlareExposureScale, sunGlareTarget } from "../../src/lib/render/sun-glare";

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
const random = mulberry32(20261224);
const between = (lo: number, hi: number) => lo + (hi - lo) * random();
const chance = (p: number) => random() < p;

type Direction = [number, number, number];
const xyz = ([x, y, z]: Direction) => ({ x, y, z });
const towards = (elevationDeg: number, headingDeg: number): Direction => {
  const e = (elevationDeg * Math.PI) / 180;
  const h = (headingDeg * Math.PI) / 180;
  return [Math.cos(e) * Math.sin(h), Math.sin(e), Math.cos(e) * Math.cos(h)];
};

// Mostly a sun low enough to dazzle and a view not far from it, so that every ramp is met
const dazzling = Array.from({ length: 400 }, () => {
  const elevation = chance(0.2) ? between(-20, 90) : chance(0.5) ? between(1, 6) : between(5, 37);
  const heading = between(-180, 180);
  const sun = towards(elevation, heading);
  const view = chance(0.1) ? sun : towards(between(-15, 15), heading + (chance(0.2) ? between(-180, 180) : between(-70, 70)));
  const cloud = chance(0.5) ? 0 : between(0, 1);
  const rain = chance(0.7) ? 0 : between(0, 1);
  return { view, sun, elevation, cloud, rain, target: sunGlareTarget(xyz(view), xyz(sun), elevation, cloud, rain) };
});

// Drives past the sun, as GoldenHourEnvironment.update eases them: used to the first frame at once, none longer than 0.25 s
const eased = Array.from({ length: 20 }, () => {
  let glare = -1;
  let target = random();
  return Array.from({ length: 60 }, () => {
    if (chance(0.1)) target = chance(0.3) ? 0 : random();
    const seconds = chance(0.05) ? 0 : chance(0.05) ? between(0.25, 3) : between(0.002, 0.05);
    glare = glare < 0 ? target : easeSunGlare(glare, target, Math.min(0.25, seconds));
    return { seconds, target, glare, exposure: sunGlareExposureScale(glare), threshold: sunGlareBloomThreshold(1.1, glare) };
  });
});

const feel = Array.from({ length: 400 }, () => {
  const share = () => (chance(0.3) ? 0 : chance(0.2) ? 1 : random());
  const wanted = { speedFov: share(), vignette: share(), radialBlur: share(), shake: share(), outside: chance(0.5) };
  const mode = chance(0.6) ? ("cockpit" as const) : ("chase" as const);
  const speedKmh = chance(0.1) ? between(-400, 0) : between(0, 400);
  const out = cameraFeelFrame(wanted, { mode, speedKmh, inVr: false, triple: false, menu: false }, { ...NO_CAMERA_FEEL });
  return { wanted, onCar: mode === "cockpit", speedKmh, fov: out.fovAddDeg, vignette: out.vignette, blur: out.radialBlur, shake: out.shake };
});

console.log(JSON.stringify({ dazzling, eased, feel }));
