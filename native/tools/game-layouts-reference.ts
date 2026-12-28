/**
 * What the web version's GT-Like, F1-Like and ACC-Like layouts work out for themselves, for
 * `tests/game_layouts_test.cpp`: fingerprints of their functions, hooks and the banner's words over made-up cars and
 * races. From the repository's root:
 *
 *   npx tsx native/tools/game-layouts-reference.ts > native/tests/game_layouts_reference.inc
 */
import "./css-stub";
import { readFileSync } from "node:fs";
import path from "node:path";
import React from "react";
import { renderToStaticMarkup } from "react-dom/server";

// A hook that runs by itself: its states and refs by their order, its effects at once. The banner's view is given
let cells: unknown[] | null = null;
let cell = 0;
let clock = 0;
let timer: { at: number; run: () => void } | null = null;
let view: unknown = null;
const real = { useState: React.useState, useRef: React.useRef, useEffect: React.useEffect };
const R = React as unknown as Record<string, unknown>;
R.useState = (start: unknown) => {
  if (!cells) return real.useState(start !== null && typeof start === "object" && "waiting" in start ? view : start);
  const mine = cells;
  const at = cell++;
  if (!(at in mine)) mine[at] = start;
  return [mine[at], (v: unknown) => (mine[at] = typeof v === "function" ? (v as (x: unknown) => unknown)(mine[at]) : v)];
};
R.useRef = (start: unknown) => {
  if (!cells) return real.useRef(start);
  const at = cell++;
  if (!(at in cells)) cells[at] = { current: start };
  return cells[at];
};
R.useEffect = (run: () => void, deps: unknown[]) => {
  if (!cells) return real.useEffect(run, deps);
  const mine = cells;
  const at = cell++;
  const before = mine[at] as unknown[] | undefined;
  if (before && deps.every((d, i) => Object.is(d, before[i]))) return;
  mine[at] = deps;
  run();
};
(globalThis as { window?: unknown }).window = {
  setTimeout: (run: () => void, ms: number) => ((timer = { at: clock + ms, run }), 1),
  clearTimeout: () => undefined,
  localStorage: { getItem: () => null },
  addEventListener: () => undefined,
  removeEventListener: () => undefined,
};

import { arcBand, blindSpotSteps } from "../../src/components/hud/gt-like/blind-spot";
import { countdownCue, countdownView, type CountdownInput, type CountdownView } from "../../src/components/hud/gt-like/countdown";
import { gapBarFraction, GapTrendTracker } from "../../src/components/hud/gt-like/gap-trend";
import { OvertakeDetector, OvertakeQueue } from "../../src/components/hud/gt-like/overtake";
import { limitBarFraction, pitPanelShown, stopEstimate } from "../../src/components/hud/gt-like/pit-panel";
import { analogMarkLabel, analogScale } from "../../src/components/hud/gt-like/rev-counter";
import * as acc from "../../src/components/hud/gt-sim-data";
import { RaceBanner } from "../../src/components/hud/styles/GtSimBanner";
import { brakeNow, useGearHint, useTimingEvent } from "../../src/components/hud/styles/game-style-parts";
import { I18nProvider } from "../../src/i18n/I18nProvider";
import { printFingerprints, within } from "./fingerprint";

const chance = (share: number) => within(0, 1) < share;
const pick = (n: number) => Math.floor(within(0, n));
const textOf = (s: string): number[] => {
  const bytes = Buffer.from(s, "utf8");
  if (process.env.LINES) console.error(s);
  return [bytes.length, ...bytes];
};
const LENGTH = 1000;
/** A function that its file keeps to itself */
const own = (file: string, name: string, until: string, names: Record<string, unknown> = {}): ((...args: unknown[]) => unknown) => {
  const all = readFileSync(path.join(__dirname, "../../src/components/hud", file), "utf8");
  const from = all.indexOf(`function ${name}`);
  const body = all.slice(from, all.indexOf(until, from)).replace(/: (number\[\]|number|boolean|string)(?=[,;)= ])/g, "").replace(/\): string \{|\)\ \{/, ") {");
  return new Function(...Object.keys(names), `${body}; return ${name};`)(...Object.values(names)) as (...args: unknown[]) => unknown;
};
const orderWindow = own("gt-like/GtOrder.tsx", "orderWindow", "\nexport", { ORDER_ROWS: 8, TOP: 3 });
const gapText = own("styles/GtSimRelative.tsx", "gapText", "\nconst TONE", { signedTexts: new Map(), plainTexts: new Map() });

