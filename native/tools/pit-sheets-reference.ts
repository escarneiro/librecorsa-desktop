/**
 * The web's words of a pit stop, for tests/pit_sheets_test.cpp (hud/pit_sheets): the in-car menu's Pit tab, its closed
 * line, the pill at the HUD's top centre and the prompt of a car that can't go on, rendered to HTML as in the browser
 * with their texts read back out. Without what only a race has: required stops, retiring. From the repository's root:
 *
 *   npx tsx native/tools/pit-sheets-reference.ts > native/tests/pit_sheets_reference.json
 */
import "./css-stub";
import React from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { mfdLook } from "../../src/components/hud/mfd/look";
import { PitTab } from "../../src/components/hud/mfd/PitTab";
import { useMfdText } from "../../src/components/hud/mfd/text";
import { MultiPageMfd } from "../../src/components/hud/MultiPageMfd";
import { PitStopOverlay } from "../../src/components/hud/PitStopOverlay";
import { RecoveryPrompt } from "../../src/components/hud/RecoveryPrompt";
import { I18nProvider } from "../../src/i18n/I18nProvider";
import { PIT_COMPOUNDS } from "../../src/lib/input/mfd-input";
import type { PitPlan } from "../../src/lib/input/mfd-tabs";
import { repairS } from "../../src/lib/sim/pit/pit-stop";
import type { CarTelemetry, PitPhase, PitTelemetry } from "../../src/types/f1";

// mulberry32
let seed = 20261226;
const random = () => {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const chance = (p: number) => random() < p;
const within = (lo: number, hi: number) => lo + (hi - lo) * random();
const pick = <T,>(list: readonly T[]) => list[Math.floor(random() * list.length)];

const store: Record<string, string | null> = {};
(globalThis as Record<string, unknown>).window = { localStorage: { getItem: (k: string) => store[k] ?? null, setItem: () => {} }, addEventListener: () => {}, removeEventListener: () => {}, matchMedia: () => ({ matches: false, addEventListener: () => {}, removeEventListener: () => {} }) };
const texts = (html: string) => [...html.replace(/<!-- -->/g, "").matchAll(/>([^<>]+)</g)].map((m) => m[1].replace(/&amp;/g, "&"));
const html = (node: React.ReactNode) => renderToStaticMarkup(React.createElement(I18nProvider, null, node));
const Words: React.FC<{ show: (text: ReturnType<typeof useMfdText>) => React.ReactNode }> = ({ show }) => show(useMfdText());

function pit(phase: PitPhase): PitTelemetry {
  const damage = pick([0, 0, 0.029, 0.03, 0.2, within(0, 1)]);
  const repairDamage = chance(0.7);
  const total = pick([0, 2.2, 2.6, 7.4, 20]);
  const near = phase === "approach" && chance(0.9);
  return {
    phase,
    limiterOn: phase === "track" ? chance(0.5) : chance(0.7),
    limiterAuto: false,
    limitKmh: pick([60, 80, 50]),
    overLimit: chance(0.3),
    speedingCount: 0,
    toBoxM: chance(0.2) ? null : pick([120.4, 35.5, 0.4, 0, -3.2]),
    entryM: near ? pick([0, 4, 5, 87, 312]) : null,
    entrySide: near ? pick(["left", "right"] as const) : null,
    boxSideM: null,
    boxIndex: pick([0, 7, 19]),
    serviceLeftS: pick([0, 1.3, 2, total]),
    serviceTotalS: total,
    tyreS: 0,
    repairS: repairDamage ? repairS(damage, 0) : 0,
    damage,
    strategy: { nextCompound: pick(PIT_COMPOUNDS), repairDamage, boxRequested: chance(0.5) },
    compounds: PIT_COMPOUNDS,
    stopsMade: pick([0, 1, 2]),
    stopsRequired: pick([0, 0, 1, 2]),
    twoDryCompoundsRequired: chance(0.3),
    twoDryCompoundsSatisfied: chance(0.5),
  };
}

const look = mfdLook(false);
const sheets = Array.from({ length: 120 }, () => {
  const p = pit("track");
  const own = (): PitPlan => ({ compound: pick(PIT_COMPOUNDS), repair: chance(0.7) });
  const plans = [chance(0.4) ? { compound: p.strategy.nextCompound, repair: p.strategy.repairDamage } : own(), own(), own()];
  const page = html(React.createElement(Words, { show: (text) => React.createElement(PitTab, { pit: p, plans, row: 0, live: true, look, text, onRow: () => {}, onStep: () => {} }) }));
  store["lc.mfd"] = JSON.stringify({ tab: "pit", sheet: "rel" });
  const tuner = { tcLevel: 1, tc2Level: 1, tcSlipAngleLevel: 0, absAllowed: true, absLevel: 1, brakeBiasPct: 55, engineMap: 2, ersMode: "RAC", hasErs: false, motorDeployKw: null, regenKw: null };
  const t = { fuelKg: 40, trackProgress: 0, ersBatteryPercent: 0, runId: 0, lapCount: 1, currentLapTimeMs: 0, lastLapTimeMs: null, sectorTimesMs: [0, 0, 0], tireTempsC: [80, 80, 80, 80], tireWearPct: [0, 0, 0, 0], liveTuner: tuner, pit: p } as never;
  const closed = html(React.createElement(MultiPageMfd, { telemetry: t, tracker: null, trackLengthM: 5000, compound: "soft", defaultFolded: true }));
  return { pit: p, plans, page: texts(page), foot: texts(page.slice(page.lastIndexOf("mt-auto"))).join(""), closed: texts(closed) };
});

const TONES = { loss: "bad", gain: "good", info: "info", caution: "warn", fog: "neutral" } as Record<string, string>;
const pills = Array.from({ length: 300 }, (_, i) => {
  const p = pit((["track", "approach", "lane", "box", "servicing", "released"] as PitPhase[])[i % 6]);
  const kmh = pick([0, 59.6, 81.2, -4.4]);
  const limiterKey = chance(0.5) ? "\\" : undefined;
  const race = pick([null, { totalLaps: 5, lap: 3 }, { totalLaps: 5, lap: 4 }, { totalLaps: 5, lap: 5 }, { lap: 2 }]);
  const page = html(React.createElement(PitStopOverlay, { telemetry: { pit: p, speedKmh: kmh, race: race ?? undefined } as CarTelemetry, limiterKey }));
  const work = /scaleX\(([^)]*)\)/.exec(page);
  return { pit: p, race, kmh, limiterKey: limiterKey ?? "", texts: texts(page), ring: TONES[/inset-ring-lc-([a-z]+)\/\d/.exec(page)?.[1] ?? ""] ?? (page.includes("inset-ring-white/10") ? "neutral" : ""), alert: page.includes('role="alert"'), work: work ? Number(work[1]) : null };
});

const recoveries = Array.from({ length: 80 }, () => {
  const cause = pick(["stalled", "stuck", "off_road", "fuel"] as const);
  const towing = chance(0.3) ? { leftS: within(0, 20), totalS: 20, pit: chance(0.5) } : undefined;
  const tow = !towing && chance(0.6) ? { hold: within(0, 1), timeS: within(19, 34) } : undefined;
  const page = html(React.createElement(RecoveryPrompt, { t: { recovery: { cause, towing, tow } } as unknown as CarTelemetry, active: true }));
  return { cause, towing: towing ?? null, tow: tow ?? null, texts: texts(page), alarm: page.includes("inset-ring-lc-loss/70") };
});

process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/pit-sheets-reference.ts", sheets, pills, recoveries })}\n`);
