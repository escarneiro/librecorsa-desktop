/**
 * What the web version's HUD says about a race against the computer's drivers, for tests/race_feed_test.cpp
 * (hud/race_feed and hud/race_tables): made-up races frame by frame, with the driver cards, the battle strip, the last
 * lap, the order window and the in-car menu's Relative and Standings, those rendered to HTML as in the browser with
 * their texts read back out; and the result page. From the repository's root:
 *
 *   npx tsx native/tools/race-feed-reference.ts > native/tests/race_feed_reference.json
 */
import "./css-stub";
import React from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { HotHudProvider } from "../../src/components/hud/hot-hud";
import { computeNearestRelatives, computeRelatives } from "../../src/components/hud/mfd-data";
import { RelativeSheet, StandingsSheet, useGapTrends } from "../../src/components/hud/mfd/InfoSheets";
import { mfdLook } from "../../src/components/hud/mfd/look";
import { useMfdText } from "../../src/components/hud/mfd/text";
import { RaceIncidentFeed } from "../../src/components/hud/RaceIncidentFeed";
import { RaceResults } from "../../src/components/hud/RaceResults";
import { BladeOrder } from "../../src/components/hud/styles/BladeOrder";
import { useBladeWords } from "../../src/components/hud/styles/BladeParts";
import { I18nProvider } from "../../src/i18n/I18nProvider";
import { battleForecast, BattleTracker } from "../../src/lib/broadcast/battle";
import { FinalLapCue, finalLapState } from "../../src/lib/broadcast/final-lap";
import { BroadcastCardQueue, RaceEventDetector } from "../../src/lib/broadcast/race-events";
import { LapDeltaTracker } from "../../src/lib/sim/lap-delta";
import { raceLapsToGo } from "../../src/lib/sim/low-fuel";
import type { RaceStandingEntry, RaceStatus, TireCompound } from "../../src/types/f1";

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
const round = (x: number, places: number) => Number(x.toFixed(places));

/** A hook run without a page: its state, refs and effects in order, each call one render with those of its effects
 * after it whose values changed */
function runner<A, R>(hook: (a: A) => R): (a: A) => R {
  const internals = (React as unknown as Record<string, { H: unknown }>).__CLIENT_INTERNALS_DO_NOT_USE_OR_WARN_USERS_THEY_CANNOT_UPGRADE;
  const slots: { value: unknown }[] = [];
  return (a) => {
    let at = 0;
    const effects: (() => void)[] = [];
    const slot = (first: () => unknown) => {
      if (at === slots.length) slots.push({ value: first() });
      return slots[at++];
    };
    const dispatcher = {
      useState: (first: unknown) => {
        const s = slot(() => (typeof first === "function" ? (first as () => unknown)() : first));
        return [s.value, (next: unknown) => (s.value = typeof next === "function" ? (next as (v: unknown) => unknown)(s.value) : next)];
      },
      useRef: (first: unknown) => slot(() => ({ current: first })).value,
      useEffect: (run: () => void, by: unknown[]) => {
        const s = slot(() => null);
        const before = s.value as unknown[] | null;
        if (before === null || by.some((v, i) => !Object.is(v, before[i]))) effects.push(run);
        s.value = by;
      },
    };
    const before = internals.H;
    const render = () => {
      at = 0;
      internals.H = dispatcher;
      try {
        return hook(a);
      } finally {
        internals.H = before;
      }
    };
    render();
    effects.splice(0).forEach((run) => run());
    const out = render();
    effects.length = 0;
    return out;
  };
}

const texts = (html: string) => [...html.replace(/<!-- -->/g, "").matchAll(/>([^<>]+)</g)].map((m) => m[1]);
const look = mfdLook(false);
const Words: React.FC<{ show: (text: ReturnType<typeof useMfdText>, blade: ReturnType<typeof useBladeWords>) => React.ReactNode }> = ({ show }) => show(useMfdText(), useBladeWords());
const render = (show: (text: ReturnType<typeof useMfdText>, blade: ReturnType<typeof useBladeWords>) => React.ReactNode) =>
  renderToStaticMarkup(React.createElement(I18nProvider, null, React.createElement(Words, { show })));

