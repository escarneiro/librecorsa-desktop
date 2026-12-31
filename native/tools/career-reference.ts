/**
 * Careers as the web version plays them: made-up ones from their start to their end, every step with what it made of
 * the career; with the ladder's tables, rivals, conditions, scores, live panels, tallies of made-up races, and saves
 * read back. For `tests/career_test.cpp`, `career_file_test.cpp` and `round_tally_test.cpp`. From the repository's root:
 *
 *   npx tsx native/tools/career-reference.ts > native/tests/career_reference.json
 *
 * With WIDE=1 many more, too many to keep: read by the tests with LCD_CAREER_REFERENCE=FILE
 */
import { recordCareerOutcome, retireCareerRound, retryCareerRound, retryOfferOf, type RetryBase } from "../../src/components/career/career-record";
import {
  calibrateFromTestLaps, careerSaveText, chooseSeries, markRoundStarted, newCareer, parseCareerSave, racePlan, recordTestDay,
  roundConditions, seasonCalibration, seasonStandings, settleAdaptive, spendMulligan, startSeason, testCircuit, testTarget, updateRaceSettings,
  updateSeasonSettings, withRun, withoutRun, EMPTY_SAVE, type CareerRun, type RaceOutcome,
} from "../../src/lib/career/career-state";
import {
  AI_LEVELS, CAREER_DISCIPLINES, CAREER_SERIES, RACE_LENGTHS, lapsFor, promotionChoices, roundsFor, seriesById, startingSeries, stopsFor,
  type CareerContent,
} from "../../src/lib/career/ladder";
import { isReleasedSeries } from "../../src/lib/career/released";
import { liveRoundPanel } from "../../src/lib/career/live-round";
import { careerRng, makeRivals } from "../../src/lib/career/rivals";
import { RoundTally } from "../../src/lib/career/round-tally";
import { raceScoreV2, roundBreakdown } from "../../src/lib/career/score-v2";
import type { RaceStatus } from "../../src/types/f1";

const wide = Boolean(process.env.WIDE);
let clock = 1_790_000_000_000;
Date.now = () => clock;

/** The same text for the same value, whatever the order of its members: see `sorted` in the tests */
const sorted = (x: unknown): string => {
  if (Array.isArray(x)) return `[${x.map((y) => sorted(y ?? null)).join()}]`;
  if (x && typeof x === "object")
    return `{${Object.entries(x).filter(([, v]) => v !== undefined).sort(([a], [b]) => (a < b ? -1 : 1)).map(([k, v]) => `${JSON.stringify(k)}:${sorted(v)}`).join()}}`;
  return JSON.stringify(x);
};
const hash = (x: unknown): number => {
  let h = 0x811c9dc5;
  for (const c of new TextEncoder().encode(sorted(x))) h = Math.imul(h ^ c, 0x01000193);
  return h >>> 0;
};

const everything = (): CareerContent => ({
  tracks: new Set(CAREER_SERIES.flatMap((s) => s.calendar)),
  cars: new Set(CAREER_SERIES.flatMap((s) => s.cars as string[])) as CareerContent["cars"],
});
const REALISM = ["casual", "standard", "full"] as const;
const DAMAGE = ["off", "reduced", "full"] as const;

type Rng = () => number;
const int = (r: Rng, from: number, to: number) => from + Math.floor(r() * (to - from + 1));
const one = <T>(r: Rng, xs: readonly T[]): T => xs[Math.floor(r() * xs.length)];

/** A circuit's lap, made of its name; none for a few */
const lapOf = (id: string) => (id.length % 7 === 3 ? 0 : 1500 + ((id.length * 977 + id.charCodeAt(0) * 131) % 12000));

// ---- Careers

