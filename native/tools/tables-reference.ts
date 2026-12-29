/**
 * What the tables of the web version's Racing line, Endurance and Pit wall show, for `tests/field_rows_test.cpp`:
 * fingerprints of the texts and tones in the layouts rendered with React over made-up cars and races. From the
 * repository's root:
 *
 *   npx tsx native/tools/tables-reference.ts > native/tests/field_rows_reference.inc
 */
import "./css-stub";
import { capturedContext } from "./context-capture";
import { readFileSync } from "node:fs";
import path from "node:path";
import React from "react";
import { renderToStaticMarkup } from "react-dom/server";

// The page that a paged box opens on: remembered by the browser, or the state it starts with
let page = "tyres";
(globalThis as { window?: unknown }).window = {
  localStorage: { getItem: () => page },
  innerWidth: 1920,
  innerHeight: 1080,
  addEventListener: () => undefined,
  removeEventListener: () => undefined,
};
const useState = React.useState;
(React as { useState: unknown }).useState = (start: unknown) => useState(start === "tyres" ? page : start);

import { EnduranceHud } from "../../src/components/hud/styles/EnduranceHud";
import { PitWallHud } from "../../src/components/hud/styles/PitWallHud";
import { RacingLineHud } from "../../src/components/hud/styles/RacingLineHud";
import { completedLap } from "../../src/components/hud/third-party-data";
import { I18nProvider } from "../../src/i18n/I18nProvider";
import { F12026CarSim } from "../../src/lib/sim/f12026-car/F12026CarSim";
import { VW_SCIROCCO_SIM_PROFILE } from "../../src/lib/sim/road/VwSciroccoSim";
import { getActiveTrackData, setActiveTrack, type RawTrackJson } from "../../src/lib/track-data";
import type { CarTelemetry } from "../../src/types/f1";
import { printFingerprints, within } from "./fingerprint";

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

const render = (Style: unknown, t: CarTelemetry, over: Record<string, unknown> = {}, run: Record<string, unknown> = {}) =>
  renderToStaticMarkup(
    React.createElement(
      I18nProvider,
      null,
      React.createElement(
        Run.Provider,
        { value: { laps: [], fuelPerLapKg: null, startFuelKg: 0, sessionS: 0, lapBase: 0, ...run } },
        React.createElement(Style as React.FC<never>, { t, deltaS: null, map: MAP, revRange: [4000, 6000], lapInvalid: false, compound: "soft", ...over } as never),
      ),
    ),
  ).replace(/<!-- -->/g, "");
const between = (html: string, from: string, to: string) => {
  const a = html.indexOf(from);
  return a < 0 ? "" : html.slice(a, html.indexOf(to, a));
};
const drawn = (html: string) => html.replace(/<svg.*?<\/svg>/g, "");
const wordsIn = (html: string) => (drawn(html).match(/>[^<>]+</g) ?? []).map((m) => m.slice(1, -1).trim()).filter((m) => m !== "");
const list = (html: string) => [...html.matchAll(/<li.*?<\/li>/g)].map((m) => m[0]);

const COMPOUNDS = ["soft", "medium", "hard", "intermediate", "wet"];
/** A race of up to 12, each value drawn in an order that the test repeats */
const raceOf = () => {
  const n = 1 + pick(12);
  const meAt = pick(n);
  const phase = (["lights", "racing", "racing", "racing", "finished"] as const)[pick(5)];
  const lap = 1 + pick(5);
  const totalLaps = 1 + pick(6);
  const flag = pick(7);
  let gap = 0;
  const standings = Array.from({ length: n }, (_, i) => {
    const interval = i === 0 ? 0 : within(0, 40);
    gap += interval;
    const best = chance(0.3) ? undefined : Math.round(within(60000, 60020));
    return {
      isPlayer: i === meAt,
      driverCode: `D${i}`,
      teamColorHex: `#0000${String(10 + i)}`,
      lap: 1 + pick(5),
      gapToLeaderS: gap,
      intervalS: interval,
      bestLapMs: best,
      lastLapMs: best === undefined ? undefined : chance(0.5) ? best : best + Math.round(within(0, 5000)),
      penaltyS: chance(0.2) ? 5 : 0,
      trackS: within(0, LENGTH),
      raceDistM: within(0, 3000),
      compound: COMPOUNDS[pick(5)],
      ...(chance(0.1) ? { retired: true, dq: chance(0.5) } : chance(0.1) ? { finished: true } : {}),
    };
  });
  const split = (i: number) =>
    i >= 0 && i < n && chance(0.8) ? { driverCode: `D${i}`, gapS: within(0, 12), changeS: chance(0.2) ? undefined : chance(0.3) ? within(-0.06, 0.06) : within(-2, 2) } : undefined;
  const splits = { ahead: split(meAt - 1), behind: split(meAt + 1) };
  return {
    phase, lap, totalLaps, position: meAt + 1, fieldSize: n, standings, splits,
    yellow: flag === 1 || flag === 2, doubleYellow: flag === 2,
    vsc: flag === 3 ? { phase: "active", deltaS: 1 } : flag === 4 ? { phase: "ending", deltaS: 1 } : undefined,
    blueFlag: flag === 5,
  };
};
const telemetry = (over: Record<string, unknown>) => ({ ...BASE, bestLapTimeMs: null, lastLapTimeMs: null, outLap: false, ...over }) as unknown as CarTelemetry;