/* eslint-disable @typescript-eslint/no-explicit-any */
const blind = () => {
  const cars = Array.from({ length: pick(5) }, () => ({ x: within(-6, 6), z: within(-7, 7), yaw: 0 }));
  const got = blindSpotSteps(cars as any);
  return [got.left, got.right];
};
const arcs = () => {
  const boxes = Array.from({ length: pick(6) }, () => {
    const left = within(0, 200);
    const top = within(-50, 900);
    return { left, right: left + within(0, 200), top, bottom: top + within(-20, 400) };
  });
  const got = arcBand(boxes, 60, 124, within(300, 1200), within(100, 400));
  return got ? [got.top, got.height] : [-1];
};
const scales = () => {
  const red = analogScale(chance(0.05) ? 0 : within(3000, 60000));
  const phases = ["track", "approach", "lane", "box", "servicing", "released"];
  const pit = {
    phase: phases[pick(6)],
    serviceTotalS: chance(0.2) ? 0 : within(0, 20),
    repairS: within(-1, 12),
    strategy: { repairDamage: chance(0.5) },
  } as any;
  const stop = stopEstimate(pit);
  const race = [undefined, { phase: "lights" }, { phase: "racing" }, { phase: "finished" }][pick(4)];
  return [
    gapBarFraction(within(-15, 15)),
    limitBarFraction(within(-150, 150), chance(0.1) ? 0 : within(40, 90)),
    red.top,
    red.step,
    ...textOf(analogMarkLabel(red.step * (1 + pick(5)))),
    stop.seconds,
    Number(stop.exact),
    Number(pitPanelShown({ pit: chance(0.1) ? undefined : pit, pitLane: chance(0.5), race } as any)),
    Number(brakeNow({ brakingUrgency: within(0.8, 1), aiAutopilot: chance(0.2), speedKmh: within(20, 100), brake: within(0, 1) } as any)),
  ];
};
const lapTrends = () => {
  const tracker = new GapTrendTracker();
  const out: number[] = [];
  let laps = within(0, 1);
  let run = 0;
  for (let k = 0; k < 60; k++) {
    if (chance(0.02)) run++;
    laps = chance(0.02) ? within(0, 2) : laps + within(0, 0.09);
    const codes = ["0", "1", "2"].filter(() => !chance(0.1));
    tracker.sample(run, laps, codes, codes.map(() => within(-3, 3)));
    for (const code of ["0", "1", "2"]) out.push([null, "closing", "opening", "steady"].indexOf(tracker.trend(code, within(-3, 3))));
  }
  return out;
};
const order = () => {
  const n = 1 + pick(24);
  return [...(orderWindow(n, pick(n), []) as number[]), -2];
};
/** Cars that swap places near each other */
const passes = () => {
  const detector = new OvertakeDetector();
  const queue = new OvertakeQueue();
  const cars = Array.from({ length: 6 }, (_, i) => ({ driverCode: String(i), isPlayer: i === 3, trackS: 500, gapToLeaderS: i, inPit: false, retired: false, finished: false, dq: false }));
  const out: number[] = [];
  let run = 0;
  let now = 0;
  for (let k = 0; k < 40; k++) {
    now += within(100, 3000);
    if (chance(0.03)) run++;
    const racing = !chance(0.05);
    const swaps = pick(4);
    for (let j = 0; j < swaps; j++) {
      const a = pick(5);
      [cars[a], cars[a + 1]] = [cars[a + 1], cars[a]];
    }
    for (const car of cars) {
      car.trackS = within(0, 260) + (chance(0.5) ? 740 : 0);
      car.inPit = chance(0.05);
      car.retired = chance(0.03);
      car.finished = chance(0.03);
      car.dq = chance(0.03);
    }
    queue.push(detector.update({ run, racing, standings: cars as any, lapLengthM: LENGTH }), now);
    const card = queue.current(now);
    out.push(card ? card.id : 0, card ? Number(card.code) : -1, queue.waiting);
  }
  return out;
};
const start = () => {
  const one = (): CountdownView | null => {
    const stages = [null, "rolling", "ready", "countdown"] as const;
    const stage = stages[pick(4)];
    const input = {
      phase: (["lights", "racing", "racing", "finished"] as const)[pick(4)],
      lightsOn: Math.max(0, pick(12) - 6),
      toLightsS: chance(0.1) ? null : within(-1, 12),
      rollingStage: stage,
      rollingCountdown: stage === "countdown" ? ((1 + pick(3)) as 1 | 2 | 3) : null,
      sinceGoMs: chance(0.2) ? null : within(-100, 1500),
    };
    return countdownView(input as CountdownInput);
  };
  const a = one();
  const b = one();
  const told = (v: CountdownView | null) => (v ? [["wait", "lights", "rolling", "go"].indexOf(v.kind), v.ticks, v.full, v.number ?? -1] : [-1]);
  return [...told(a), ...told(b), [null, "pip", "go"].indexOf(countdownCue(a, b)), [null, "pip", "go"].indexOf(countdownCue(null, b))];
};
const timings = () => {
  const mine: unknown[] = [];
  const out: number[] = [];
  timer = null;
  clock = 0;
  const some = () => (chance(0.3) ? null : Math.floor(within(20000, 20004)));
  let sector = 1;
  let lap = 1;
  let run = 0;
  let race = chance(0.5);
  for (let k = 0; k < 40; k++) {
    clock += within(100, 2500);
    if (chance(0.5)) {
      sector++;
      if (sector > 3) {
        sector = 1;
        lap++;
      }
    }
    if (chance(0.04)) run++;
    if (chance(0.04)) race = !race;
    const field = race ? { standings: [{ bestLapMs: some() }, { bestLapMs: null }] } : undefined;
    const t = {
      runId: run,
      currentSector: sector,
      lapCount: lap,
      outLap: chance(0.1),
      bestSectorTimesMs: [some(), some(), some()],
      sectorTimesMs: [some() ?? 0, some() ?? 0, some() ?? 0],
      bestLapTimeMs: some(),
      lastLapTimeMs: some(),
      race: field,
    };
    if (timer && clock >= (timer as { at: number }).at) {
      const due = timer as { run: () => void };
      timer = null;
      due.run();
    }
    cells = mine;
    // Drawn again after what its effects changed, as React does
    for (let again = 0; again < 2; again++) {
      cell = 0;
      useTimingEvent(t as any);
    }
    const event = mine[0] as ReturnType<typeof useTimingEvent>;
    cells = null;
    out.push(...(event ? [event.id, event.sector, event.ms, event.gapMs ?? 0.5, ["best", "pb", "slower"].indexOf(event.mark)] : [-1]));
  }
  return out;
};
const gears = () => {
  const mine: unknown[] = [];
  const out: number[] = [];
  const full = within(5000, 9000);
  let gear = 1;
  for (let k = 0; k < 80; k++) {
    if (chance(0.4)) gear = Math.max(-1, Math.min(7, gear + (chance(0.55) ? 1 : -1)));
    const speedKmh = within(10, 280);
    const t = {
      gear,
      speedKmh,
      rpm: chance(0.05) ? 0 : (speedKmh * 160) / Math.max(1, gear) + within(-50, 50),
      clutch: chance(0.1) ? within(0, 1) : 1,
      tireSlipRatio: [within(0, 0.33), 0, 0, 0],
      targetCornerSpeedKmh: chance(0.1) ? 0 : within(40, 260),
      brakingUrgency: within(0, 0.7),
      brake: within(0, 0.5),
      throttle: within(0, 1),
      aiAutopilot: chance(0.05),
    };
    cells = mine;
    cell = 0;
    useGearHint(t as any, full);
    out.push((mine[3] as number | null) ?? -1);
    cells = null;
  }
  return out;
};
/** A race of up to 12 on the road */
const field = () => {
  const n = 1 + pick(12);
  const me = pick(n);
  return Array.from({ length: n }, (_, i) => ({
    driverCode: String(i),
    isPlayer: i === me,
    trackS: within(0, LENGTH),
    raceDistM: within(0, 4000),
    gapToLeaderS: within(0, 200),
    intervalS: chance(0.1) ? undefined : within(0, 120),
    inPit: chance(0.1),
    retired: chance(0.1),
    finished: chance(0.05),
    dq: chance(0.05),
    lap: 1,
    teamColorHex: "",
  }));
};
const rowsOf = (rows: acc.RelativeRow[], road: boolean) =>
  rows.flatMap((r) => (r.used ? [Number(r.code), Number(r.isPlayer), r.position, r.gapS, r.lapsAhead + 0, Number(r.inPit), ...textOf(gapText(r.gapS, road) as string)] : [-1]));