function career(seed: number) {
  const r = careerRng(seed * 7717 + 5);
  const content = everything();
  // A third of the careers in a game that lacks some of it
  const missing: string[] = [];
  if (seed % 3 === 0) {
    for (const set of [content.tracks, content.cars] as Set<string>[]) for (const id of [...set]) if (r() < 0.3) { set.delete(id); missing.push(id); }
  }
  const steps: Record<string, unknown>[] = [];
  const discipline = CAREER_DISCIPLINES[seed % 4];
  const starters = startingSeries(discipline, content);
  if (!starters.length) return { seed, missing, discipline, steps };
  let run = newCareer(discipline, one(r, starters).id, content, Math.floor(r() * 2 ** 31))!;
  const first = { discipline, series: run.season!.seriesId, seed: run.seed, now: clock };
  const step = (op: string, args: object, next: CareerRun | null, more: object = {}) => {
    const changed = next !== null && next !== run;
    if (next) run = next;
    steps.push({ op, now: clock, ...args, changed, ...more, hash: hash(run) });
    clock += int(r, 1, 100000);
  };
  steps.push({ op: "new", now: clock, hash: hash(run) });
  const code = () => (r() < 0.5 ? one(r, run.rivals).code.toLowerCase() : "ZZZ");
  const skilled = r() < 0.5 ? 0.15 : 0.6;
  for (let n = 0; n < 220 && run.status === "active"; n++) {
    clock += 1000;
    if (!run.season || (!run.season.started && r() < 0.3)) {
      const series = run.season && r() < 0.2 ? "gte" : one(r, run.choices.length ? run.choices : ["gte"]);
      step("choose", { series }, chooseSeries(run, series, content));
      if (!run.season) continue;
    }
    if (r() < 0.25) {
      const patch: Record<string, unknown> = {};
      if (r() < 0.5) patch.length = one(r, RACE_LENGTHS);
      if (r() < 0.3) patch.mulligans = int(r, -1, 8);
      if (r() < 0.3) patch.car = one(r, [...content.cars]);
      if (r() < 0.4) patch.circuits = Array.from({ length: int(r, 0, 9) }, () => one(r, seriesById(run.season!.seriesId)!.calendar));
      step("season", { patch }, updateSeasonSettings(run, patch, content));
    }
    if (r() < 0.25) {
      const patch: Record<string, unknown> = {};
      if (r() < 0.4) patch.raceLength = one(r, RACE_LENGTHS);
      if (r() < 0.4) patch.aiLevel = one(r, AI_LEVELS);
      if (r() < 0.3) patch.damage = one(r, DAMAGE);
      if (r() < 0.4) patch.gridSize = int(r, 2, 14);
      if (r() < 0.3) patch.qualifying = one(r, [0, 5, 10, 15]);
      if (r() < 0.4) patch.adaptive = r() < 0.6;
      step("race", { patch }, updateRaceSettings(run, patch));
    }
    if (r() < 0.15) {
      // As an older version leaves it
      const season = { ...run.season!, race: { ...run.season!.race } };
      if (r() < 0.5) delete season.adaptiveSkill;
      else season.race.aiLevel = one(r, AI_LEVELS);
      run = { ...run, season };
      const spoiled = { level: season.race.aiLevel, following: season.adaptiveSkill !== undefined };
      step("older", spoiled, r() < 0.5 ? settleAdaptive(run) : run);
      steps[steps.length - 1].settled = hash(settleAdaptive(run));
    }
    if (r() < 0.3) {
      const at = r() < 0.8 ? testCircuit(run.season!) : { trackId: "chang", roundIndex: 0 };
      if (at) {
        const usual = int(r, 60000, 150000);
        const base = 1 + int(r, 0, 5) / 100;
        const aim = testTarget(run, usual, base);
        const bestMs = r() < 0.8 ? Math.round((aim?.ms ?? usual) * (0.98 + r() * 0.04)) + 0.25 : null;
        const day = { trackId: at.trackId, car: run.season!.settings.car, laps: int(r, 0, 9), bestMs, targetMs: r() < 0.8 ? (aim?.ms ?? null) : null, ...(r() < 0.8 ? { cleanLaps: int(r, 0, 3) } : {}) };
        step("test", { day, usual, base }, recordTestDay(run, day), { at, aim });
        if (aim) {
          step("follow", { track: day.trackId, car: day.car, aim, base }, calibrateFromTestLaps(run, { trackId: day.trackId, car: day.car, targetMs: aim.ms, targetSkill: aim.skill, refBase: base }), {});
          steps[steps.length - 1].calibration = seasonCalibration(run.season!);
        }
      }
    }
    if (!run.season!.started) {
      const known = r() < 0.8;
      step("start", { known }, startSeason(run, known ? lapOf : undefined));
      // A season that began before the second scoring
      if (seed % 5 === 1) {
        const { scoring: _s, ...season } = run.season!;
        void _s;
        run = { ...run, season };
        step("first scoring", {}, run);
      }
      continue;
    }
    const me = code();
    const plan = racePlan(run, lapOf, me)!;
    step("mark", { round: plan.roundIndex }, markRoundStarted(run, plan.roundIndex), { code: me, plan });
    const conditions = roundConditions(run, run.season!.seriesId, plan.roundIndex, r() < 0.2);
    steps[steps.length - 1].conditions = conditions;
    if (r() < 0.2) {
      step("mulligan", {}, spendMulligan(run));
      if (r() < 0.5) step("mark", { round: plan.roundIndex }, markRoundStarted(run, plan.roundIndex), { code: me, plan: racePlan(run, lapOf, me) });
    }
    const standings = seasonStandings(run.season!);
    // The race: the quicker rivals first, some luck, some out
    const cars = [...plan.drivers.map((d) => ({ code: d.code, isPlayer: false, k: run.rivals.find((x) => x.id === d.id)!.rating + r() })), { code: me, isPlayer: true, k: 2 * (r() < skilled ? r() * 0.5 : 0.5 + r() * 0.5) }].sort((a, b) => b.k - a.k);
    if (r() < 0.05) cars.splice(cars.findIndex((c) => c.isPlayer), 1);
    const results: RaceOutcome["results"] = cars.map((c, i) => ({
      code: r() < 0.03 && !c.isPlayer ? "???" : c.code,
      isPlayer: c.isPlayer,
      position: i + 1,
      dnf: r() < 0.08,
      dq: r() < 0.02,
      ...(r() < 0.9 ? { gridPosition: int(r, 1, cars.length) } : {}),
      ...(r() < 0.95 ? { lapsCompleted: int(r, 0, 3) ? plan.laps : int(r, 0, plan.laps) } : {}),
      bestLapMs: r() < 0.9 ? int(r, 80000, 80010) + 0.5 : null,
      ...(r() < 0.6 ? { penaltyS: one(r, [0, 0, 0, 2.5, 3, 10]) } : {}),
    }));
    const outcome: RaceOutcome = {
      results,
      laps: plan.laps,
      lapsLed: r() < 0.5 ? 0 : int(r, 0, plan.laps),
      ...(r() < 0.9 ? { cleanLaps: int(r, 0, plan.laps + 1) } : {}),
      ...(r() < 0.9 ? { avgPos: r() * 12 } : {}),
      ...(r() < 0.9 ? { incidents: int(r, 0, 6) } : {}),
      ...(r() < 0.9 ? { realism: one(r, REALISM) } : {}),
    };
    const ms = (chance: number) => (r() < chance ? 90000 * (0.985 + r() * 0.03) : null);
    const pace = r() < 0.85 ? { playerMedianMs: ms(0.8), fieldMedianMs: ms(0.95), playerQualifyingMs: ms(0.6), fieldQualifyingMedianMs: ms(0.8), ...(r() < 0.5 ? { qualifyingRefBase: 1.02 } : {}) } : null;
    const live = {
      order: results.map((x) => ({ code: x.code, isPlayer: x.isPlayer, out: x.dnf })), grid: r() < 0.9 ? int(r, 1, 8) : null, position: int(r, 1, 8), laps: plan.laps,
      lapsDone: int(r, 0, plan.laps), lapsLed: int(r, 0, 3), fastestLap: r() < 0.3, penaltyS: r() < 0.7 ? 0 : 5, stopsRequired: plan.pitStops, stopsMade: int(r, 0, 3), cleanLaps: 2, incidents: 1,
    };
    const panel = n % 4 === 0 ? { live, panel: liveRoundPanel(run, plan, live) } : {};
    const retires = r() < 0.1;
    const filed = retires ? retireCareerRound(run, plan, content)! : recordCareerOutcome(run, plan, outcome, pace, content)!;
    const base: RetryBase | null = filed.retryBase;
    const summary = filed.summaries[0];
    const offer = retryOfferOf(summary, filed.run, base);
    step(retires ? "retire" : "record", retires ? {} : { outcome, pace }, filed.run, { standings: hash(standings), ...panel, summaries: hash(filed.summaries), offer, base: base ? hash(base.run) : null });
    if (offer && r() < 0.25) step("retry", {}, retryCareerRound(summary, run, base));
  }
  return { seed, missing, ...first, steps, save: careerSaveText({ v: 1, runs: [run], activeId: run.id }) };
}

