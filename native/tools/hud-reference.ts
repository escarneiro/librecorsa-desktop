/**
 * What the web version's HUD writes and works out, for `tests/hud_test.cpp` to compare `core/js_text`, `sim/rev_range`,
 * `sim/lap_delta` and `hud/hud_format` with: fingerprints of the lap times, the clock, the deltas, the speed and gear,
 * the rev lights, the ideal and foretold laps over made-up inputs, and the lap delta tracker over made-up drives; and
 * for `hud/blade`, what the web's Blade layout itself shows (rendered to HTML with React, as in the browser) of a
 * Scirocco's telemetry with made-up speeds, revs, laps and deltas.
 * Text is hashed as its UTF-16 code units. From the repository's root:
 *
 *   npx tsx native/tools/hud-reference.ts > native/tests/hud_reference.inc
 *
 * With BLADE_LINES=1 it writes each Blade line it hashes to stderr
 */
import "./css-stub";
import { capturedContext } from "./context-capture";
import { readFileSync } from "node:fs";
import path from "node:path";
import React from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { HudLiveDerived } from "../../src/components/hud/hot-hud-writer";
import { BladeHud } from "../../src/components/hud/styles/BladeHud";
import { I18nProvider } from "../../src/i18n/I18nProvider";
import { F12026CarSim } from "../../src/lib/sim/f12026-car/F12026CarSim";
import { VW_SCIROCCO_SIM_PROFILE } from "../../src/lib/sim/road/VwSciroccoSim";
import { getActiveTrackData, setActiveTrack, type RawTrackJson } from "../../src/lib/track-data";
import type { CarTelemetry } from "../../src/types/f1";
import { formatDeltaFit, formatLapClock, formatLapTime, formatSpeed, deltaDigits } from "../../src/components/hud/hud-format";
import { formatDelta } from "../../src/components/ui/badges/DeltaBadge";
import { ersStateOf } from "../../src/components/hud/styles/game-style-parts";
import { aeroNotice, aeroReadout } from "../../src/components/hud/aero-label";
import { ersButtons } from "../../src/components/hud/ers-buttons";
import { gearLabel } from "../../src/components/hud/styles/hud-style-parts";
import { idealLapMs, predictedLapMs } from "../../src/components/hud/third-party-data";
import { revLedBand, revLeds } from "../../src/lib/sim/rev-range";
import { LapDeltaTracker } from "../../src/lib/sim/lap-delta";
import type { UnitSettings } from "../../src/lib/settings/units";
import { around, inputAt, printFingerprints, within } from "./fingerprint";

const COUNT = 100000;
const chance = (share: number) => within(0, 1) < share;
const codes = (s: string): number[] => Array.from({ length: s.length }, (_, i) => s.charCodeAt(i));
/** A string as numbers, its length first (so "ab" + "c" differs from "a" + "bc") */
const textOf = (s: string): number[] => [s.length, ...codes(s)];
const KMH = { speed: "kmh" } as UnitSettings;
const MPH = { speed: "mph" } as UnitSettings;

/** A time in ms: mostly a lap's, now and then none, a zero, a broken one or one of hours */
function lapMs(): number | null {
  const pick = within(0, 1);
  if (pick < 0.05) return null;
  if (pick < 0.1) return around(-5000, 5000);
  if (pick < 0.15) return within(0, 3) * 3_600_000;
  if (pick < 0.2) return Math.round(within(0, 200)) * 1000 + [0, 0.5, 999.5, 999.9999][Math.floor(within(0, 4))];
  return around(0, 300_000);
}

/** A delta in s: mostly small, ties at the rounding, now and then far off or broken */
function deltaS(i: number): number {
  const pick = within(0, 1);
  if (pick < 0.25) return inputAt(i);
  if (pick < 0.4) return (Math.round(within(-20000, 20000)) + 0.5) / 1000;
  if (pick < 0.5) return Math.round(within(-200, 200)) / 16;
  if (pick < 0.6) return [9.9995, 9.9996, 99.995, 99.96, 999.9, 999.95, 1000, -0.0005, 0.0004999, 1e21, -1e21, 5e-7][Math.floor(within(0, 12))];
  return around(-3, 3);
}