const lists = () => {
  const standings = field() as any;
  const best = chance(0.2) ? null : within(50000, 120000);
  const last = chance(0.5) ? null : within(50000, 120000);
  const inPit = chance(0.2);
  const board = new acc.RelativeBoard(3);
  board.update({ race: { standings }, bestLapTimeMs: best, lastLapTimeMs: last } as any, LENGTH, inPit);
  const out = rowsOf(board.rows, true);
  acc.fillStandingsRows(board.rows, { standings } as any, chance(0.5) ? "leader" : "interval", inPit);
  return [...out, ...rowsOf(board.rows, false)];
};
const rates = () => {
  const trends = new acc.GapTrends(1000, 0.02);
  const out: number[] = [];
  let now = 0;
  let gap = within(-3, 3);
  let laps = 0;
  for (let k = 0; k < 60; k++) {
    now += chance(0.03) ? within(-2000, 7000) : within(10, 600);
    gap += within(-0.05, 0.05);
    if (chance(0.03)) laps++;
    out.push(["loss", "neutral", "gain"].indexOf(acc.gapTone(gap, trends.update("a", gap, now, laps))) - 1);
  }
  return out;
};
const fuel = () => {
  const race = chance(0.2) ? undefined : { phase: (["lights", "racing", "racing", "finished"] as const)[pick(4)], totalLaps: chance(0.1) ? 0 : 1 + pick(20), lap: 1 + pick(20) };
  const perLap = chance(0.1) ? null : chance(0.05) ? 0.005 : within(0.5, 4);
  const got = acc.fuelEstimate(within(-0.2, 40), perLap, acc.raceLapsToGo(race, within(-0.1, 1.1)));
  return [got.lapsLeft ?? -1, got.marginLaps ?? -99, Number(got.short)];
};