// ---- Scores by line, of rounds as they are filed and of filed ones under other settings

function scores() {
  const r = careerRng(99);
  return Array.from({ length: wide ? 2000 : 120 }, () => {
    const laps = int(r, 1, 30);
    const round = {
      trackId: "chang", laps, position: int(r, 1, 13), grid: int(r, 1, 13), points: 0, lapsCompleted: int(r, 0, laps + 1), lapsLed: int(r, 0, laps + 1), fastestLap: r() < 0.3,
      penaltyS: one(r, [0, 0, 1, 3, 4]), dnf: r() < 0.1, score: int(r, 0, 9000), mult: int(r, 0, 3000) / 100, lines: [],
      ...(r() < 0.9 ? { cleanLaps: int(r, 0, laps) } : {}), ...(r() < 0.9 ? { avgPos: Math.round(r() * 1200) / 100 } : {}), ...(r() < 0.9 ? { incidents: int(r, 0, 6) } : {}),
      ...(r() < 0.9 ? { realism: one(r, REALISM) } : {}), ...(r() < 0.9 ? { retries: int(r, 0, 6) } : {}), ...(r() < 0.5 ? { aiSkill: int(r, 60, 97) } : {}),
      ...(r() < 0.5 ? { multParts: { ai: 20.5, length: 2, damage: 1, incidents: int(r, 0, 3), realism: 2 } } : {}),
    };
    const race = { raceLength: one(r, RACE_LENGTHS), aiLevel: one(r, AI_LEVELS), damage: one(r, DAMAGE), gridSize: int(r, 1, 12), qualifying: one(r, [0, 5] as const), ...(r() < 0.5 ? { adaptive: true as const } : {}) };
    const series = one(r, CAREER_SERIES);
    const context = { gridSize: race.gridSize, race, series, adaptiveSkill: round.aiSkill };
    return { round, race, skill: series.skill, now: raceScoreV2(round, context), filed: roundBreakdown(round, { version: 2, ...context }), first: roundBreakdown(round, { version: 1, ...context }) };
  });
}

