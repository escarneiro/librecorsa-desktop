/**
 * What the web version's Trackside and Minimal show, for `tests/layout_parts_test.cpp`: fingerprints of the parts that the
 * desktop port works out in `hud/layout_parts`, taken from the layouts rendered with React over made-up cars and races: the
 * session's strip, the cars near on the road, the tyres with their brakes, the revs and the rev lights. From the
 * repository's root:
 *
 *   npx tsx native/tools/layouts-reference.ts > native/tests/layout_parts_reference.inc
 */
import "./css-stub";
import { capturedContext } from "./context-capture";
import { readFileSync } from "node:fs";
import path from "node:path";
import React from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { MinimalHud } from "../../src/components/hud/styles/MinimalHud";
import { TracksideHud } from "../../src/components/hud/styles/TracksideHud";
import { I18nProvider } from "../../src/i18n/I18nProvider";
import { F12026CarSim } from "../../src/lib/sim/f12026-car/F12026CarSim";
import { VW_SCIROCCO_SIM_PROFILE } from "../../src/lib/sim/road/VwSciroccoSim";
import { getActiveTrackData, setActiveTrack, type RawTrackJson } from "../../src/lib/track-data";
import type { CarTelemetry } from "../../src/types/f1";
import { around, printFingerprints, within } from "./fingerprint";

const chance = (share: number) => within(0, 1) < share;
const pick = (n: number) => Math.floor(within(0, n));
const textOf = (s: string): number[] => {
  const bytes = Buffer.from(s, "utf8");
  if (process.env.LINES) console.error(s);
  return [bytes.length, ...bytes];
};
const ROOT = path.resolve(__dirname, "../..");
setActiveTrack("test_pad", JSON.parse(readFileSync(path.join(ROOT, "test-content/tracks/test_pad/track_data.json"), "utf8")) as RawTrackJson);
const BASE: CarTelemetry = new F12026CarSim(getActiveTrackData(), null, VW_SCIROCCO_SIM_PROFILE).telemetry;
const LENGTH = 1000;
const MAP = { w: 100, h: 100, points: [[0, 0], [100, 0], [100, 100]], path: "M0 0", sectorPaths: ["", "", ""], lengthM: LENGTH, unitsPerM: 0.1 };
const Run = capturedContext("sessionS");

const render = (Style: unknown, t: CarTelemetry, over: Record<string, unknown> = {}, sessionS = 0, lapBase = 0) => {
  const props = { t, deltaS: null, map: MAP, revRange: [4000, 6000], lapInvalid: false, compound: "soft", ...over };
  const run = { laps: [], fuelPerLapKg: null, startFuelKg: 0, sessionS, lapBase };
  return renderToStaticMarkup(
    React.createElement(I18nProvider, null, React.createElement(Run.Provider, { value: run }, React.createElement(Style as React.FC<never>, props as never))),
  ).replace(/<!-- -->/g, "");
};
const section = (html: string, label: string) => {
  const from = html.indexOf(`<section aria-label="${label}"`);
  return from < 0 ? "" : html.slice(from, html.indexOf("</section>", from));
};
const wordsIn = (html: string) => (html.replace(/<svg.*?<\/svg>/g, "").match(/>[^<>]+</g) ?? []).map((m) => m.slice(1, -1).trim()).filter((m) => m !== "");

const session = (): number[] => {
  const seconds = pick(3) === 0 ? within(3000, 9000) : within(0, 4000);
  const racing = chance(0.8);
  const lap = 1 + pick(6);
  const laps = 1 + pick(6);
  const phase = (["lights", "racing", "racing", "finished"] as const)[pick(4)];
  const flag = pick(6);
  const mine = pick(4);
  const leaderLap = lap + pick(2);
  const me = { isPlayer: true, driverCode: "YOU", teamColorHex: "#ffffff", lap, gapToLeaderS: 1, trackS: within(0, LENGTH), raceDistM: 0, retired: phase === "finished" && mine === 0, dq: phase === "finished" && mine === 1, finished: phase === "finished" && mine > 1 };
  const other = { isPlayer: false, driverCode: "AAA", teamColorHex: "#ff0000", lap: leaderLap, gapToLeaderS: 0, trackS: within(0, LENGTH), raceDistM: 0 };
  const t = {
    ...BASE,
    lapCount: lap,
    outLap: false,
    race: racing
      ? { phase, lap, totalLaps: laps, position: 2, fieldSize: 2, standings: [other, me], yellow: flag === 1 || flag === 2, doubleYellow: flag === 2, vsc: flag === 3 ? { phase: "active", deltaS: 1 } : flag === 4 ? { phase: "ending", deltaS: 1 } : undefined, blueFlag: flag === 5 }
      : undefined,
  } as unknown as CarTelemetry;
  const html = section(render(TracksideHud, t, {}, seconds), "Session");
  if (html === "") return textOf("none");
  const tone = /tracking-\[0\.14em\] uppercase text-lc-(\w+)/.exec(html)?.[1] ?? "none";
  const rule = /-skew-x-12 bg-lc-(\w+)/.exec(html)?.[1];
  return textOf([...wordsIn(html), tone, rule, /tracking-\[0\.14em\][^>]*><svg/.test(html) ? "chequered" : "", html.includes("uppercase text-lc-caution\">" + `Lap`) ? "last" : ""].join("|"));
};