const LIMITS = ["warning", "final_warning", "penalty", "disqualified", "lap_invalid", "cleared", "no_advantage"] as const;
/** What race control says, as `CALLS` in the test */
const CALLS = [
  { kind: "investigation", text: "Contact with C2", detail: "Under investigation" },
  { kind: "penalty", text: "5 s time penalty", detail: "Causing a collision with C2" },
  { kind: "warning", text: "Blue flag warning", detail: "Let C2 through" },
  { kind: "nfa", text: "Racing incident", detail: "No further action" },
  { kind: "retired", text: "C2 is out of the race", detail: "Damage" },
  { kind: "yellow", text: "Yellow flag", detail: "Incident ahead · no overtaking" },
  { kind: "yellow", text: "Double yellow", detail: "Car stopped ahead · slow down, no overtaking" },
  { kind: "green", text: "Track clear" },
];
const PHASES = ["lights", "racing", "racing", "racing", "finished"];
const PIT = ["track", "track", "approach", "lane", "servicing"];
/** What the banner is made of, each value in an order that the test repeats */
const news = (id: () => number) => {
  const stage = [undefined, undefined, "off", "reviewing", "give_back"][pick(5)];
  const pending = stage
    ? { stage, gainS: chance(0.3) ? undefined : within(0, 3), giveBackPosition: chance(0.5) ? undefined : 1 + pick(9), progress: within(0, 1), remainingS: within(0, 9) }
    : undefined;
  const limits = chance(0.4) ? LIMITS[pick(7)] : undefined;
  const quarters = chance(0.3);
  const trackLimits = {
    warnings: quarters ? pick(12) / 4 : pick(4),
    strikesPerPenalty: 3,
    ladder: quarters ? { scoring: "weighted_pts", pointsAllowed: 3 } : undefined,
    pending,
    message: limits ? { kind: limits, atMs: id(), text: "Three strikes", detail: "Turn 4" } : undefined,
  };
  const offTrack = chance(0.2);
  const raced = !chance(0.15);
  const race = {
    phase: PHASES[pick(5)],
    lap: 1 + pick(6),
    totalLaps: chance(0.1) ? 0 : 1 + pick(8),
    yellow: false,
    doubleYellow: false,
    blueFlag: null as string | null,
    blueFlagWarn: false,
    vsc: undefined as unknown,
    giveBack: undefined as unknown,
    raceControl: [] as unknown[],
  };
  const yellow = pick(5);
  race.yellow = yellow === 1 || yellow === 2;
  race.doubleYellow = yellow === 2;
  if (chance(0.3)) {
    race.blueFlag = "C2";
    race.blueFlagWarn = chance(0.5);
  }
  if (chance(0.2)) race.vsc = { phase: chance(0.3) ? "ending" : "deployed", deltaS: within(-1.5, 1.5), graceS: chance(0.5) ? 0 : 1 };
  if (chance(0.15)) race.giveBack = { code: "C2", double: chance(0.5), remainingS: within(0, 9), progress: within(0, 1) };
  const calls = pick(3);
  for (let i = 0; i < calls; i++) race.raceControl.push({ ...CALLS[pick(8)], id: id(), atMs: 0 });
  const pit = {
    phase: PIT[pick(5)],
    limitKmh: 80,
    stopsMade: pick(3),
    stopsRequired: pick(4),
    entryM: chance(0.3) ? undefined : pick(300),
    entrySide: undefined as string | undefined,
  };
  if (pit.entryM !== undefined) pit.entrySide = chance(0.5) ? "right" : "left";
  return { trackLimits, offTrack, race: raced ? race : undefined, pit: chance(0.1) ? undefined : pit };
};
const KINDS = ["giveBack", "vsc", "blueWarn", "blue", "yellow", "doubleYellow", "limits", "review", "feed", "boxCall", "pitWindow"];
const TONES = ["info", "caution", "loss", "gain", "neutral"];
const told = (item: acc.BannerItem | null) => (item ? [KINDS.indexOf(item.kind), TONES.indexOf(item.tone), Number(item.sticky), item.priority, item.stops ?? 0] : [-1]);
const banner = () => {
  const queue = new acc.BannerQueue(4000, 15000);
  let id = 0;
  let now = 0;
  const out: number[] = [];
  let shown = news(() => ++id);
  for (let k = 0; k < 25; k++) {
    now += within(50, 3000);
    if (chance(0.4)) shown = news(() => (chance(0.2) ? id : ++id));
    const items = acc.bannerItems(shown as any);
    out.push(...items.flatMap(told));
    const got = queue.update(now, items);
    out.push(...told(got.current), got.waiting);
  }
  return out;
};
const words = () => {
  let id = 0;
  const t = news(() => ++id);
  const items = acc.bannerItems(t as any);
  const key = chance(0.5) ? "L" : undefined;
  const out: number[] = [];
  for (const item of items) {
    view = { current: item, waiting: 0, nextChangeMs: null };
    const html = renderToStaticMarkup(React.createElement(I18nProvider, null, React.createElement(RaceBanner, { t: t as any, w: { messages: "" } as any, limiterKey: key }))).replace(/<!-- -->/g, "");
    const drawn = html.replace(/<svg.*?<\/svg>/g, "");
    const line = (drawn.match(/>[^<>]+</g) ?? []).map((m) => m.slice(1, -1)).join("|");
    const fill = /pl-2\.5 [^"]*? bg-lc-(\w+)/.exec(html)?.[1] ?? "";
    const pips = [...html.matchAll(/size-2 (bg-lc-caution|inset-ring)/g)].map((m) => (m[1] === "bg-lc-caution" ? "x" : "o")).join("");
    const bar = /scaleX\(([\d.]+)\)/.exec(html)?.[1] ?? "";
    out.push(...textOf([line, fill, pips, bar].join("/").replace(/&#x27;/g, "'")));
  }
  return out;
};
const HEAT = ["cold", "ok", "warm", "hot"];
const bands = () => {
  const low = within(60, 90);
  return [
    acc.tyreBand(within(50, 130), [low, low + 20]),
    acc.brakeBand(within(100, 1100)),
    acc.pressureBand(within(20, 30), within(23, 27)),
    acc.wearBand(within(0, 100)),
  ].map((b) => HEAT.indexOf(b));
};
const fits = () => {
  const show = { session: chance(0.5), banner: chance(0.5) };
  const radar = [0, 0.8, 1, 1.25][pick(4)];
  const W = within(700, 4000);
  return [acc.gtSimTopClearance(show), acc.gtSimEdge(W), acc.gtSimRadarLift(W, within(0.7, 1.6), within(0.7, 2)) ?? -1, acc.gtSimFit(within(0.7, 1.8), W, within(500, 2200), chance(0.5), radar)];
};

printFingerprints("game-layouts-reference.ts", 400, { blind, arcs, scales, lapTrends, order, passes, start, timings, gears, lists, rates, fuel, banner, words, bands, fits });
