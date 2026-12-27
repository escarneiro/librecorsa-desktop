/**
 * The weather as it goes on in the web version, for `tests/weather_test.cpp`: `WeatherState` of `sim/weather.ts` in each
 * kind of weather, at several hours and paces, with cars that sweep the racing line; the water at places of the road; and
 * where it gathers (`topographicalPuddleFactor`); forecasts of one's own; and the rubber on the road
 * (`TrackEvolutionState`). From the repository's root:
 *
 *   npx tsx native/tools/weather-reference.ts > native/tests/weather_reference.json
 */
import { SURFACE_GRIP_PRESETS, TrackEvolutionState } from "../../src/lib/sim/track-evolution";
import { DEFAULT_SESSION_CONDITIONS, defaultWeatherNodesForPreset, nearestSkyCover, SKY_COVER_IDS, SKY_COVER_SPECS, TIME_OF_DAY_PRESETS, topographicalPuddleFactor, WEATHER_PRESETS, WeatherState, type SessionConditions, type TimeOfDayId, type WindDirectionOctant } from "../../src/lib/sim/weather";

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

/** Forecasts of one's own: two to eight moments, some wind that turns through north, some rain with only a chance */
const own = Array.from({ length: 24 }, (_, i) => {
  const [timeOfDay, timeScale] = HOURS[i % HOURS.length];
  const weatherNodes = Array.from({ length: 2 + (i % 7) }, () => ({
    sky: SKY_COVER_IDS[Math.floor(between(0, SKY_COVER_IDS.length))],
    rainChance: Math.round(between(-20, 120)) > 100 ? 100 : Math.max(0, Math.round(between(0, 100))),
    temperatureC: between(5, 35),
    humidityPct: Math.round(between(20, 100)),
    windSpeedKmh: between(0, 50),
    windDirectionOctant: Math.floor(between(0, 8)) as WindDirectionOctant,
  }));
  return { weather: WEATHER_PRESETS[i % WEATHER_PRESETS.length], timeOfDay, timeScale, seed: 1 + 37 * i, weatherNodes, ...(i % 3 ? { weatherDurationS: 300 + 400 * (i % 5) } : {}) };
});

const runs = [...starts, ...own].map((start: SessionConditions) => {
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
// What each kind brings, as the menu shows it
const usual = WEATHER_PRESETS.flatMap((weather) => TIME_OF_DAY_PRESETS.slice(0, 5).map((timeOfDay, i) => {
  const seed = 1 + 311 * i;
  return { weather, timeOfDay, seed, nodes: defaultWeatherNodesForPreset(weather, timeOfDay, seed).map((n) => [n.sky, n.rainChance, n.temperatureC, n.humidityPct, n.windSpeedKmh, n.windDirectionOctant]) };
}));
const skies = SKY_COVER_IDS.map((id) => [id, SKY_COVER_SPECS[id].label, SKY_COVER_SPECS[id].cloud, SKY_COVER_SPECS[id].rain, SKY_COVER_SPECS[id].defaultRainChance, SKY_COVER_SPECS[id].defaultHumidityPct]);

// The rubber: many passes in a few places, some of them wild, now and then rain; and what a car feels there
const rubber = SURFACE_GRIP_PRESETS.map((preset, k) => {
  const pace = [1, 5, 0.5, 2, 1, 0][k];
  const road = new TrackEvolutionState(LENGTH);
  road.reset(preset);
  road.timeScale = pace;
  const steps = [];
  for (let i = 0; i < 1200; i++) {
    const at = [between(-60, 60) + (i % 40 === 0 ? 900 : 0), between(-7, 7), between(-2, 2)];
    const sliding = i % 3 ? between(0, 4000) : between(2000, 90000);
    const seconds = i % 60 === 59 ? 0 : i % 6 ? between(0.002, 0.05) : between(1, 30);
    road.depositWheelPass(at[0], at[1], at[2], sliding, seconds);
    const rain = i % 25 === 24 ? between(-0.1, 1.2) : 0;
    const rained = between(0, 120);
    road.weatherWash(rain, rained);
    const look = [i % 4 ? at[0] + between(-20, 20) : between(-5000, 9000), between(-8, 8), between(-2, 2), i % 2 ? between(-0.1, 1.1) : 0, [1, 0.75, 0.5, 0][i % 4]];
    road.baseTrackTempC = between(10, 50);
    const s = road.sample(look[0], look[1], look[2], look[3], look[4]);
    steps.push([...at, sliding, seconds, rain, rained, ...look, road.baseTrackTempC, s.gripMultiplier, s.marbleLevel, s.rubberLevel, s.trackTempC, road.meanRacingLineRubber()]);
  }
  return { preset, pace, steps };
});
// The sky a cover and a rain look most like, and what little chances of rain come to: [seed, chance, the rain at first]
const nearest = Array.from({ length: 300 }, () => {
  const [cloud, rain] = [between(0, 1), between(0, 1) ** 2];
  return [cloud, rain, SKY_COVER_IDS.indexOf(nearestSkyCover(cloud, rain))];
});
const unlikely = Array.from({ length: 900 }, (_, i) => {
  const node = { sky: "overcast_storm" as const, rainChance: 1 + (i % 6), temperatureC: 20, humidityPct: 80, windSpeedKmh: 5, windDirectionOctant: 0 as WindDirectionOctant };
  return [i, node.rainChance, new WeatherState(LENGTH, { ...DEFAULT_SESSION_CONDITIONS, seed: i, weatherNodes: [node, node] }).rainIntensity];
});
process.stdout.write(JSON.stringify({ length: LENGTH, runs, puddles, usual, skies, rubber, nearest, unlikely }));
