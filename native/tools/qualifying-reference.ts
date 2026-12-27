/**
 * The web's qualifying, for tests/qualifying_test.cpp: its clock (`QualifyingSession`) over made-up drives, the others'
 * laps and who starts where (`aiQualifyingMs`, `qualifyingOrder`), and the lap that those are taken from: a new car on
 * its autopilot, as `drive-session.ts` has it (`startQualifying`). And the texts of its pill and its grid on the HUD.
 *
 * In a checkout of upstream's main with this folder and `native/tests` copied into it, from the repository's root:
 *   npx tsx native/tools/qualifying-reference.ts > native/tests/qualifying_reference.json
 */
import "./css-stub";
import { readFileSync } from "node:fs";
import React from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { QualifyingClock, QualifyingGrid } from "../../src/components/hud/QualifyingHud";
import { I18nProvider } from "../../src/i18n/I18nProvider";
import { NISSAN_R32_SIM_PROFILE } from "../../src/lib/sim/classic/NissanR32Sim";
import { NISSAN_R33_SIM_PROFILE } from "../../src/lib/sim/classic/NissanR33Sim";
import { F12026CarSim } from "../../src/lib/sim/f12026-car/F12026CarSim";
import { VW_SCIROCCO_SIM_PROFILE } from "../../src/lib/sim/road/VwSciroccoSim";
import { seededRng } from "../../src/lib/sim/ai-tuning";
import { aiQualifyingMs, AUTOPILOT_REF_BASE, qualifyingOrder, QualifyingSession } from "../../src/lib/sim/qualifying";
import { getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";

const rnd = seededRng(817);
const within = (a: number, b: number) => a + rnd() * (b - a);
const STATES = ["running", "last_lap", "done"];

/** Laps of some 20 s, with deleted ones, the autopilot for a while, and new runs */
function drive() {
  const seconds = Math.round(within(30, 120));
  const session = new QualifyingSession(seconds);
  const frames: number[][] = [];
  let count = 0;
  let now = rnd() < 0.3 ? 0 : within(0, 3000);
  let last: number | null = null;
  let lastValid = true;
  let whole = within(15000, 25000);
  let deleted = false;
  let autopilot = 0;
  let out = now === 0;
  // Some never leave the line, or end it themselves
  const still = rnd() < 0.05;
  const ends = rnd() < 0.15 ? within(5, 60) : Infinity;
  for (let t = 0; t < 200; ) {
    const dt = rnd() < 0.02 ? 0 : within(0.05, 0.5);
    t += dt;
    if (t > ends) session.end();
    if (!still && !out) now += dt * 1000;
    if (out && !still && rnd() < 0.3) out = false;
    const what = rnd();
    if (now > whole) {
      count++;
      last = rnd() < 0.04 ? null : whole;
      lastValid = !deleted && rnd() > 0.05;
      now -= whole;
      whole = within(15000, 25000);
      deleted = false;
    } else if (what < 0.006) deleted = true;
    else if (what < 0.01) {
      now = rnd() < 0.3 ? Math.max(0, now - within(0, 100)) : 0;
      deleted = false;
      out = rnd() < 0.5;
    } else if (what < 0.013) autopilot = within(0.5, 4);
    autopilot -= dt;
    const state = session.update(dt, { lapCount: count, lastLapTimeMs: last, lastLapValid: lastValid, currentLapTimeMs: now, lapInvalid: deleted, autopilot: autopilot > 0 });
    frames.push([dt, count, last ?? -1, Number(lastValid), now, Number(deleted), Number(autopilot > 0), STATES.indexOf(state), session.remainingS, session.bestMs ?? -1, Number(session.lapCounts)]);
    if (state === "done" && rnd() < 0.4) break;
  }
  return { seconds, ends: Number.isFinite(ends) ? ends : -1, frames };
}

const TRACKS = { pad: "test-content/tracks/test_pad/track_data.json", hilly: "native/tests/hilly_track.json" };
const CARS = [VW_SCIROCCO_SIM_PROFILE, NISSAN_R33_SIM_PROFILE, NISSAN_R32_SIM_PROFILE];

function usualLap(where: keyof typeof TRACKS, profile: (typeof CARS)[number]) {
  setActiveTrack("test_pad", JSON.parse(readFileSync(TRACKS[where], "utf8")) as RawTrackJson);
  const car = new F12026CarSim(getActiveTrackData(), null, profile);
  car.resetToStartGrid(true, 0, undefined, false, true);
  car.aiAutopilot = true;
  car.aiPaceScale = 1;
  const first = car.telemetry.lapCount;
  let frames = 0;
  for (; frames < 600 * 120 && car.telemetry.lapCount <= first; frames++) car.step(1 / 120, {} as never);
  return { where, car: profile.id, frames, ms: car.telemetry.lastLapTimeMs ?? null };
}

(globalThis as Record<string, unknown>).window = { localStorage: { getItem: () => null, setItem: () => {} }, addEventListener: () => {}, removeEventListener: () => {}, matchMedia: () => ({ matches: false, addEventListener: () => {}, removeEventListener: () => {} }) };
const texts = (node: React.ReactNode) => [...renderToStaticMarkup(React.createElement(I18nProvider, null, node)).replace(/<!-- -->/g, "").matchAll(/>([^<>]+)</g)].map((m) => m[1]);
const pills = Array.from({ length: 40 }, (_, i) => {
  const q = { remainingS: i < 3 ? i * 0.4 : within(0, 900), lastLap: rnd() < 0.4, lapCounts: rnd() < 0.5, bestMs: rnd() < 0.3 ? null : within(20000, 700000) };
  return { ...q, texts: texts(React.createElement(QualifyingClock, { q })) };
});
const grids = Array.from({ length: 20 }, (_, i) => {
  const rows = Array.from({ length: 1 + (i % 6) }, (_, k) => ({ code: `C${k}`, isPlayer: k === 1, lapMs: k * 700 + within(60000, 60700) })) as { code: string; isPlayer: boolean; lapMs: number | null }[];
  if (i % 3 === 0) rows.at(-1)!.lapMs = null;
  return { laps: rows.map((r) => r.lapMs), texts: texts(React.createElement(QualifyingGrid, { rows })) };
});

const orders = Array.from({ length: 60 }, () => {
  const laps = Array.from({ length: Math.floor(within(0, 13)) }, (_, i) => ({ id: String(i), lapMs: rnd() < 0.2 ? null : 90000 + Math.floor(within(0, 8)) * 100 }));
  return { laps: laps.map((e) => e.lapMs), order: qualifyingOrder(laps).map((e) => Number(e.id)) };
});
const times = Array.from({ length: 100 }, () => {
  const [usual, pace] = [Math.round(within(20000, 500000)), within(0.8, 1.04)];
  return [usual, pace, aiQualifyingMs(usual, AUTOPILOT_REF_BASE, pace)];
});
const drives = Array.from({ length: 30 }, drive);
const laps = (["pad", "hilly"] as const).flatMap((where) => CARS.map((car) => usualLap(where, car)));
console.error(laps.map((l) => `${l.where} ${l.car}: ${l.ms} after ${l.frames}`).join("\n"));
process.stdout.write(JSON.stringify({ drives, orders, times, laps, pills, grids }));