/** toFixed over every size and number of decimals, the ties at each place included */
function toFixedCase(i: number): number[] {
  const digits = Math.floor(within(0, 21));
  const pick = within(0, 1);
  const x =
    pick < 0.4
      ? inputAt(i)
      : pick < 0.7
        ? (Math.round(within(-1e6, 1e6)) + 0.5) / 2 ** Math.floor(within(0, 12))
        : pick < 0.85
          ? around(-1e21, 1e21)
          : around(-1, 1) * 10 ** Math.floor(within(-8, 22));
  return textOf(x.toFixed(digits));
}

/**
 * The tracker over a made-up drive: laps of a circuit at a pace that wanders, the updates at a frame's distance (with
 * gaps, jumps back, a restart, a lap that ends short of the line), and its delta, reference and gaps read each time
 */
function trackerCase(): number[] {
  const length = Math.floor(within(200, 6000));
  const tracker = new LapDeltaTracker(within(0, 1) < 0.02 ? around(-10, 300) : length);
  const out: number[] = [];
  let lapCount = Math.floor(within(0, 3));
  let lapMs = 0;
  let s = within(0, length);
  let best: number | null = null;
  let last: number | null = null;
  let runId = 0;
  const pace = within(20, 90);
  const steps = Math.floor(within(50, 1500));
  for (let k = 0; k < steps; k++) {
    const frame = within(0.004, 0.05) * 1000;
    const speed = pace * within(0.6, 1.4);
    lapMs += frame;
    s += (speed * frame) / 1000;
    if (chance(0.002)) s -= within(0, 200);
    if (chance(0.002)) s += within(0, 400);
    if (s >= length) {
      s -= length;
      last = chance(0.1) ? null : lapMs;
      if (last !== null && (best === null || last < best) && chance(0.9)) best = last;
      lapCount++;
      lapMs = 0;
    }
    // A restart: back to the grid, anywhere round the lap
    if (chance(0.001)) {
      runId++;
      s = within(0, length);
    }
    if (chance(0.0005)) tracker.reset();
    const sample = {
      lapCount: chance(0.001) ? NaN : lapCount,
      lastLapTimeMs: last,
      bestLapTimeMs: chance(0.01) ? null : best,
      trackDistanceM: chance(0.003) ? around(-50, length + 50) : s,
      currentLapTimeMs: chance(0.003) ? around(-10, 10) : lapMs,
      runId,
    };
    tracker.update(sample);
    const d = tracker.delta(sample);
    const at = around(-20, length + 20);
    const ref = tracker.referenceTimeMs(at);
    const gap = tracker.referenceGapS(around(-10, length), around(-10, length), length);
    out.push(d === null ? -1e300 : d, ref === null ? -1e300 : ref, gap === null ? -1e300 : gap, tracker.hasReference ? 1 : 0);
  }
  return out;
}

/** A Scirocco's whole telemetry, as the simulation gives it, for the made-up values to go into */
const ROOT = path.resolve(__dirname, "../..");
setActiveTrack("test_pad", JSON.parse(readFileSync(path.join(ROOT, "test-content/tracks/test_pad/track_data.json"), "utf8")) as RawTrackJson);
const BASE: CarTelemetry = new F12026CarSim(getActiveTrackData(), null, VW_SCIROCCO_SIM_PROFILE).telemetry;
const MAP = { w: 100, h: 100, points: [[0, 0], [100, 0], [100, 100]], path: "M0 0", sectorPaths: ["", "", ""], lengthM: 1000, unitsPerM: 0.1 };
/** The glyphs it puts before a text, by their first path: the trend's arrows and the track limits' mark */
const GLYPHS: Record<string, string> = { "M12 5.5 19.5 18h-15Z": "up", "M12 18.5 4.5 6h15Z": "down", "M9 2v20": "mark" };

/** The tone a class list gives its text: text-lc-<name>, the last one, or none */
const toneOf = (classes: string) => [...classes.matchAll(/\btext-lc-([\w-]+)/g)].pop()?.[1] ?? "";
/** What an element's content shows: its text (in a span of its own beside a glyph), and which glyph stands before it */
function shown(inner: string): string {
  const d = /<path d="([^"]*)"/.exec(inner)?.[1];
  const glyph = d === undefined ? "" : (GLYPHS[d] ?? `unknown glyph ${d}`);
  return `${glyph}/${inner.replace(/<svg[\s\S]*?<\/svg>|<\/?span[^>]*>/g, "")}`;
}
function one(html: string, re: RegExp): RegExpExecArray {
  const m = re.exec(html);
  if (!m) throw new Error(`not found: ${re}`);
  return m;
}

