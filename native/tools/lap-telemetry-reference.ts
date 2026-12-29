/**
 * How the web version compares two laps (lap-analysis.ts) and what its telemetry page shows of them
 * (`LapTelemetryView.tsx`: words, lines, colours, with the pointer on the charts), as fingerprints for
 * `tests/lap_telemetry_test.cpp`. Which laps are picked and where the pointer is are states inside the page: a copy of
 * its file that asks here for both is written beside it, and removed. From the repository's root:
 *
 *   npx tsx native/tools/lap-telemetry-reference.ts > native/tests/lap_telemetry_reference.inc
 */
import "./css-stub";
import { readFileSync, rmSync, writeFileSync } from "node:fs";
import React from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { I18nProvider } from "../../src/i18n/I18nProvider";
import { DEFAULT_INTERFACE_SETTINGS } from "../../src/lib/settings/player-settings";
import { analyzeLaps, buildLapChoices, resolveSectorSplits, sectorSplitsFromSamples, type SessionLapEntry } from "../../src/lib/sim/lap-analysis";
import type { LapRecording } from "../../src/lib/sim/lap-types";
import type { TurnMetadata } from "../../src/types/f1";
import { printFingerprints, within } from "./fingerprint";

const HUD = new URL("../../src/components/hud/", import.meta.url).pathname;
const COPY = `${HUD}LapTelemetryView.reference.tsx`;
const asked = globalThis as unknown as { __hover: number | null; __ref: string | null; __cmp: string | null };
let View: React.FC<Record<string, unknown>>;

const chance = (share: number) => within(0, 1) < share;
const pick = (n: number) => Math.floor(within(0, n));
const textOf = (s: string): number[] => {
  const bytes = Buffer.from(s, "utf8");
  return [bytes.length, ...bytes];
};

/** A lap of a circuit so long (m); its place at the line now and then on the line's other side */
function madeLap(length: number): LapRecording {
  const n = chance(0.05) ? pick(3) : 40 + pick(400);
  const time = within(20000, 90000);
  const data: number[] = [];
  let speed = within(60, 250);
  let brake = 0;
  for (let k = 0; k < n; k++) {
    const share = n > 1 ? k / (n - 1) : 0;
    let s = share * length + within(-3, 3);
    if (s < 0) s += length;
    if (s >= length) s -= length;
    speed = Math.max(30, Math.min(320, speed + within(-14, 14)));
    if (chance(0.15)) brake = chance(0.5) ? 0 : within(0, 1);
    data.push((share * time) / 1000, s, within(-400, 400), 0, within(-900, 900), 0, 0, 0, 1, speed, within(0, 1), brake, within(-1, 1), pick(9));
  }
  const lap: LapRecording = {
    version: 1, trackId: "made_up", vehicle: "lc26", driverName: "Driver", driverCode: "DRV", lapTimeMs: time,
    sectorTimesMs: [chance(0.1) ? 0 : time * 0.3, time * 0.3, chance(0.1) ? 0 : time * 0.4], recordedAt: 1000 + pick(3), sampleHz: 20, data,
  };
  if (chance(0.8)) lap.trackLengthM = chance(0.1) ? 5 : length;
  return lap;
}
/** Nearly the same lap again */
function nearly(lap: LapRecording): LapRecording {
  const data = [...lap.data];
  const by = within(-9, 9);
  for (let i = 0; i + 14 <= data.length; i += 14) {
    data[i] *= 1 + within(-0.0005, 0.0005);
    data[i + 9] += by;
  }
  const sectors = lap.sectorTimesMs.map((t) => (t > 0 ? t + within(-80, 80) : t)) as [number, number, number];
  return { ...lap, data, sectorTimesMs: sectors, lapTimeMs: lap.lapTimeMs + within(-200, 200), recordedAt: lap.recordedAt + 10 };
}
const madeTurns = (length: number): TurnMetadata[] =>
  Array.from({ length: pick(9) }, (_, n) => ({ number: n + 1, name: chance(0.5) ? "La Source" : "", sApprox: within(-50, length + 50) })) as unknown as TurnMetadata[];
const madeSplits = (length: number): [number, number] | null => (chance(0.7) ? [within(-0.1, 0.6) * length, within(0.3, 1.1) * length] : null);

function analysis(): number[] {
  const length = within(500, 7000);
  const ref = madeLap(length);
  const cmp = chance(0.5) ? nearly(ref) : madeLap(length);
  const turns = madeTurns(length);
  const r = analyzeLaps(ref, cmp, turns, { sectorSplitsM: madeSplits(length) });
  return [
    r.refLapMs, r.cmpLapMs, r.totalDeltaMs, r.trackLengthM, ...r.sectorSplitsM, ...r.sectorFractions, r.points.length,
    ...r.points.flatMap((p) => [p.s, p.progress, p.deltaS, p.refTimeS, p.cmpTimeS, p.refSpeedKmh, p.cmpSpeedKmh, p.refThrottle, p.cmpThrottle, p.refBrake, p.cmpBrake, p.refSteer, p.cmpSteer, p.refGear, p.cmpGear, p.refLongG, p.cmpLongG, p.refX, p.refZ, p.cmpX, p.cmpZ]),
    ...r.sectors.flatMap((s) => [s.sector, s.refMs, s.cmpMs, s.deltaMs]),
    r.insights.length,
    ...r.insights.flatMap((i) => [
      ...textOf(i.kind), ["gain", "loss", "info"].indexOf(i.tone),
      ...(i.kind === "sector" ? [i.sector, i.deltaS] : [i.turnNumber, ...textOf(i.turnName ?? ""), i.kind === "apex" ? i.speedDiffKmh : i.diffM, i.s]),
    ]),
  ];
}