// ---- Races as a page sees them, a few times a lap

function tally(seed: number) {
  const r = careerRng(seed + 4000);
  const laps = int(r, 3, 12);
  const names = Array.from({ length: int(r, 2, 7) }, (_, i) => `C${i}X`);
  const seen: unknown[] = [];
  const reads: unknown[] = [];
  let count = new RoundTally();
  const cars = ["", ...names].map((code) => ({ code, at: seed % 3 === 1 ? 2.5 : 1, last: null as number | null, pace: 1 / (3 + r() * 2), done: false, out: false }));
  const calls: { lap: number; reason: string }[] = [];
  const marks = { strikes: [] as number[], offs: [] as number[], ...(r() < 0.7 ? { autopilot: [] as number[] } : {}) };
  let vsc = false;
  const look = (phase: RaceStatus["phase"], realism: (typeof REALISM)[number]) => {
    const order = [...cars].sort((a, b) => b.at - a.at);
    const me = cars[0];
    const race = {
      phase, lap: Math.min(laps, Math.floor(me.at)), position: order.indexOf(me) + 1, ...(r() < 0.8 ? { totalLaps: laps } : {}), ...(vsc ? { vsc: { phase: "deployed" } } : {}),
      standings: order.map((c) => ({ isPlayer: c.code === "", driverCode: c.code || "ME", lap: Math.floor(c.at), lastLapMs: c.last, ...(c.out ? { retired: true } : {}), finished: c.done, inPit: r() < 0.04 })),
      ...(phase === "finished" ? { results: order.map((c) => ({ isPlayer: c.code === "", driverCode: c.code || "ME", dnf: c.out, ...(r() < 0.9 ? { lapsCompleted: Math.min(laps, Math.floor(c.at) - (c.done ? 0 : 1)) } : {}) })) } : {}),
      ...(seed % 2 ? { qualifying: ["", ...names].map((code, i) => ({ code: code || "ME", isPlayer: code === "", lapMs: i % 5 === 3 ? null : 80000 + ((i * 7919 + seed * 31) % 2000) })) } : {}),
      ...(calls.length ? { playerCalls: [...calls] } : {}),
    } as unknown as RaceStatus;
    count.update(race, realism, laps);
    seen.push({ race, realism });
    return race;
  };
  let level = one(r, REALISM);
  let race = seed % 3 === 1 ? look("racing", level) : look("lights", level);
  for (let k = 0; k < 400 && !cars[0].done; k++) {
    if (r() < 0.02) level = one(r, REALISM);
    if (r() < 0.02) vsc = !vsc;
    // A stall of the page now and then
    const time = r() < 0.03 ? 2.2 : 0.8 * r();
    for (const c of cars) {
      if (c.done || c.out) continue;
      const before = Math.floor(c.at);
      c.at += c.pace * time * 2 * r();
      if (Math.floor(c.at) > before) c.last = r() < 0.95 ? Math.round(90000 / c.pace / 4 + r() * 3000 + (r() < 0.1 ? 9000 : 0)) : null;
      if (c.at >= laps + 1) (c.done = true), (c.at = laps + (r() < 0.3 ? 1 : 0.999));
      else if (c.code && r() < 0.002) c.out = true;
    }
    const lap = Math.min(laps, Math.floor(cars[0].at));
    if (r() < 0.01) marks.strikes.push(lap);
    if (r() < 0.01) marks.offs.push(lap);
    if (r() < 0.01) marks.autopilot?.push(lap);
    if (r() < 0.02) calls.push({ lap, reason: one(r, ["collision", "contact_warning", "pit_speeding", "track_limits", "pit_stop_missed", "compound_rule_missed", "blue_flag", "jump_start"]) });
    // The lights again, without a word
    if (k === 40 && seed % 5 === 0) look("lights", level);
    race = look(cars[0].done ? "finished" : "racing", level);
    if (k % 9 === 0) reads.push({ after: seen.length, marks: structuredClone(marks), live: count.live(race, marks), result: count.result(race, marks) });
    if (k === 25 && seed % 4 === 0) {
      count = RoundTally.restartedFrom(count);
      seen.push({ again: true });
      reads.push({ after: seen.length, marks: structuredClone(marks), live: count.live(race, marks), result: count.result(race, marks) });
    }
  }
  race = look("finished", "casual");
  reads.push({ after: seen.length, marks, base: 1.03, live: count.live(race, marks), result: count.result(race, marks, 1.03) });
  return { laps, seen, reads };
}

