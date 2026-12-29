/**
 * What the web version tells of a lap and of the car's suspension, for `tests/lap_card_test.cpp`: fingerprints of the
 * summaries that `LapRecorder` makes of made-up laps with the words of the toast and the card that show them
 * (`LapSummary.tsx`), of the `F12026ChannelsPanel`, and of when the call for other tyres shows (`stepTyreCall`). The toast
 * and the card aren't exported: a copy of their file that does so is written beside it, and removed. From the
 * repository's root:
 *
 *   npx tsx native/tools/lap-card-reference.ts > native/tests/lap_card_reference.inc
 */
import "./css-stub";
import { readFileSync, rmSync, writeFileSync } from "node:fs";
import React from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { F12026ChannelsPanel } from "../../src/components/hud/F12026ChannelsPanel";
import { I18nProvider } from "../../src/i18n/I18nProvider";
import { DEFAULT_INTERFACE_SETTINGS } from "../../src/lib/settings/player-settings";
import { LapRecorder } from "../../src/lib/sim/lap-recorder";
import type { LapSummaryData } from "../../src/lib/sim/lap-types";
import { NO_TYRE_CALL, stepTyreCall } from "../../src/lib/sim/player-tyre-call";
import { printFingerprints, within } from "./fingerprint";

const HUD = new URL("../../src/components/hud/", import.meta.url).pathname;
const COPY = `${HUD}LapSummary.reference.tsx`;
type Shown = Record<"LapToast" | "LapCard", React.FC<Record<string, unknown>>>;