const relative = (): number[] => {
  const n = 1 + pick(9);
  const meAt = pick(n);
  const phase = chance(0.1) ? "lights" : "racing";
  const standings = Array.from({ length: n }, (_, i) => ({
    isPlayer: i === meAt, driverCode: `D${i}`, teamColorHex: `#0000${String(10 + i)}`, lap: 1 + pick(3), gapToLeaderS: within(0, 90),
    trackS: within(0, LENGTH), raceDistM: within(0, 3000), retired: i !== meAt && chance(0.1), finished: i !== meAt && chance(0.05),
  }));
  const split = (i: number) => (i >= 0 && i < n && chance(0.8) ? { driverCode: `D${i}`, gapS: within(0, 12), changeS: chance(0.2) ? undefined : chance(0.3) ? within(-0.06, 0.06) : within(-2, 2) } : undefined);
  const splits = { ahead: split(meAt - 1), behind: split(meAt + 1) };
  const best = chance(0.3) ? null : within(20000, 200000);
  const t = { ...BASE, bestLapTimeMs: best, lastLapTimeMs: null, race: { phase, lap: 1, totalLaps: 5, position: meAt + 1, fieldSize: n, standings, splits } } as unknown as CarTelemetry;
  const html = section(render(TracksideHud, t), "Nearby cars");
  const rows = html.split('<div class="mt-[3px]').slice(1).map((row) => {
    const trend = /text-\[14px\] leading-none text-lc-(\w+)/.exec(row)?.[1];
    // At the lights it colours nothing
    return [...wordsIn(row), phase === "lights" ? "slate" : trend].join("|");
  });
  return textOf(rows.join("/"));
};

const tyres = (): number[] => {
  const lo = Math.round(within(60, 90));
  const hi = lo + Math.round(within(5, 40));
  const four = (make: () => number) => { const [a, b, c, d] = [make(), make(), make(), make()]; return [a, b, c, d]; };
  const temps = four(() => (chance(0.2) ? [lo - 25, lo, hi, hi + 10, hi + 15, 0][pick(6)] : Math.round(within(0, 180))));
  const psi = four(() => within(15, 40));
  const brakes = four(() => (chance(0.2) ? [200, 450, 850, 1000][pick(4)] : Math.round(within(0, 1200))));
  const flat = four(() => (chance(0.2) ? 1 : 0)).map(Boolean);
  const t = {
    ...BASE, tireTempsC: temps, tireOptimalTempC: [lo, hi], tirePressuresPsi: psi, brakeTempsC: brakes,
    practiceDamage: { punctured: [flat[1], flat[0], flat[3], flat[2]] },
  } as unknown as CarTelemetry;
  const html = section(render(TracksideHud, t), "Tyres and brakes");
  const looks = (html.match(/background-color:[^"]*"/g) ?? []).map((m) => m.slice(17, -1));
  const inks = (html.match(/place-items-center text-\[14px\][^"]*"/g) ?? []).map((m) => (m.includes("text-lc-chalk") ? "light" : "dark"));
  return textOf([...wordsIn(html), ...looks, ...inks].join("|"));
};

const revs = (): number[] => {
  const start = around(3000, 8000);
  const full = chance(0.05) ? start : start + within(100, 2000);
  const rpm = chance(0.5) ? Math.round(within(0, 9000)) : Math.round(around(start - 1000, full + 500));
  const t = { ...BASE, rpm } as unknown as CarTelemetry;
  const over = { revRange: [start, full] };
  const bare = render(MinimalHud, t, over);
  const strip = /grid-cols-12[^>]*>([\s\S]*?)<\/div>/.exec(bare)![1];
  const lights = [...strip.matchAll(/<i class="[^"]*"( style="background-color:var\(--color-lc-(\w+)\))?/g)].map((l) => l[2] ?? "off");
  const dial = section(render(TracksideHud, t, over), "Speed, revs and gear");
  return textOf([...lights, /stroke-dasharray="([^ ]*) 100"/.exec(dial)![1], /text-\[17px\][^>]*>([^<]*)</.exec(dial)![1]].join("|"));
};

printFingerprints("layouts-reference.ts", 3000, { session, relative, tyres, revs });