// ---- Saves

function saves(played: string) {
  const good = JSON.parse(played) as { v: 1; runs: CareerRun[]; activeId: string };
  const run = good.runs[0];
  clock = 1_800_000_000_000;
  const open = newCareer("road", "clubCup_europe", everything(), 77)!;
  const club = startSeason(updateSeasonSettings(open, { length: "short" }, everything()), lapOf);
  const inScirocco = (c: CareerRun): CareerRun => ({ ...c, season: { ...c.season!, settings: { ...c.season!.settings, car: "vw-scirocco-gtx" as never } } });
  const out: { name: string; text: string; out: string; json: unknown }[] = [];
  const save = (name: string, x: unknown) => {
    const text = typeof x === "string" ? x : JSON.stringify(x);
    const read = parseCareerSave(JSON.parse(text));
    const settled = { ...read, runs: read.runs.map(settleAdaptive) };
    out.push({ name, text, out: sorted(JSON.parse(careerSaveText(settled))) });
  };
  const v1 = (runs: unknown[], more: object = {}) => ({ v: 1, runs, activeId: null, ...more });
  save("played", good);
  save("open", v1([open]));
  save("two", v1([open, { ...run, id: "x" }], { activeId: "x" }));
  save("nothing", v1([]));
  save("shown one is gone", v1([open], { activeId: "gone" }));
  save("in the Scirocco, before its start", v1([{ ...inScirocco(open), choices: ["clubCup_americas", "clubCup_europe"] }]));
  save("in the Scirocco, under way", v1([inScirocco(club)]));
  save("in the Scirocco, some time ago", v1([{ ...club, lastSeason: inScirocco(club).season, history: run.history.map((h) => ({ ...h, seriesId: "clubCup_asiaPacific", car: "vw-scirocco-gtx" })) }]));
  save("of a later version", v1([open, { id: "later", discipline: "rally", rivals: 3 }, { ...open, id: "series", season: { ...open.season, seriesId: "gt9" } }], { activeId: "later" }));
  save("removed", v1([open, { ...open, id: "b" }, { id: "later", discipline: "rally" }], { removed: ["b", "later", 4] }));
  save("no careers", v1([null, 4, {}, { id: 5 }, { id: "a", discipline: 3 }, { ...open, rivals: null }, { ...open, history: 1 }, { ...open, season: 4 }, { ...open, season: undefined }]));
  save("members of its own", v1([{ ...open, colour: "red", season: { ...open.season, weather: [1, 2.5], race: { ...open.season!.race, tyres: "soft" } } }]));
  const day = { trackId: "chang", car: "liana", laps: 3, bestMs: 90000.5, targetMs: null };
  const tests = [day, { ...day, laps: 1.5 }, { ...day, bestMs: 0 }, { ...day, car: 3 }, null, { ...day, targetMs: "x" }, { ...day, cleanLaps: 2, bestMs: null }];
  save("test days", v1([{ ...open, season: { ...open.season, tests } }]));
  save("no test day", v1([{ ...open, season: { ...open.season, tests: "none" } }]));
  for (const change of [{ adaptiveSkill: undefined }, { race: { ...open.season!.race, aiLevel: "expert" } }]) save("half set", v1([{ ...open, season: { ...open.season, ...change } }]));
  const deleted = withoutRun(withRun(withRun(EMPTY_SAVE, open), { ...open, id: "b" }), "b");
  return { saves: out, open: JSON.stringify(v1([open])), deleted: sorted(JSON.parse(careerSaveText(deleted))) };
}