// The flags have a chance of their own, so that the races stay as they were
const flags = (() => {
  let at = 814;
  const next = () => ((at = (Math.imul(at, 1103515245) + 12345) >>> 0) >>> 8) / 2 ** 24;
  return { next, one: <T,>(list: readonly T[]) => list[Math.floor(next() * list.length)] };
})();
const FLAGS = ["yellow", "doubleYellow", "blue", "vsc"] as const;

const LAP = 420;
const CODES = ["ABA", "BEB", "CIC", "DOD", "EFE", "FUF", "GAG", "HEH", "IKI", "JOJ", "KUK", "LAL"];
const TYRES: TireCompound[] = ["soft", "medium", "hard", "intermediate", "wet"];
const carOf = (code: string) => CODES.indexOf(code);

interface Car {
  code: string;
  player: boolean;
  grid: number;
  speed: number;
  distM: number;
  best: number | null;
  last: number | null;
  lapAt: number;
  finished: number | null;
  out: boolean;
  dq: boolean;
  penaltyS: number;
  stops: number;
  box: { elapsedS: number; totalS: number } | null;
  inPit: boolean;
  tyres: TireCompound;
}

/** The player's best lap, as the delta keeps it */
function lapOf(every: number): LapDeltaTracker {
  const tracker = new LapDeltaTracker(LAP);
  const at = (s: number) => Math.round(s * every + (s % 70) * 5);
  for (let lap = 1; lap <= 3; lap++)
    for (let s = 0; s < LAP; s += 5)
      tracker.update({ lapCount: lap, lastLapTimeMs: lap > 1 ? at(LAP) : null, bestLapTimeMs: lap > 1 ? at(LAP) : null, trackDistanceM: s, currentLapTimeMs: at(s), runId: 0 } as never);
  return tracker;
}