/**
 * The Blade's ported parts as they show in its HTML, one line: speed and unit, gear and its tile, each rev light's
 * colour, delta (text, tone, bar), revs (text, colour, bar), clock and its tag, last, best, optimal, predicted
 */
function bladeLine(html: string): string {
  html = html.replace(/<!-- -->/g, "");
  const parts: string[] = [];
  const speed = one(html, /aria-label="Speed">[\s\S]*?text-\[52px\][^"]*">([^<]*)<\/span>[\s\S]*?text-lc-slate">([^<]*)<\/span>/);
  parts.push(speed[1], speed[2]);
  const tile = one(html, /-ml-\[58px\][^"]*bg-lc-(\w+)"><b class="lc-disp[^"]*">([^<]*)<\/b>/);
  parts.push(tile[2], tile[1]);
  for (const strip of [/right-\[calc\(50%\+62px\)\][^>]*>([\s\S]*?)<\/div>/, /left-\[calc\(50%\+72px\)\][^>]*>([\s\S]*?)<\/div>/]) {
    const lights = [...one(html, strip)[1].matchAll(/<i class="[^"]*"( style="background-color:var\(--color-lc-(\w+)\))?/g)];
    parts.push(lights.map((l) => l[2] ?? "off").join(","));
  }
  const delta = one(html, /text-\[33px\] tracking-\[-0\.02em\] whitespace-nowrap ([^"]*)">([^<]*)<\/span>/);
  parts.push(delta[2], toneOf(delta[1]));
  const bar = /<i class="absolute inset-y-0 w-1\/2 (right|left)-1\/2 origin-\w+ bg-lc-(\w+)" style="transform:scaleX\(([^)]*)\)"/.exec(html);
  parts.push(bar ? `${bar[1]}:${bar[2]}:${bar[3]}` : "none");
  const rpm = one(html, />RPM<\/span>[\s\S]*?text-\[27px\]">([^<]*)<\/span>[\s\S]*?background-color:var\(--color-lc-(\w+)\);transform:scaleX\(([^)]*)\)/);
  parts.push(rpm[1], rpm[2], rpm[3]);
  const clock = one(html, /text-\[40px\][^"]*whitespace-nowrap ([^"]*)">([^<]*)<\/span>/);
  parts.push(clock[2], toneOf(clock[1]));
  const tag = one(html, />Lap time<\/span><span[^>]*class="([^"]*)"[^>]*>([\s\S]*?)<\/span><\/span>/);
  parts.push(shown(tag[2]), toneOf(tag[1]));
  for (const m of html.matchAll(/<b class="lc-mono text-\[16px\] leading-none font-semibold whitespace-nowrap([^"]*)">([\s\S]*?)<\/b>/g)) parts.push(shown(m[2]), toneOf(m[1]));
  return parts.join("|");
}

/** The Blade over made-up values: speeds, gears, revs about a rev range, deltas, laps (some of them none or broken) */
function bladeCase(i: number): number[] {
  const speedKmh = chance(0.1) ? inputAt(i) : around(-5, 380);
  const gear = Math.floor(within(-1, 9));
  const start = around(3000, 8000);
  const full = chance(0.05) ? start : start + within(100, 2000);
  const rpm = chance(0.1) ? inputAt(i) : chance(0.5) ? Math.round(within(0, 9000)) : around(start - 1000, full + 500);
  const delta = chance(0.15) ? null : deltaS(i);
  const now = lapMs() ?? 0;
  const outLap = chance(0.2);
  const last = lapMs();
  const best = chance(0.3) ? last : lapMs();
  const lastLapValid = chance(0.7);
  const lapInvalid = chance(0.15);
  const sector = () => (chance(0.1) ? null : chance(0.1) ? around(-10, 10) : around(0, 60000));
  const s0 = sector();
  const s1 = sector();
  const s2 = sector();
  const t: CarTelemetry = {
    ...BASE,
    speedKmh,
    gear,
    rpm,
    currentLapTimeMs: now,
    outLap,
    lastLapTimeMs: last,
    bestLapTimeMs: best,
    lastLapValid,
    bestSectorTimesMs: [s0, s1, s2],
  };
  const props = { t, deltaS: delta, map: MAP, revRange: [start, full], lapInvalid };
  const line = bladeLine(renderToStaticMarkup(React.createElement(I18nProvider, null, React.createElement(BladeHud, props as never))));
  // BLADE_LINES=1: each line on stderr, to set beside the test's (`LCD_BLADE_LINES=1`)
  if (process.env.BLADE_LINES) console.error(`${i} ${line}`);
  return textOf(line);
}

/** The rest of the Blade: the sectors, tyres, fuel and electronics, one line */
function cellsLine(html: string): string {
  html = html.replace(/<!-- -->/g, "");
  const parts: string[] = [];
  // Time, tone, tag, the colour of a done one, how far the running one is
  for (const m of html.matchAll(/<div class="min-w-0 pb-\[7px\]"><i aria-hidden="true" class="[^"]*"( style="background-color:var\(--color-lc-(\w+)\))?[^>]*>(?:<u [^>]*scaleX\(([^)]*)\)[^>]*><\/u>)?<\/i><p[^>]*><b class="([^"]*)">([^<]*)<\/b><em[^>]*>([^<]*)<\/em>/g))
    parts.push(m[5], toneOf(m[4]), m[6], m[2] ?? "", !m[3] || m[3] === "0.000" ? "none" : m[3]);
  if (parts.length !== 15) throw new Error("not three sectors");
  const best = [...html.matchAll(/<b class="lc-mono text-\[16px\] leading-none font-semibold whitespace-nowrap([^"]*)">([\s\S]*?)<\/b>/g)][1];
  parts.push(toneOf(best[1]));
  const tag = one(html, />Lap time<\/span><span[^>]*class="([^"]*)"[^>]*>([\s\S]*?)<\/span><\/span>/);
  parts.push(shown(tag[2]));
  const plate = html.slice(html.indexOf('aria-label="Tyres"'));
  const word = one(plate, /<b class="[^"]*">([^<]*)<\/b><\/span><span class="([^"]*)">([^<]*)<\/span>/);
  parts.push(word[1], word[3], toneOf(word[2]));
  const corners = [...plate.matchAll(/<span aria-label="([^"]*)" class="[^"]*text-\[16px\]"(?: style="color:([^"]*)")?><i[^>]*style="background-color:([^"]*)"><\/i>(?:<span>([^<]*)<\/span>)?/g)];
  if (corners.length !== 4) throw new Error(`${corners.length} corners`);
  for (const m of corners) parts.push(m[4] ?? "flat", m[2] ?? "", m[3]);
  const fuel = one(plate, />Fuel<\/span>[\s\S]*?text-\[27px\] ([^"]*)">([^<]*)<\/span>[\s\S]*?mt-auto[^>]*><span class="([^"]*)">([^<]*)<\/span>(?:<span title="[^"]*" class="([^"]*)">([^<]*)<\/span>)?<\/div>/);
  parts.push(fuel[2], toneOf(fuel[1]), fuel[4], toneOf(fuel[3]), fuel[6] ?? "", toneOf(fuel[5] ?? ""));
  const dials = [...plate.matchAll(/<span(?: title="[^"]*")? class="flex flex-col items-start gap-\[7px\]"><span class="([^"]*)">(\w+)<\/span><span class="([^"]*)">([^<]*)<\/span>/g)];
  if (dials.length !== 4) throw new Error(`${dials.length} dials`);
  for (const m of dials) parts.push(m[2], m[1].includes("bg-lc-caution") ? "working" : "", m[4], toneOf(m[3]));
  return parts.join("|");
}
function cellsCase(i: number): number[] {
  const pick = <T,>(of: readonly T[]): T => of[Math.floor(within(0, of.length))];
  const temp = () => (chance(0.1) ? pick([60, 85, 95, 105, 110, 115, 125, 45]) : around(10, 160));
  const [t0, t1, t2, t3] = [temp(), temp(), temp(), temp()];
  const wear = () => (chance(0.1) ? pick([50, 50.5, 75, 75.4, 100, 130]) : around(0, 100) * (chance(0.5) ? 0.4 : 1));
  const [w0, w1, w2, w3] = [wear(), wear(), wear(), wear()];
  const lo = Math.round(within(60, 90));
  const hi = lo + Math.round(within(5, 40));
  const damaged = chance(0.3);
  const flats = [chance(0.3), chance(0.3), chance(0.3), chance(0.3)];
  const compound = pick(["soft", "medium", "hard", "intermediate", "wet"] as const);
  const fuel = chance(0.1) ? 0 : around(0, 90);
  const perLap = chance(0.3) ? null : chance(0.1) ? 0.01 : within(0.4, 4);
  const now = lapMs() ?? 0;
  const outLap = chance(0.15);
  const currentSector = Math.floor(within(1, 4));
  const sector = () => (chance(0.1) ? 0 : around(5000, 60000));
  const [s0, s1, s2] = [sector(), sector(), sector()];
  const near = (s: number) => (chance(0.15) ? null : chance(0.1) ? s : chance(0.3) ? s + within(-2, 2) : around(5000, 60000));
  const [b0, b1, b2] = [near(s0), near(s1), near(s2)];
  const best = lapMs();
  const race = chance(0.5);
  const others = chance(0.2) ? null : best !== null && chance(0.4) ? best + within(-2, 2) : around(60000, 200000);
  const running = chance(0.8);
  const laps = chance(0.2) ? null : Math.floor(within(1, 30));
  const lap = Math.floor(within(1, (laps ?? 10) + 1));
  const progress = within(0, 1);
  const tc = chance(0.3) ? 0 : Math.floor(within(1, 13));
  const abs = chance(0.3) ? 0 : Math.floor(within(1, 13));
  const bias = around(40, 70);
  const engineMap = Math.floor(within(1, 13));
  const tcCuts = chance(0.3);
  const absCuts = chance(0.3);
  // The damage lists its corners FR, FL, RR, RL
  const damage = damaged ? { punctured: [flats[1], flats[0], flats[3], flats[2]] } : undefined;
  const t = {
    ...BASE,
    tireTempsC: [t0, t1, t2, t3], tireWearPct: [w0, w1, w2, w3], tireOptimalTempC: [lo, hi],
    practiceDamage: race ? undefined : damage,
    fuelKg: fuel, currentLapTimeMs: now, outLap, currentSector, sectorTimesMs: [s0, s1, s2], bestSectorTimesMs: [b0, b1, b2], bestLapTimeMs: best,
    trackProgress: progress,
    liveTuner: { ...BASE.liveTuner, tcLevel: tc, absLevel: abs, brakeBiasPct: bias, engineMap, tcCutFraction: 0, absCutPerWheel: [0, 0, 0, 0] },
    f12026: { ...BASE.f12026, tcActive: tcCuts, absActive: absCuts },
    race: race
      ? { phase: running ? "racing" : "finished", totalLaps: laps, lap, damage, position: 1, totalCars: 2,
          standings: [{ isPlayer: true, position: 1, driverCode: "YOU", teamColorHex: "#ffffff", bestLapMs: best, lap, gapToLeaderS: 0, trackS: progress * MAP.lengthM, raceDistM: progress * MAP.lengthM }, { isPlayer: false, position: 2, driverCode: "AAA", teamColorHex: "#ff0000", bestLapMs: others, lap, gapToLeaderS: 1, trackS: 10, raceDistM: 10 }] }
      : undefined,
  } as unknown as CarTelemetry;
  const props = { t, deltaS: null, map: MAP, revRange: [4000, 6000], lapInvalid: false, compound };
  const Run = capturedContext("fuelPerLapKg");
  const run = { laps: [], fuelPerLapKg: perLap, startFuelKg: 0, sessionS: 0, lapBase: 0 };
  const html = renderToStaticMarkup(
    React.createElement(I18nProvider, null, React.createElement(Run.Provider, { value: run }, React.createElement(BladeHud, props as never))),
  );
  const line = cellsLine(html);
  if (process.env.BLADE_LINES) console.error(`${i} ${line}`);
  return textOf(line);
}

/** A hybrid's energy cell: its name, charge, word and bar */
function energyCase(i: number): number[] {
  const t = {
    ...BASE,
    ersBatteryPercent: chance(0.1) ? [0, 9.99, 10, 19.99, 20, 100][Math.floor(within(0, 6))] : within(-3, 104),
    mgukPowerKw: chance(0.3) ? within(-8, 8) : within(-250, 250),
    throttle: chance(0.4) ? 1 : within(0, 1) * (chance(0.3) ? 0.15 : 1),
    brake: chance(0.5) ? 0 : within(0, 0.3),
    speedKmh: within(0, 300),
    f12026: { ...BASE.f12026, hasErs: true },
  } as CarTelemetry;
  const props = { t, deltaS: null, map: MAP, revRange: [4000, 6000], lapInvalid: false };
  const html = renderToStaticMarkup(React.createElement(I18nProvider, null, React.createElement(BladeHud, props as never))).replace(/<!-- -->/g, "");
  const cell = one(html, /text-lc-info">([^<]*)<\/span><div class="mt-\[7px\][^>]*><span class="[^"]*text-\[27px\]">([^<]*)<\/span><span class="[^"]*">%<\/span><span class="ml-auto[^>]*>(.*?)<\/span><\/div><div aria-hidden="true"[^>]*><i class="[^"]*" style="background-color:var\(--color-lc-(\w+)\);transform:scaleX\(([^)]*)\)/);
  const word = /<span class="([^"]*)">([^<]*)/.exec(cell[3]);
  const line = [cell[1], cell[2], word ? word[2] : "", word ? (word[1].includes("bg-lc-info") ? "info" : toneOf(word[1])) : "", cell[4], cell[5]].join("|");
  if (process.env.BLADE_LINES) console.error(`${i} ${line}`);
  return textOf(line);
}
/**
 * A single-seater's flaps, boost and overtake mode: how each is named, the notices, what its battery does, and the
 * energy cell's name and word with how it stands
 */
function boostCase(i: number): number[] {
  const of2026 = chance(0.6);
  const racing = chance(0.7);
  const lowGrip = chance(0.15);
  const earned = chance(0.6);
  const inUse = racing && earned && !lowGrip && chance(0.5);
  const t = {
    ...BASE,
    ersBatteryPercent: 50,
    mgukPowerKw: [-90, 0, 90][Math.floor(within(0, 3))],
    throttle: chance(0.5) ? 1 : 0.5,
    brake: 0,
    speedKmh: 200,
    overtakingRules: of2026 ? "straight-mode-2026" : "drs-rear",
    activeAeroMode: chance(0.3) ? "X_MODE" : "Z_MODE",
    manualOverrideActive: chance(0.4),
    ...(of2026 ? { ersBoostActive: chance(0.4), lowGrip, overtakeRace: racing, overtakeAvailable: earned, overtakeInUse: inUse, overtakeAuto: inUse && chance(0.5) } : {}),
    f12026: { ...BASE.f12026, hasErs: true, hasDrs: true, drsAvailable: chance(0.5), drsQueued: chance(0.3) },
    liveTuner: { ...BASE.liveTuner, hasErs: true, ersMode: ["CHR", "LIC", "BAL", "RAC", "PSH"][Math.floor(within(0, 5))] },
  } as unknown as CarTelemetry;
  const aero = aeroReadout(t);
  const b = ersButtons(t);
  const notices = ([{ kind: "detection", zone: "DRS 2", eligible: earned }, { kind: "straight" }, { kind: "overtake", earned }, { kind: "queued" }] as const)
    .map((e) => aeroNotice(t.overtakingRules, e))
    .map((n) => (n ? [n.badge, n.text, n.tone, n.variant, n.icon].join("/") : ""));
  const props = { t, deltaS: null, map: MAP, revRange: [4000, 6000], lapInvalid: false };
  const html = renderToStaticMarkup(React.createElement(I18nProvider, null, React.createElement(BladeHud, props as never))).replace(/<!-- -->/g, "");
  const cell = one(html, /text-lc-info">([^<]*)<\/span><div class="mt-\[7px\][^>]*><span class="[^"]*text-\[27px\]">([^<]*)<\/span><span class="[^"]*">%<\/span><span class="ml-auto[^>]*>(.*?)<\/span><\/div><div aria-hidden="true"/);
  const word = /<span class="([^"]*)"[^>]*>([^<]*)/.exec(cell[3]);
  const look = !word ? "" : word[1].includes("bg-lc-info") ? "plate" : word[1].includes("inset-ring") ? "frame" : word[1].includes("line-through") ? "crossed" : "text";
  const line = [aero.label, aero.open, aero.armed, aero.queued, aero.straightMode, b.boostOn, b.overtake ?? "", b.lowGrip, ersStateOf(t), ...notices, cell[1], word?.[2] ?? "", look].join("|");
  if (process.env.BLADE_LINES) console.error(`${i} ${line}`);
  return textOf(line);
}
/** The word is held for a moment */
function heldCase(): number[] {
  const live = new HudLiveDerived();
  const names = ["neutral", "deploy", "braking", "liftCoast", "superclip", "trickle", "clipped"];
  let now = within(0, 1000);
  let [mgukPowerKw, throttle, brake] = [0, 0, 0];
  return Array.from({ length: 60 }, () => {
    now += within(5, 120);
    if (chance(0.4)) [mgukPowerKw, throttle, brake] = [[-90, 0, 90][Math.floor(within(0, 3))], chance(0.5) ? 1 : 0.5 * Math.floor(within(0, 2)), chance(0.3) ? 0.5 : 0];
    live.update({ ...BASE, mgukPowerKw, throttle, brake, speedKmh: 200 }, now);
    return names.indexOf(live.ersState);
  });
}

printFingerprints("hud-reference.ts", COUNT, {
  text: (i) => textOf(String(inputAt(i))),
  textSpecial: () => {
    const pick = within(0, 1);
    const x = pick < 0.5 ? around(-1, 1) * 10 ** Math.floor(within(-10, 25)) : Math.round(around(-1e6, 1e6)) * 10 ** Math.floor(within(-3, 22));
    return textOf(String(x));
  },
  toFixed: (i) => toFixedCase(i),
  formatLapTime: () => textOf(formatLapTime(lapMs())),
  formatLapClock: () => {
    const ms = lapMs();
    return textOf(formatLapClock({ currentLapTimeMs: ms ?? 0, outLap: chance(0.2) }));
  },
  formatDelta: (i) => textOf(formatDelta(deltaS(i), Math.floor(within(0, 6)))),
  deltaDigits: (i) => deltaDigits(deltaS(i), Math.floor(within(1, 5))),
  formatDeltaFit: (i) => textOf(formatDeltaFit(deltaS(i), Math.floor(within(1, 5)))),
  formatSpeed: (i) => {
    const kmh = chance(0.2) ? inputAt(i) : chance(0.2) ? Math.round(within(-100, 400)) + 0.5 : around(-20, 400);
    return [...textOf(formatSpeed(kmh, KMH)), ...textOf(formatSpeed(kmh, MPH))];
  },
  gearLabel: (i) => textOf(gearLabel(chance(0.3) ? inputAt(i) : Math.floor(within(-2, 9)))),
  idealLapMs: () => {
    const sector = () => (chance(0.1) ? null : chance(0.1) ? around(-10, 10) : around(0, 60000));
    const ideal = idealLapMs({ bestSectorTimesMs: [sector(), sector(), sector()] });
    return ideal === null ? -1e300 : ideal;
  },
  predictedLapMs: (i) => {
    const best = chance(0.1) ? null : chance(0.05) ? 0 : chance(0.05) ? NaN : around(0, 200000);
    const d = chance(0.1) ? null : deltaS(i);
    const p = predictedLapMs(best, d);
    return p === null ? -1e300 : p;
  },
  revLeds: (i) => {
    const count = chance(0.2) ? Math.floor(within(1, 21)) : 8;
    const start = around(0, 15000);
    const full = chance(0.05) ? start : start + around(-500, 3000);
    const rpm = chance(0.1) ? inputAt(i) : around(0, 18000);
    const { lit, atShift } = revLeds(rpm, [start, full], count);
    const band = revLedBand(chance(0.1) ? inputAt(i) : Math.floor(within(-1, count + 1)), count);
    return [lit, atShift ? 1 : 0, ["green", "yellow", "red", "shift"].indexOf(band)];
  },
  // A drive is long: one on every 250th call
  lapDeltaTracker: (i) => (i % 250 === 0 ? trackerCase() : []),
  // Rendering takes a while: every 10th call
  blade: (i) => (i % 10 === 0 ? bladeCase(i) : []),
  bladeCells: (i) => (i % 10 === 0 ? cellsCase(i) : []),
  bladeEnergy: (i) => (i % 10 === 0 ? energyCase(i) : []),
  heldEnergy: (i) => (i % 10 === 0 ? heldCase() : []),
  bladeBoost: (i) => (i % 50 === 0 ? boostCase(i) : []),
});