const careers = Array.from({ length: wide ? 160 : 20 }, (_, i) => career(i + 1));
const partial = careerRng(5);
const contents = Array.from({ length: 40 }, () => {
  const all = everything();
  const missing = [...all.tracks, ...all.cars].filter(() => partial() < 0.4);
  const content = { tracks: new Set([...all.tracks].filter((t) => !missing.includes(t))), cars: new Set([...all.cars].filter((c) => !missing.includes(c))) } as CareerContent;
  return { missing, starts: CAREER_DISCIPLINES.map((d) => startingSeries(d, content).map((s) => s.id)), next: CAREER_SERIES.map((s) => promotionChoices(s, content).map((x) => x.id)) };
});
console.log(JSON.stringify({
  series: CAREER_SERIES.map((s) => ({
    ...s, released: isReleasedSeries(s.id),
    rounds: RACE_LENGTHS.map((l) => roundsFor(l, s.calendar.length)),
    laps: RACE_LENGTHS.map((l) => [500, 2000, 4321, 13600].map((m) => lapsFor(s, l, m))),
    stopsAt: RACE_LENGTHS.map((l) => [4, 5, 7, 8, 30].map((n) => stopsFor(s, l, n))),
    wet: Array.from({ length: 60 }, (_, i) => roundConditions({ seed: i * 999331, history: [] }, s.id, i % 9, i % 5 === 4)).map((c) => `${c.weather} ${c.timeOfDay}`),
  })),
  contents,
  rivals: [0, 1, 77, 2 ** 31 - 1, 123456789].map((seed) => ({ seed, rivals: makeRivals(seed) })),
  careers, scores: scores(), tallies: Array.from({ length: wide ? 120 : 12 }, (_, i) => tally(i)), ...saves(careers.find((c) => "save" in c)!.save as string),
}));
