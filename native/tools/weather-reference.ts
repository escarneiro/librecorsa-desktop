/**
 * The weather as it goes on in the web version, for `tests/weather_test.cpp`: `WeatherState` of `sim/weather.ts` in each
 * kind of weather, at several hours and paces, with cars that sweep the racing line; the water at places of the road; and
 * where it gathers (`topographicalPuddleFactor`). From the repository's root:
 *
 *   npx tsx native/tools/weather-reference.ts > native/tests/weather_reference.json
 */
import { topographicalPuddleFactor, WEATHER_PRESETS, WeatherState, type TimeOfDayId } from "../../src/lib/sim/weather";

/** mulberry32 from a fixed seed */
let seed = 0x3e4714a7;
function between(lo: number, hi: number): number {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = seed;
  t = Math.imul(t ^ (t >>> 15), t | 1);
  t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
  return lo + (((t ^ (t >>> 14)) >>> 0) / 4294967296) * (hi - lo);
}

const LENGTH = 4300;
const HOURS: [TimeOfDayId, number][] = [["midday", 0], ["dawn", 60], ["golden_hour", 5], ["night", 1], ["afternoon", 120]];
const starts = [...WEATHER_PRESETS, "dynamic" as const, "dynamic" as const, "dynamic" as const].flatMap((weather, k) => HOURS.map(([timeOfDay, timeScale], i) => ({ weather, timeOfDay, timeScale, seed: weather === "dynamic" ? 1 + 1237 * k + i : 1 })));

const runs = starts.map((start) => {
  const w = new WeatherState(LENGTH, start);
  // What there is to see: hour, cloud, rain, air, road, wind x and z, water off the line and on it
  const now = () => [w.clockH, w.cloudCover, w.rainIntensity, w.ambientC, w.trackTempC, w.windVxMs, w.windVzMs, w.waterMm, w.lineWaterMm];
  const first = now();
  const steps = [];
  for (let i = 0; i < 160; i++) {
    // A car: its place, metres from the line, m/s; sometimes too slow or too far off
    const car = [between(-200, 9000), between(-3, 3), between(0, 95)];
    const swept = between(0.002, 4);
    w.depositCarPass(car[0], car[1], car[2], swept);
    const seconds = i % 10 === 9 ? between(20, 200) : between(0.001, 0.5);
    w.step(seconds);
    const at = [i % 3 === 0 ? car[0] : between(-100, 5000), between(-8, 8), between(-3, 3)];
    steps.push([...car, swept, seconds, ...at, w.waterAt(at[0], at[1], at[2]), ...now()]);
  }
  return { ...start, first, steps };
});

// [s, lateral, banking, slope, half the width, share]
const puddles = Array.from({ length: 1500 }, (_, i) => {
  const of = [between(0, 6000), between(-9, 9), i % 3 ? between(-9, 9) : 0, i % 4 ? between(-14, 14) : between(-2.6, 2.6), i % 50 ? between(2, 9) : NaN];
  return [...of.map((x) => (Number.isNaN(x) ? null : x)), topographicalPuddleFactor(of[0], of[1], of[2], of[3], of[4])];
});
process.stdout.write(JSON.stringify({ length: LENGTH, runs, puddles }));
