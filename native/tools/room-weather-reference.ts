/**
 * A room's weather as the web version's players share it, for `tests/room_weather_test.cpp`: a host's `WeatherState`
 * goes on, tells what `snapshot` says, and a guest with weather of its own takes it (`applySync`), as they drive.
 *
 *   npx tsx native/tools/room-weather-reference.ts > native/tests/room_weather_reference.json
 */
import { DEFAULT_SESSION_CONDITIONS, SKY_COVER_IDS, sanitizeWeatherSync, TIME_OF_DAY_PRESETS, WEATHER_PRESETS, WeatherState, type SessionConditions, type WindDirectionOctant } from "../../src/lib/sim/weather";
import { SURFACE_GRIP_PRESETS } from "../../src/lib/sim/track-evolution";
import { mulberry32 } from "../../src/lib/audio/ui-sound";

const chance = mulberry32(20261231);
const between = (from: number, to: number) => from + (to - from) * chance();
const of = <T,>(list: readonly T[]) => list[Math.floor(chance() * list.length)];
const LENGTH = 4321;

const conditions = (): SessionConditions => ({
  ...DEFAULT_SESSION_CONDITIONS,
  weather: of(WEATHER_PRESETS),
  timeOfDay: of(TIME_OF_DAY_PRESETS),
  timeScale: of([0, 0, 1, 10, 60]),
  seed: 1 + Math.floor(between(0, 9999)),
  surfacePreset: of(SURFACE_GRIP_PRESETS),
  surfaceTimeScale: of([0, 1, 2]),
  ...(chance() < 0.3
    ? {
        weatherDurationS: of([600, 1800, 3600]),
        weatherNodes: Array.from({ length: 4 }, () => ({
          sky: of(SKY_COVER_IDS),
          rainChance: Math.round(between(0, 100)),
          temperatureC: Math.round(between(5, 35)),
          humidityPct: Math.round(between(20, 95)),
          windSpeedKmh: Math.round(between(0, 40)),
          windDirectionOctant: Math.floor(between(0, 8)) as WindDirectionOctant,
        })),
      }
    : {}),
});
const now = (w: WeatherState) => [w.clockH, w.cloudCover, w.rainIntensity, w.trackTempC, w.waterMm, w.lineWaterMm, w.weatherS];

const evenings = Array.from({ length: Number(process.env.WIDE ? 400 : 12) }, () => {
  const own = conditions();
  const guest = new WeatherState(LENGTH, own);
  let theirs = conditions();
  let host = new WeatherState(LENGTH, theirs);
  const steps = [];
  for (let i = 0; i < 24; i++) {
    // The host changes its mind now and then
    const changed = i === 0 || chance() < 0.12;
    if (changed) host = new WeatherState(LENGTH, (theirs = conditions()));
    const seconds = chance() < 0.2 ? between(60, 4000) : between(0.01, 5);
    const passes = [host, guest].map((w) => {
      const pass: [number, number, number, number] = [between(0, LENGTH), between(-2, 2), between(10, 80), between(0.1, 9)];
      w.step(seconds);
      w.depositCarPass(...pass);
      return pass;
    });
    const said = sanitizeWeatherSync(JSON.parse(JSON.stringify(host.snapshot())))!;
    const restarted = guest.applySync(said);
    steps.push({ ...(changed ? { theirs } : {}), seconds, passes, said, restarted, after: now(guest) });
  }
  return { own, steps };
});
process.stdout.write(JSON.stringify({ length: LENGTH, evenings }));