const chance = (share: number) => within(0, 1) < share;
const pick = (n: number) => Math.floor(within(0, n));
const textOf = (s: string): number[] => {
  const bytes = Buffer.from(s, "utf8");
  return [bytes.length, ...bytes];
};
const markup = (element: React.ReactElement) => renderToStaticMarkup(React.createElement(I18nProvider, null, element)).replace(/<svg.*?<\/svg>/g, "");
const wordsIn = (html: string) => (html.match(/>[^<>]+</g) ?? []).map((m) => m.slice(1, -1).trim()).filter((m) => m !== "");
/** The colours and the bars' sizes, by the palette's names */
const looksIn = (html: string) =>
  (html.match(/style="[^"]*"/g) ?? [])
    .map((m) => m.slice(7, -1).replace(/var\(--color-lc-([a-z]+)\)/g, "$1"))
    .filter((m) => !m.startsWith("grid"));

let recorder: LapRecorder;
let clock = 0;
let lapCount = 1;
let runId = 0;
let length = 0;
let last: number | null = null;
let deleted = new Set<number>();
let shown: Shown;

function laps(i: number): number[] {
  if (i % 25 === 0) {
    length = within(1500, 7000);
    recorder = new LapRecorder({
      trackLengthM: length,
      turns: Array.from({ length: pick(9) }, (_, n) => {
        const kind = pick(3);
        return { number: n + 1, name: kind === 0 ? `Turn ${n + 1} - La Source` : kind === 1 ? `Turn ${n + 1} \u2014 Les Combes` : "Pouhon", sApprox: within(0, length) };
      }),
      trackId: "made_up",
      vehicle: "f12026-car",
      driverName: "",
      driverCode: "",
    });
    lapCount = 1 + pick(3);
    clock = chance(0.5) ? 0 : within(0, 500);
    last = null;
    deleted = new Set();
  }
  const time = chance(0.05) ? within(5000, 25000) : within(24000, 60000);
  const same = last !== null && chance(0.03);
  const lapTime = same ? last! : chance(0.2) ? Math.floor(time) : time;
  const pace = within(80, 300);
  const autopilot = chance(0.08);
  const cut = chance(0.12);
  const out: number[] = [];
  const step = (over: Partial<Parameters<LapRecorder["update"]>[0]["telemetry"]>, invalid: boolean, sectors: [number, number, number]) => {
    const done = recorder.update({
      telemetry: {
        lapCount,
        currentLapTimeMs: clock,
        lastLapTimeMs: last,
        trackDistanceM: (clock / lapTime) * length,
        speedKmh: pace * within(0.3, 1),
        throttle: chance(0.4) ? 1 : within(0, 1),
        brake: chance(0.7) ? 0 : within(0, 1),
        steering: 0,
        gear: 1,
        offTrack: false,
        sectorTimesMs: sectors,
        lapInvalid: invalid,
        lastLapValid: true,
        runId,
        ...over,
      },
      position: { x: 0, y: 0, z: 0 },
      quaternion: { x: 0, y: 0, z: 0, w: 1 },
      conditions: { autopilot, assists: "pro", compound: "soft", surface: "dry", realism: "simulation", physicsVersion: 1 } as never,
    });
    if (done) {
      const lap = done.summary.lapNumber;
      if (!done.summary.valid && deleted.has(lap)) done.summary.wallContact = true;
      for (const l of deleted) if (l <= lap) deleted.delete(l);
      out.push(...numbersOf(done.summary), ...cardOf(done.summary));
    }
  };
  if (cut && chance(0.5)) deleted.add(lapCount);
  while (clock < lapTime) {
    step({}, cut && clock > lapTime / 2, [0, 0, 0]);
    clock += within(20, 600);
  }
  // Over the line; now and then something else
  const odd = chance(0.12) ? 1 + pick(5) : 0;
  const share = [within(0.2, 0.4), within(0.2, 0.4)];
  const sectors: [number, number, number] = [lapTime * share[0], lapTime * share[1], lapTime * (1 - share[0] - share[1])];
  if (odd === 5) sectors[pick(3)] = 0;
  clock = odd === 1 ? within(0, 400) : clock - lapTime;
  if (odd === 2) runId++;
  if (odd !== 1) lapCount += odd === 3 ? 2 : 1;
  if (odd !== 4) last = lapTime;
  step({ lastLapValid: !chance(0.05) }, false, sectors);
  clock += within(20, 80);
  return out;
}

const numbersOf = (s: LapSummaryData): number[] => [
  s.lapNumber,
  s.lapTimeMs,
  s.deltaToBestMs ?? -1e9,
  ...s.sectorTimesMs,
  ...s.bestSectorTimesMs.map((b) => b ?? -1),
  s.theoreticalBestMs ?? -1,
  s.topSpeedKmh,
  s.avgSpeedKmh,
  s.fullThrottlePct,
  s.brakingPct,
  s.corners.length,
  ...s.corners.flatMap((c) => [c.turnNumber, c.minSpeedKmh, c.bestMinSpeedKmh ?? -1]),
];

/** The words in their order, the first badge's colour, and the colours and sizes of what has its own */
function cardOf(summary: LapSummaryData): number[] {
  (DEFAULT_INTERFACE_SETTINGS.units as { speed: string }).speed = summary.lapNumber % 3 === 0 ? "mph" : "kmh";
  return (["LapToast", "LapCard"] as const).flatMap((name) => {
    const html = markup(React.createElement(shown[name], { summary }));
    const badge = html.match(/bg-lc-([a-z]+)\/12/)?.[1] ?? "none";
    return textOf([badge, ...wordsIn(html), ...looksIn(html)].join("|"));
  });
}

function suspension(i: number): number[] {
  if (i % 4 !== 0) return [];
  const four = (low: number, high: number) => [0, 1, 2, 3].map(() => within(low, high));
  const slip = four(-0.3, 0.3);
  const gap = four(-0.004, 0.02);
  const used = four(0, 1.2);
  if (chance(0.1)) used[pick(4)] = within(1.4, 1.7);
  const html = markup(
    React.createElement(F12026ChannelsPanel, {
      channels: {
        WHEEL_SR_LF: slip[0], WHEEL_SR_RF: slip[1], WHEEL_SR_LR: slip[2], WHEEL_SR_RR: slip[3],
        BUMPSTOPUP_TRAVEL_LF: gap[0], BUMPSTOPUP_TRAVEL_RF: gap[1], BUMPSTOPUP_TRAVEL_LR: gap[2], BUMPSTOPUP_TRAVEL_RR: gap[3],
        circleFraction: used,
        AERO_HEIGHT: within(0.01, 0.2),
        AERO_BALANCE: within(0, 100),
        LSD_LOCKING_TORQUE: within(0, 900),
        performanceMode: "RAC",
        carId: "gt3",
        hasDrs: false,
        wallContact: chance(0.3),
      } as never,
      aero: { open: false, armed: false } as never,
      aids: { tc: chance(0.5), abs: chance(0.5) },
    }),
  );
  // What works is lit: the lamps by their spoken names
  const lit = (html.match(/aria-label="(TC|ABS)[^"]*"/g) ?? []).map((m) => m.slice(12, -1));
  return textOf([...wordsIn(html), ...looksIn(html), ...lit].join("|"));
}

let call = NO_TYRE_CALL;
let water = 0;
let now = 0;
let on: "soft" | "hard" | "intermediate" | "wet" = "soft";
function tyreCall(i: number): number {
  if (i % 500 === 0) call = NO_TYRE_CALL;
  if (chance(0.02)) water = chance(0.1) ? 0.2 : chance(0.1) ? 1.15 : within(0, 1.6);
  if (chance(0.01)) on = (["soft", "hard", "intermediate", "wet"] as const)[pick(4)];
  now += within(0, 400);
  call = stepTyreCall(call, water, on, null, now);
  return call.shown === null ? -1 : ["slick", "intermediate", "wet"].indexOf(call.shown);
}

async function main() {
  writeFileSync(COPY, `${readFileSync(`${HUD}LapSummary.tsx`, "utf8")}\nexport { LapToast, LapCard };\n`);
  try {
    shown = (await import(COPY)) as Shown;
  } finally {
    rmSync(COPY);
  }
  printFingerprints("lap-card-reference.ts", 6000, { laps, suspension, tyreCall });
}
void main();