function splits(): number[] {
  const length = within(500, 7000);
  const n = pick(60);
  const at = [within(0, 0.6), within(0.3, 1.1)];
  const samples = Array.from({ length: n }, (_, k) => {
    const s = (k / Math.max(1, n - 1)) * length;
    return { s, sector: (s > at[1] * length ? 3 : s > at[0] * length ? 2 : 1) as 1 | 2 | 3 };
  });
  const found = sectorSplitsFromSamples(samples, chance(0.8) ? length : within(-10, length));
  const resolved = resolveSectorSplits(chance(0.05) ? 0 : length, found);
  return [...(found ?? [-1]), ...resolved.splitsM, ...resolved.fractions];
}

/** Laps of a session, a best and a latest one, now and then the same */
function madeChoices(length: number) {
  const sessionLaps: SessionLapEntry[] = Array.from({ length: pick(5) }, () => ({ recording: madeLap(length), valid: chance(0.6), lapNumber: chance(0.8) ? 1 + pick(9) : undefined }));
  const old = (): LapRecording | null => (chance(0.3) ? null : sessionLaps.length > 0 && chance(0.4) ? sessionLaps[pick(sessionLaps.length)].recording : madeLap(length));
  return { sessionLaps, allTimeBest: old(), latestLap: old() };
}
function choices(): number[] {
  const made = madeChoices(1000);
  const { choices: all, defaultRefId, defaultCmpId } = buildLapChoices(made);
  return [
    all.length, ...textOf(defaultRefId ?? ""), ...textOf(defaultCmpId ?? ""),
    ...all.flatMap((c) => [...textOf(c.id), ...textOf(c.kind), c.recording.lapTimeMs, c.valid ? 1 : 0, c.lapNumber ?? -1]),
  ];
}

const attr = (tag: string, name: string) => new RegExp(` ${name}="([^"]*)"`).exec(tag)?.[1] ?? "";
export function pageOf(i: number): string[] {
  const length = within(500, 7000);
  const made = madeChoices(length);
  const turns = madeTurns(length);
  const sectorSplitsM = madeSplits(length);
  const { choices: all } = buildLapChoices(made);
  asked.__ref = all.length > 0 && chance(0.7) ? all[pick(all.length)].id : null;
  asked.__cmp = all.length > 0 && chance(0.7) ? all[pick(all.length)].id : null;
  asked.__hover = chance(0.7) ? pick(220) : null;
  (DEFAULT_INTERFACE_SETTINGS.units as { speed: string }).speed = i % 3 === 0 ? "mph" : "kmh";
  const html = renderToStaticMarkup(
    React.createElement(I18nProvider, null, React.createElement(View, { sessionLaps: made.sessionLaps, bestLap: made.allTimeBest, latestLap: made.latestLap, turns, sectorSplitsM, embedded: false })),
  );
  const out: string[] = [];
  for (const m of html.matchAll(/<(path|line|rect|circle)( [^>]*)>|>([^<>]+)</g)) {
    if (m[3] !== undefined) {
      // React writes "&amp;" and the like
      const words = m[3].replace(/&amp;/g, "&").replace(/&#x27;/g, "'").trim();
      if (words !== "") out.push(words);
      continue;
    }
    const tag = m[2];
    const of = (...names: string[]) => names.map((name) => attr(tag, name)).join(" ");
    // The icons of buttons and lists are paths without a line of their own colour
    if (m[1] === "path" && attr(tag, "stroke-dasharray") + attr(tag, "stroke-width") !== "" && attr(tag, "d").startsWith("M") && attr(tag, "stroke").startsWith("var(--")) out.push(`path ${of("stroke", "d")}`);
    else if (m[1] === "line") out.push(`line ${of("stroke", "x1", "y1", "x2", "y2")}`);
    else if (m[1] === "rect") out.push(`rect ${of("x", "y")}`);
    else if (m[1] === "circle") out.push(`circle ${of("cx", "cy")}`);
  }
  return out;
}
const page = (i: number): number[] => pageOf(i).flatMap(textOf);

async function main() {
  const source = readFileSync(`${HUD}LapTelemetryView.tsx`, "utf8")
    .replace("useState<number | null>(null)", "useState<number | null>((globalThis as any).__hover)")
    .replace("useState<string | null>(defaultRefId)", "useState<string | null>((globalThis as any).__ref ?? defaultRefId)")
    .replace("useState<string | null>(defaultCmpId)", "useState<string | null>((globalThis as any).__cmp ?? defaultCmpId)");
  if (source.split("globalThis").length !== 4) throw new Error("the page's states aren't where they were");
  writeFileSync(COPY, source);
  try {
    View = ((await import(COPY)) as { LapTelemetryView: typeof View }).LapTelemetryView;
  } finally {
    rmSync(COPY);
  }
  if (process.env.SHOW) {
    printFingerprints("", Number(process.env.SHOW), { page: (i) => (console.log(JSON.stringify(pageOf(i), null, 1)), 0) });
    return;
  }
  printFingerprints("lap-telemetry-reference.ts", 400, { analysis: () => analysis(), splits: () => splits(), choices: () => choices(), page });
}
void main();