function made(k: number) {
  const count = pick([2, 3, 5, 6, 8, 9, 12]);
  // Of battles that last: nobody stops, and those near stay near
  const calm = k % 3 === 1;
  const laps = calm ? 9 : pick([1, 2, 5, 6, 8]);
  const timed = k % 5 === 4;
  const nobody = k % 9 === 8;
  const own = k % 3 !== 2;
  const me = nobody ? -1 : Math.floor(random() * count);
  const base = within(26, 34);
  const cars: Car[] = Array.from({ length: count }, (_, i) => ({
    code: CODES[i],
    player: i === me,
    grid: i,
    speed: base * (1 + within(-0.02, 0.02)),
    distM: -4 - i * within(6, 9),
    best: null,
    last: null,
    lapAt: 0,
    finished: null,
    out: false,
    dq: false,
    penaltyS: 0,
    stops: 0,
    box: null,
    inPit: false,
    tyres: pick(TYRES),
  }));
  const every = k % 2 ? round(within(28, 40), 1) : 0;
  const tracker = every ? lapOf(every) : null;
  const detector = new RaceEventDetector();
  const queue = new BroadcastCardQueue();
  const battles = new BattleTracker();
  const cue = new FinalLapCue();
  const trends = runner((a: { rows: ReturnType<typeof computeRelatives>; lap: number; run: number }) => useGapTrends(a.rows, a.lap, a.run));
  let nowMs = round(within(0, 5000), 1);
  let nowS = 0;
  let run = 1;
  const rolling = k % 4 === 3;
  const frames = [];
  for (let f = 0; f < 80; f++) {
    const dt = chance(0.03) ? within(3, 24) : within(0.3, 2.2);
    nowMs = round(nowMs + dt * 1000, 1);
    const lights = !rolling && f < 3;
    if (!lights) {
      nowS += dt;
      for (const c of cars) {
        if (c.out) continue;
        if (chance(0.06)) c.speed = base * (1 + within(-0.05, 0.05));
        if (!c.box && !c.inPit && !calm && chance(0.012)) c.inPit = true;
        else if (c.inPit && !c.box && chance(0.4)) {
          if (chance(0.8)) c.box = { elapsedS: 0, totalS: round(within(2, 7), 1) };
          else c.inPit = false;
        } else if (c.box) {
          c.box = { ...c.box, elapsedS: round(c.box.elapsedS + dt, 2) };
          if (c.box.elapsedS >= c.box.totalS) {
            c.box = null;
            c.stops += 1;
            c.inPit = chance(0.5);
            c.tyres = pick(TYRES);
          }
        } else if (c.inPit && c.stops > 0) c.inPit = false;
        const before = Math.floor(c.distM / LAP);
        // Two that are near stay so now and then
        const next = cars.find((o) => o !== c && !o.out && o.distM > c.distM && o.distM - c.distM < 28);
        c.distM += (next && chance(calm ? 0.93 : 0.8) ? next.speed : c.speed) * dt * (c.box ? 0 : c.inPit ? 0.6 : 1);
        c.distM = round(c.distM, 3);
        if (Math.floor(c.distM / LAP) > before && before >= 0) {
          c.last = Math.round((nowS - c.lapAt) * 1000 + within(-300, 300));
          if (c.best === null || c.last < c.best) c.best = c.last;
          c.lapAt = nowS;
        }
        if (c.finished === null && c.distM >= laps * LAP) c.finished = round(nowS, 3);
        if (c.finished === null && chance(calm ? 0.0004 : 0.0025)) c.out = true;
        if (chance(0.003)) c.penaltyS += 5;
        if (c.player && chance(0.001)) c.dq = c.out = true;
      }
    }
    // Back in time
    if (chance(0.006)) for (const c of cars) c.distM = Math.max(c.distM - within(10, 200), -20);
    for (const c of cars) c.distM = round(c.distM, 3);
    if (chance(0.004)) run++;
    const order = [...cars].sort((a, b) => Number(a.out) - Number(b.out) || (a.finished ?? 1e9) - (b.finished ?? 1e9) || b.distM - a.distM);
    const lead = order[0];
    let floor = 0;
    const lapNow = (c: Car) => Math.max(1, Math.min(laps, Math.floor(c.distM / LAP) + 1));
    const standings: RaceStandingEntry[] = order.map((c, i) => {
      const before = floor;
      floor = Math.max(floor, lights ? 0 : round(Math.max(0, (lead.distM - c.distM) / base), 3));
      return {
        driverCode: c.code,
        teamColorHex: "#336699",
        isPlayer: c.player,
        lap: lapNow(c),
        gapToLeaderS: floor,
        intervalS: i ? floor - before : undefined,
        finished: c.finished !== null,
        retired: c.out || undefined,
        dq: c.dq || undefined,
        bestLapMs: c.best,
        lastLapMs: c.last,
        trackS: round(((c.distM % LAP) + LAP) % LAP, 3),
        raceDistM: c.distM,
        compound: c.tyres,
        penaltyS: c.penaltyS || undefined,
        inPit: c.inPit || undefined,
        pitStops: c.stops || undefined,
        pitBox: c.box ?? undefined,
      } as RaceStandingEntry;
    });
    const mine = order.findIndex((c) => c.player);
    const shown = order[Math.max(0, mine)];
    const over = mine >= 0 && (shown.finished !== null || shown.out);
    const timeUp = !timed || lead.distM > (laps - 1) * LAP;
    const near = (i: number) =>
      mine < 0 || i < 0 || i >= order.length || chance(0.1)
        ? undefined
        : { driverCode: chance(0.1) ? pick(CODES.slice(0, count)) : order[i].code, gapS: round(Math.abs(standings[mine].gapToLeaderS - standings[i].gapToLeaderS) + within(0, 0.05), 3), changeS: chance(0.3) ? undefined : round(within(-0.2, 0.2), 3) };
    const forming = rolling && f < 4;
    const race = {
      phase: lights ? "lights" : over ? "finished" : "racing",
      lightsOn: 0,
      position: mine + 1,
      fieldSize: count,
      lap: lapNow(shown),
      totalLaps: timeUp ? laps : undefined,
      timeLeftS: timed ? round(Math.max(0, 95.3 - nowS), 2) : undefined,
      standings,
      splits: lights || over ? undefined : { ahead: near(mine - 1), behind: near(mine + 1) },
      rollingFormation: forming ? {} : undefined,
    } as unknown as RaceStatus;
    const shows = flags.next() < 0.45;
    const which = flags.one(FLAGS);
    const also = flags.next() < 0.3;
    const vsc = { phase: flags.one(["deployed", "ending"] as const), deltaS: round((flags.next() - 0.5) * flags.one([1.2, 3, 30, 300]), 3), graceS: flags.one([0, 0, 2.5]), deltaSpeedKmh: 100 };
    const flagged = {
      vsc: !lights && shows && which === "vsc" ? vsc : undefined,
      doubleYellow: !lights && shows && (which === "doubleYellow" || (also && which === "vsc")),
      yellow: !lights && shows && (which === "yellow" || which === "doubleYellow" || (also && which === "vsc")),
      blueFlag: !lights && shows && (which === "blue" || also) ? CODES[Math.floor(flags.next() * count)] : undefined,
      blueFlagWarn: flags.next() < 0.4,
    };
    Object.assign(race, flagged);
    const only = flags.one(["all", "penalties"] as const);
    const feed = render(() => React.createElement(RaceIncidentFeed, { messages: undefined, yellow: flagged.yellow, doubleYellow: flagged.doubleYellow, blueFlag: flagged.blueFlag, blueFlagWarn: flagged.blueFlagWarn, vsc: flagged.vsc, show: only }));

    queue.push(detector.update(race, nowMs), nowMs);
    const hold = chance(0.05);
    const card = queue.current(nowMs, hold);
    const battle = battles.update(race, nowMs, { playerOnly: own });
    const event = card && { ...card.event, car: carOf(card.event.code), code: undefined, color: undefined, name: undefined };
    const speedMs = round(within(0, 40), 2);
    const playerS = round(Math.min(LAP - 0.01, Math.max(0, (standings[mine]?.trackS ?? 0) + within(-1, 1))), 3);
    const t = { race, runId: run, trackDistanceM: playerS, speedMs, trackProgress: 0, lapCount: lapNow(shown), bestLapTimeMs: null, lastLapTimeMs: null, currentLapTimeMs: 0, outLap: false } as never;
    const out: Record<string, unknown> = {
      nowMs,
      race: {
        phase: race.phase,
        lap: race.lap,
        laps: race.totalLaps ?? null,
        left: race.timeLeftS ?? null,
        forming,
        flags: {
          vsc: flagged.vsc ? [vsc.deltaS, Number(vsc.phase === "ending"), vsc.graceS] : null,
          yellow: Number(flagged.yellow) + Number(flagged.doubleYellow),
          blue: flagged.blueFlag ? [carOf(flagged.blueFlag), Number(flagged.blueFlagWarn)] : null,
        },
        cars: order.map((c, i) => {
          const s = standings[i];
          return [carOf(c.code), Number(c.player), c.grid, s.lap, s.gapToLeaderS, s.intervalS ?? null, Number(s.finished) + 2 * Number(c.out) + 4 * Number(c.dq) + 8 * Number(c.inPit), c.best, c.last, c.penaltyS, s.trackS, c.distM, c.stops, c.box ? [c.box.elapsedS, c.box.totalS] : null, TYRES.indexOf(c.tyres)];
        }),
        splits: (["ahead", "behind"] as const).map((w) => {
          const s = race.splits?.[w];
          return s ? [carOf(s.driverCode), s.gapS, s.changeS ?? null] : null;
        }),
      },
      notice: { all: only === "all", texts: texts(feed), ring: /inset-ring-lc-[a-z]+\/\d+/.exec(feed)?.[0] ?? "", urgent: feed.includes("lc-alert"), loss: feed.includes("text-lc-loss") },
      hold,
      card: card && { id: card.id, startMs: card.startMs, event },
      battle: battle && { id: battle.id, position: battle.position, ahead: carOf(battle.ahead.driverCode), behind: carOf(battle.behind.driverCode), gapS: battle.gapS, forecast: battle.forecast },
      final: finalLapState(race),
      cue: cue.update(race, nowMs),
      toGo: raceLapsToGo(race, 0.375),
    };
    if (mine >= 0) {
      const rows = computeRelatives(t, tracker, LAP, "soft", "YOU");
      const grew = trends({ rows, lap: lapNow(shown), run });
      const inPit = new Set(standings.filter((s) => s.inPit).map((s) => s.driverCode));
      Object.assign(out, { run, s: playerS, speed: speedMs });
      // Drawn on some of the frames only
      if (f % 3 === 0) {
        const html = render((text) => React.createElement(RelativeSheet, { rows, racing: true, inPit, trends: grew, look, text }));
        const lines = html.split("<li").slice(1).map((l) => l.split("</li>")[0]);
        const foot = html.slice(html.lastIndexOf("mt-auto"));
        const nearest = computeNearestRelatives(t, tracker, LAP);
        out.relative = {
          rows: lines.map((l) => ({
            texts: texts(l),
            close: l.includes("3px 0 0 var(--color-lc-gain)") ? 1 : l.includes("3px 0 0 var(--color-lc-caution)") ? -1 : 0,
            good: /w-12 text-end text-\[11px\] [^"]*text-lc-gain/.test(l),
          })),
          foot: texts(foot),
          catching: foot.includes("text-lc-gain"),
          caught: foot.includes("text-lc-caution"),
          nearest: [nearest.ahead, nearest.behind].map((n) => n && [carOf(n.code), n.gapS]),
        };
      }
      if (f % 3 === 1) {
        const gaps = chance(0.75) ? "you" : "leader";
        const layer = { writer: null, ctx: { t, deltaS: null, lapInvalid: false, ersState: "neutral" as const } };
        const html = render((_, w) => React.createElement(HotHudProvider, { value: layer }, React.createElement(BladeOrder, { t, w, compound: "soft", lapInvalid: false, gaps, weather: null })));
        const lines = html.split("grid-cols-[30px").slice(2);
        const header = html.split("grid-cols-[30px")[0];
        out.order = {
          gaps,
          header: texts(header),
          tone: /role="status" class="[^"]*(bg-lc-[a-z]+)"/.exec(header)?.[1] ?? "",
          lit: header.includes("text-lc-caution"),
          broken: html.includes("h-[3px]"),
          rows: lines.map((l) => ({
            texts: texts(l.replace(/<title>[^<]*<\/title>/g, "")),
            trend: /<svg[^>]*"[^"]*text-lc-gain/.test(l) ? 1 : /<svg[^>]*"[^"]*text-lc-loss/.test(l) ? -1 : 0,
            out: l.includes("opacity-55"),
          })),
        };
      }
    }
    if (f % 3 === 2) {
      const scroll = pick([0, 0, 0, -2, 1, 3, 9, -9]);
      const grid = new Map(cars.map((c) => [c.code, c.grid + 1]));
      const html = render((text) => React.createElement(StandingsSheet, { t, laps: [], scroll, grid, look, text }));
      const lines = html.split('<div class="lc-data flex h-5.75').slice(1).map((l) => l.split("</div>")[0]);
      out.standings = {
        scroll,
        broken: html.includes("mx-2 h-px"),
        rows: lines.map((l) => ({ texts: texts(l), fastest: l.includes("text-lc-best") })),
        foot: texts(html.slice(html.lastIndexOf("mt-auto"))),
      };
    }
    frames.push(out);
  }
  return { every, own, me, frames };
}