/** Endurance's order (gaps to the leader, or each to the next), the last laps and who holds the fastest */
const order = (): number[] => {
  const race = raceOf();
  const towerGaps = chance(0.5) ? "leader" : "interval";
  const html = between(render(EnduranceHud, telemetry({ race }), { towerGaps }), '<section aria-label="Running order"', "</section>");
  const rows = list(html).map((row) =>
    [...wordsIn(row), /aria-label="Race fastest lap"/.test(row) ? "fastest" : "", /text-\[13px\] leading-none text-lc-best/.test(row) ? "now" : "", /border-t-2/.test(row) ? "jump" : ""].join("|"),
  );
  return textOf(rows.join("/"));
};
/** Racing line's five round the player, with the flag */
const block = (): number[] => {
  const race = raceOf();
  const html = between(render(RacingLineHud, telemetry({ race })), '<section aria-label="Race position', "</section>");
  const flag = /mr-\[5px\] flex items-center px-4 bg-lc-(\w+)/.exec(html)![1];
  const word = wordsIn(html.slice(html.indexOf("mr-[5px] flex items-center px-4"), html.indexOf("<ol")))[0];
  const rows = list(html).map((row) => [...wordsIn(row), /pr-\[14px\] text-\[12px\] leading-none (?:text-lc-(\w+))?/.exec(row)![1] ?? ""].join("|"));
  return textOf([flag, word, ...rows].join("/"));
};
/** The Pit wall's cars near on the road */
const near = (): number[] => {
  const race = raceOf();
  const best = chance(0.3) ? null : within(20000, 200000);
  const html = render(PitWallHud, telemetry({ race, bestLapTimeMs: best }));
  const rows = html.slice(html.indexOf('aria-label="Relative"'), html.indexOf('aria-label="Speed, gear and pedals"')).split('role="row"').slice(1);
  return textOf(rows.map((row) => [...wordsIn(`<${row}`), /justify-end gap-\[5px\] text-\[12px\] text-lc-(\w+)/.exec(row)?.[1] ?? ""].join("|")).join("/"));
};
/** Endurance's cars near on the road, two a side */
const road = (): number[] => {
  const race = raceOf();
  const best = chance(0.3) ? null : within(20000, 200000);
  page = "relative";
  const html = render(EnduranceHud, telemetry({ race, bestLapTimeMs: best }));
  page = "tyres";
  const box = between(html, 'role="tabpanel"', "</section>");
  return textOf(list(box).map((row) => wordsIn(row).join("|")).join("/"));
};
/** Racing line's fuel page in a race or alone, with the Pit wall's margin */
const fuel = (): number[] => {
  const phase = (["lights", "racing", "racing", "finished"] as const)[pick(4)];
  const race = chance(0.6)
    ? { phase, lap: 1 + pick(5), totalLaps: chance(0.2) ? undefined : 1 + pick(8), position: 1, fieldSize: 1, standings: [{ isPlayer: true, driverCode: "YOU", teamColorHex: "#ffffff", lap: 1, gapToLeaderS: 0 }] }
    : undefined;
  const fuelKg = within(0.02, 60);
  const startFuelKg = chance(0.1) ? 0 : fuelKg + within(0, 20);
  const fuelPerLapKg = chance(0.2) ? null : within(0.5, 9);
  const t = telemetry({ race, fuelKg, trackProgress: within(0, 1) });
  page = "fuel";
  const html = render(RacingLineHud, t, {}, { startFuelKg, fuelPerLapKg });
  const wall = render(PitWallHud, t, {}, { startFuelKg, fuelPerLapKg });
  page = "tyres";
  const box = between(html, 'role="tabpanel"', "</section>");
  const share = /scaleX\(([^)]*)\)/.exec(box)![1];
  const margin = /Margin at flag<\/span>.*?text-lc-(gain|loss)">([^<]*)</.exec(wall.slice(0, wall.indexOf('aria-label="Fuel, energy')));
  return textOf([...wordsIn(`<${box}`), box.includes("bg-lc-caution") ? "low" : "", share, margin?.[1] ?? "", margin?.[2] ?? ""].join("|"));
};
/** Endurance's and the Pit wall's tyres, and what is broken on the car */
const tyres = (): number[] => {
  const lo = Math.round(within(60, 90));
  const hi = lo + Math.round(within(5, 40));
  const four = (make: () => number) => { const [a, b, c, d] = [make(), make(), make(), make()]; return [a, b, c, d]; };
  const warm = () => (chance(0.2) ? [lo, lo - 1, hi, hi + 1, hi + 10][pick(5)] : Math.round(within(0, 180)));
  const temps = four(warm);
  const bands = [0, 1, 2, 3].map(() => { const [a, b, c] = [warm(), warm(), warm()]; return [a, b, c]; });
  const psi = four(() => within(15, 40));
  const best = four(() => within(15, 40));
  const near = chance(0.5);
  const brakes = four(() => Math.round(within(0, 1200)));
  const worn = four(() => within(0, 110));
  const levels = () => four(() => (chance(0.6) ? 0 : chance(0.1) ? 0.12 : within(0, 1)));
  const [grain, blister, spot, dirt] = [levels(), levels(), levels(), levels()];
  const flat = four(() => (chance(0.1) ? 1 : 0)).map(Boolean);
  const level = () => (chance(0.5) ? 0 : chance(0.2) ? [0.1, 0.4][pick(2)] : within(0, 1));
  const [front, rear, left, right] = [level(), level(), level(), level()];
  const suspension = four(level);
  const damage = { front, rear, left, right, suspension, punctured: [flat[1], flat[0], flat[3], flat[2]], overall: 0.5, terminal: chance(0.05), steeringPull: "none" };
  const t = telemetry({
    tireTempsC: temps, tireBandTempsC: bands, tireOptimalTempC: [lo, hi], tirePressuresPsi: psi, tireOptimalPsi: near ? psi.map((p, i) => p - (best[i] - 27) / 20) : best,
    brakeTempsC: brakes, tireWearPct: worn, tireGrainLevel: grain, tireBlisterLevel: blister, tireFlatSpotSeverity: spot, tireDirtyLevel: dirt,
    practiceDamage: chance(0.1) ? undefined : damage,
  });
  const lap = render(EnduranceHud, t);
  const box = between(lap, 'role="tabpanel"', "</section>");
  const heats = [...box.matchAll(/w-\[7px\]" style="background-color:([^"]*)"/g)].map((m) => m[1]);
  const line = /tracking-\[0\.12em\] uppercase text-lc-(\w+)">([^<]*)</.exec(lap.slice(lap.indexOf('aria-label="Car condition')))!;
  const wall = between(render(PitWallHud, t), 'role="tabpanel"', 'role="group" aria-label="Fuel, energy');
  const strips = [...wall.matchAll(/text-lc-void bg-lc-(\w+)">.*?<\/span>([^<]*)</g)].map((m) => `${m[1]}${m[2]}`);
  const offsets = [...wall.matchAll(/ml-1 text-\[12px\] text-lc-(\w+)">([^<]*)</g)].map((m) => `${m[1]}${m[2]}`);
  return textOf([...wordsIn(`<${box}`), ...heats, line[1], line[2], ...strips, ...offsets].join("|"));
};
/** The Pit wall's sectors */
const sectors = (): number[] => {
  const some = () => (chance(0.3) ? null : within(20000, 40000));
  const bests = [some(), some(), some()];
  const times = [0, 1, 2].map((i) => (chance(0.1) ? 0 : chance(0.3) && bests[i] !== null ? bests[i]! + within(-1, 1) : within(20000, 40000)));
  const race = chance(0.5) ? { phase: "racing", lap: 1, totalLaps: 5, position: 1, fieldSize: 1, standings: [] } : undefined;
  const t = telemetry({ bestSectorTimesMs: bests, sectorTimesMs: times, currentSector: 1 + pick(3), outLap: chance(0.1), currentLapTimeMs: within(0, 90000), race });
  const html = between(render(PitWallHud, t), 'h-[22px] grid-cols-[44px', "Limits</span>");
  const rows = html.split('h-[25px]').slice(1, 4).map((row) => row.slice(0, row.indexOf("</div>")));
  return textOf(rows.map((row) => [...wordsIn(`<${row}`), /uppercase text-lc-(\w+)/.exec(row.slice(row.indexOf("tracking-[0.12em]")))?.[1] ?? ""].join("|")).join("/"));
};
const laps = (): number[] => {
  const some = () => (chance(0.2) ? 0 : within(20000, 40000));
  const lap = completedLap(1, within(40000, 120000), [some(), some(), some()], true);
  return [lap.ms, ...lap.sectorsMs.map((s) => s ?? -1)];
};

printFingerprints("tables-reference.ts", 1500, { order, block, near, road, fuel, tyres, sectors, laps });
