/**
 * The hour's sun, temperatures and light as the web version has them, for `tests/day_clock_test.cpp` and
 * `tests/daylight_test.cpp`: `sunPosition` and the temperatures through the day (sim/weather.ts, and as its
 * `WeatherState` steps through a clear one), and what its own `createGoldenHourEnvironment` sets on the scene's lights,
 * haze, exposure and classic sky with the sun at every height, clear, cloudy and in rain. It draws no picture (`bare`).
 * And its colour grade's table for weather and time (grade-lut.ts), at some of its texels, on a circuit with no look
 * of its own.
 * From the repository's root:
 *
 *   npx tsx native/tools/daylight-reference.ts > native/tests/daylight_reference.json
 */
import * as THREE from "three";
import { createGoldenHourEnvironment, nightShareOf } from "../../src/lib/render/golden-hour-environment";
import { GRADE_LUT_DELTA_SCALE, GRADE_LUT_SIZE, createGradeLut } from "../../src/lib/render/grade-lut";
import {
  DEFAULT_SESSION_CONDITIONS,
  TIME_OF_DAY_HOURS,
  TIME_OF_DAY_PRESETS,
  WeatherState,
  ambientTempC,
  sunPosition,
  trackTargetTempC,
} from "../../src/lib/sim/weather";

/** mulberry32 from a fixed seed */
let seed = 0x7a10da70;
function between(lo: number, hi: number): number {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = seed;
  t = Math.imul(t ^ (t >>> 15), t | 1);
  t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
  return lo + (((t ^ (t >>> 14)) >>> 0) / 4294967296) * (hi - lo);
}

const times = Object.fromEntries(TIME_OF_DAY_PRESETS.map((id) => [id, TIME_OF_DAY_HOURS[id]]));

// [hour, cloud, rain, wetness, elevation, azimuth, air, road]
const hours = Array.from({ length: 400 }, (_, i) => {
  const hour = i < 48 ? i / 2 : between(0, 24);
  const clear = i % 4 < 2;
  const [cloud, rain, wet] = clear ? [0, 0, 0] : [between(0, 1), between(0, 1), between(0, 1)];
  const sun = sunPosition(hour);
  return [hour, cloud, rain, wet, sun.elevationDeg, sun.azimuthDeg, ambientTempC(hour, cloud, rain), trackTargetTempC(hour, cloud, rain, wet)];
});

// A clear day going on: from one of its times, at a pace; [seconds, hour, air, road] after each step
const days = [["dawn", 60], ["midday", 0], ["golden_hour", 1], ["dusk", 15], ["night", 60], ["afternoon", 120], ["dawn", 0.5]].map(([from, pace]) => {
  const weather = new WeatherState(4000, { ...DEFAULT_SESSION_CONDITIONS, timeOfDay: from as (typeof TIME_OF_DAY_PRESETS)[number], timeScale: pace as number });
  const steps = [];
  for (let i = 0; i < 150; i++) {
    const seconds = i % 10 === 9 ? between(10, 100) : between(0.001, 0.5);
    weather.step(seconds);
    steps.push([seconds, weather.clockH, weather.ambientC, weather.trackTempC]);
  }
  return { from, pace, steps };
});

const scene = new THREE.Scene();
const renderer = { toneMappingExposure: 1, xr: {}, shadowMap: {}, capabilities: {} } as unknown as THREE.WebGLRenderer;
const env = createGoldenHourEnvironment(renderer, scene, { bare: true });
const rgb = (c: THREE.Color, by = 1) => [c.r * by, c.g * by, c.b * by];
const GROUND = new THREE.Color(0x3a3833);

const lights = Array.from({ length: 700 }, (_, i) => {
  // The curves' own points too, then anywhere
  const elevation = i < 100 ? i - 24 : between(-30, 80);
  const azimuth = between(0, 360);
  const clear = i < 100 || i % 3 === 0;
  const [cloud, rain] = clear ? [0, 0] : [i % 7 === 0 ? 1 : between(0, 1), i % 2 ? between(0, 1) : 0];
  env.setConditions({ elevationDeg: elevation, azimuthDeg: azimuth, cloud, rain });
  const { sunLight, fillLight, sunDirection } = env;
  const fog = scene.fog as THREE.FogExp2;
  const u = env.sky.material.uniforms;
  const sky = u.sunPosition.value as THREE.Vector3;
  // The ground of the web's SkyBaker, as it lights it (Lambert)
  const least = 0.6 * THREE.MathUtils.clamp((sky.y + 0.08) / 0.22, 0.05, 1);
  const above = Math.max(fillLight.intensity, least);
  const square = sunLight.intensity * Math.max(sunDirection.y, 0);
  const ground = (["r", "g", "b"] as const).map((k) => (GROUND[k] / Math.PI) * (sunLight.color[k] * square + fillLight.color[k] * above));
  return {
    at: [elevation, azimuth, cloud, rain],
    toSun: sunDirection.toArray(),
    sun: rgb(sunLight.color, sunLight.intensity),
    fromAbove: rgb(fillLight.color, fillLight.intensity),
    fromBelow: rgb(fillLight.groundColor, fillLight.intensity),
    haze: [...rgb(fog.color), fog.density],
    exposure: renderer.toneMappingExposure,
    surroundings: scene.environmentIntensity,
    night: nightShareOf(elevation),
    sky: {
      toSun: [...sky.toArray(), u.skyRadianceScale.value],
      look: [u.turbidity.value, u.rayleigh.value, u.nightSky.value, u.nightStars.value, u.rainVeil.value, u.cloudCoverage.value, u.cloudDensity.value],
    },
    ground,
  };
});

// Texels: [r, g, b, the change of each]
const looks = Array.from({ length: 120 }, (_, i) => {
  const elevation = i < 40 ? i - 20 : between(-30, 40);
  const [cloud, rain] = i < 40 ? [0, 0] : [between(0, 1), i % 2 ? between(0, 1) : 0];
  const lut = createGradeLut();
  lut.update({ night: nightShareOf(elevation), elevationDeg: elevation, cloud, rain, trackId: "test_pad" });
  const data = lut.texture.image.data as Uint8Array;
  const n = GRADE_LUT_SIZE;
  const texels = Array.from({ length: 24 }, () => {
    const at = [0, 1, 2].map(() => Math.floor(between(0, n)));
    const texel = 4 * (at[0] + n * (at[1] + n * at[2]));
    return [...at.map((x) => x / (n - 1)), ...[0, 1, 2].map((c) => (lut.mix * (data[texel + c] - 128)) / 255 / GRADE_LUT_DELTA_SCALE)];
  });
  return { at: [elevation, cloud, rain], on: lut.mix > 0, texels };
});

process.stdout.write(JSON.stringify({ times, hours, days, lights, looks }));