const races = Array.from({ length: 36 }, (_, k) => made(k));

const forecasts = Array.from({ length: 1500 }, () => {
  let gap = within(0.2, 1.5);
  const gaps = Array.from({ length: Math.floor(within(0, 7)) }, () => (gap = round(Math.max(0.05, gap + within(-0.15, 0.12)), 3)));
  const now = chance(0.1) ? 0.3 : round(within(0.1, 1.6), 3);
  const left = Math.floor(within(0, 12));
  return { gaps, now, left, forecast: battleForecast(gaps, now, left) };
});

/** The result page's texts: the player's own summary and the table */
const REASONS = ["collision", "wall_impact", "suspension", "damage", "track_limits"] as const;
const results = Array.from({ length: 150 }, () => {
  const count = pick([1, 2, 5, 12]);
  const laps = pick([1, 5, 12]);
  const final = chance(0.6);
  const me = Math.floor(random() * count);
  const grid = CODES.slice(0, count).map((_, i) => i).sort(() => random() - 0.5);
  let gap = 0;
  let ended = false;
  const rows = grid.map((car, i) => {
    ended = ended || (i > 0 && chance(0.12));
    const dnf = ended && (chance(0.7) || i > 0 && final);
    const dq = dnf && car === me && chance(0.3);
    const running = ended && !dnf;
    gap += within(0, 40);
    const lapsDown = !ended && i > 2 && chance(0.2) ? pick([1, 2]) : 0;
    const time = dnf || running ? null : round(within(60, 4000) + gap, 3);
    return {
      position: i + 1,
      driverCode: CODES[car],
      name: CODES[car],
      teamColorHex: "#336699",
      isPlayer: car === me,
      gridPosition: Math.floor(random() * count) + 1,
      finishTimeS: time,
      gapS: i === 0 || lapsDown || time === null ? null : round(gap, 4),
      lapsDown,
      lapsCompleted: Math.floor(within(0, laps + 1)),
      bestLapMs: chance(0.1) ? null : pick([61234, 61234, 62001, 59999, 75000]),
      dnf,
      dq: dq || undefined,
      dnfReason: dnf ? pick(REASONS) : undefined,
      penaltyS: chance(0.2) ? pick([5, 10, 7.25]) : undefined,
      car,
    };
  });
  const race = { phase: "finished", totalLaps: laps, results: rows, resultsFinal: final, standings: [] } as never;
  const html = renderToStaticMarkup(React.createElement(I18nProvider, null, React.createElement(RaceResults, { race, trackName: "TRACK", onRestart: () => {} })));
  const [top, table] = html.split("<tbody");
  const summary = top.slice(top.indexOf('aria-label="Your race"'), top.indexOf("<table"));
  return {
    laps,
    final,
    rows: rows.map((r) => [r.car, Number(r.isPlayer), r.gridPosition - 1, r.finishTimeS, r.gapS, r.lapsDown, r.lapsCompleted, r.bestLapMs, r.penaltyS ?? 0, Number(r.dnf), Number(Boolean(r.dq)), r.dnfReason ? REASONS.indexOf(r.dnfReason) : null]),
    header: texts(top.slice(0, top.indexOf('aria-label="Your race"'))),
    summary: texts(summary),
    table: table.split("<tr").slice(1).map((l) => ({ texts: texts(l.split("</tr>")[0].replace(/<title>[^<]*<\/title>/g, "")), fastest: l.includes('aria-label="Fastest lap"'), loss: l.includes("lc-data text-lc-ui-sm text-lc-loss") })),
  };
});

process.stdout.write(`${JSON.stringify({ races, forecasts, results })}\n`);
