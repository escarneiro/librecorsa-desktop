/**
 * What the web version's race control makes of made-up driving, for tests/track_limits_test.cpp and
 * tests/race_incidents_test.cpp: off the track, short cuts, barriers, places taken; and contacts between cars. From
 * the repository's root of an upstream that has the rules of December 2026 (`bac648e5e`):
 *
 *   npx tsx native/tools/track-limits-reference.ts > native/tests/track_limits_reference.json
 */
import type { FieldIncident } from "../../src/lib/sim/ai-opponents";
import { stretchTimeS } from "../../src/lib/sim/course-limits";
import { RaceIncidents } from "../../src/lib/sim/race-incidents";
import { resolveRaceRules } from "../../src/lib/sim/race-rules";
import { finalCornerZoneStartS, LEGACY_TRACK_LIMITS, TrackLimitsMonitor, weightedCutPoints } from "../../src/lib/sim/track-limits";

// mulberry32
let seed = 20261227;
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

const points = Array.from({ length: 2500 }, (_, n) => {
  // The last ones about where the rules change
  const near = n >= 1500;
  const c = near ? {
    gainS: round(within(-0.16, 0.04), 3),
    shortcutM: round(within(1, 9), 3),
    offThrottleAvg: round(within(0.4, 0.55), 3),
    brakingZone: chance(0.4),
    speedGainMs: round(within(1, 2), 3),
    curvatureRad: round(within(0.3, 0.42), 3),
  } : {
    gainS: chance(0.15) ? null : round(within(-1, chance(0.2) ? 4 : 1), 3),
    shortcutM: chance(0.4) ? round(within(0, 2), 3) : round(within(0, 60), 3),
    offThrottleAvg: round(within(-0.1, 1.1), 3),
    brakingZone: chance(0.4),
    speedGainMs: round(within(-4, 6), 3),
    curvatureRad: round(within(0, 0.8), 3),
  };
  return { ...c, points: weightedCutPoints(c) };
});

const corners = Array.from({ length: 200 }, () => {
  const length = round(within(400, 9000), 1);
  const turns = Array.from({ length: Math.floor(within(0, 6)) }, () => round(within(-50, length + 100), 1));
  const climb = chance(0.1);
  const from = finalCornerZoneStartS(length, turns.map((sApprox) => ({ sApprox })), { pointToPoint: climb });
  return { length, turns, climb, from: Number.isFinite(from) ? from : null };
});

/**
 * A drive in pieces, each of some even steps: `steps`, `dt` (s), `speed` (m/s), `jump` (m along the lap, as the
 * piece begins), `way` (the car's own way over the lap's), `off`, `throttle`, `brake`, `lateral`, `curvature`,
 * `half` (m), `behind` and `slower` (s behind the best lap, and how much more each second), `place`, `wall` (touches
 * a barrier in every so many steps, 0 for never), `judged`, `touched` (another car touches it in that step, -1 for never),
 * `others` (the leader first: each one's number, what is wrong with it and its speed, or null where nobody knows them)
 */
interface Piece {
  steps: number;
  dt: number;
  speed: number;
  jump: number;
  way: number;
  off: boolean;
  throttle: number;
  brake: number;
  lateral: number;
  curvature: number;
  half: number;
  behind: number | null;
  slower: number;
  place: number | null;
  wall: number;
  judged: boolean;
  touched: number;
  others: [number, number, number | null][] | null;
}
/** What is wrong with a rival, as bits */
const WRONG = ["inPit", "retired", "dq", "offTrack", "hazard"] as const;

/** @param rough one short cut after another, and places taken by them, up to a disqualification */
function drive(race: boolean, rough: boolean): Piece[] {
  const timed = chance(0.6);
  let place = 1 + Math.floor(within(0, 8)) + (rough ? 9 : 0);
  let behind = round(within(-0.5, 0.5), 3);
  const pieces: Piece[] = [];
  const wrong = (): number => (chance(0.3) ? 1 << Math.floor(within(0, WRONG.length)) : 0);
  const pace = () => (chance(0.1) ? null : round(chance(0.15) ? within(-12, 12) : within(12, 70), 2));
  const others: Piece["others"] = race && chance(0.75) ? Array.from({ length: 24 }, (_, id) => [id, wrong(), pace()]) : null;
  const count = rough ? 70 : 10 + Math.floor(within(0, 16));
  const wild = chance(0.4) ? 1 : 0.35;
  let curvature = 0;
  let throttle = 1;
  let brake = 0;
  let speed = 40;
  while (pieces.length < count) {
    const off = pieces.length > 0 && !pieces[pieces.length - 1].off ? chance(rough ? 0.95 : 0.6) : chance(rough ? 0 : 0.08);
    if (chance(0.5)) curvature = chance(0.3) ? 0 : round(within(-0.012, 0.012), 5);
    if (chance(0.6)) throttle = chance(0.5) ? pick([0, 0.2, 0.5, 0.8, 1]) : round(within(0.2, 0.75), 3);
    if (chance(0.5)) brake = chance(0.7) ? pick([0, 0, 0, 0.1, 0.3, 0.7]) : round(pick([within(0.13, 0.18), within(0.45, 0.6)]), 3);
    if (chance(0.6)) speed = round(chance(0.2) ? within(16, 21) : within(8, 70), 2);
    if (rough ? off && chance(0.12) : chance(0.25)) place = Math.max(1, place + pick(rough ? [-2, -1, -1] : [-2, -1, -1, 1, 1, 2]));
    const seconds = rough ? (off ? within(0.2, 1.1) : within(3, 20)) : off ? within(0.05, chance(0.3) ? 6 : 1.6) : within(0.05, chance(0.5) ? 8 : 2.5);
    if (others) {
      // Some come to grief or get going again, two change places, one is gone
      for (const it of others) {
        if (chance(0.12)) it[1] = wrong();
        if (chance(0.12)) it[2] = pace();
      }
      for (let n = pick([0, 0, 1, 3]); n > 0; n--) {
        const i = Math.max(0, Math.min(others.length - 2, place - 2 + Math.floor(within(-1, 2))));
        others.splice(i, 2, others[i + 1], others[i]);
      }
      if (others.length > 20 && chance(0.03)) others.splice(Math.floor(within(0, others.length)), 1);
    }
    const dt = pick([1 / 60, 1 / 60, 1 / 120, 0.02]);
    const steps = Math.max(1, Math.round(seconds / dt));
    const slower = chance(0.4) ? 0 : round(within(-0.5, 0.5) * wild, 3);
    if (rough) throttle = pick([0.5, 0.8, 1, 1]);
    pieces.push({
      steps,
      dt,
      speed,
      jump: chance(rough ? 0 : 0.04) ? round(within(-300, 900), 1) : 0,
      way: off && chance(0.5) ? round(within(rough ? 0.75 : 0.6, 1.02), 3) : 1,
      off,
      throttle,
      brake,
      lateral: round(within(-9, 9), 2),
      curvature,
      half: pick([4, 5.5, 7]),
      behind: timed && !chance(0.03) ? round(behind, 3) : null,
      slower,
      place: race ? place : null,
      wall: chance(rough ? 0.02 : 0.1) ? pick([1, 3, 40, 300]) : 0,
      judged: !chance(0.06),
      touched: race && chance(rough ? 0.1 : 0.25) ? Math.floor(within(0, steps)) : -1,
      others: others && others.map((it) => [...it]),
    });
    behind += slower * steps * dt;
    if (chance(0.15)) behind += within(-1.2, 1.2) * wild;
    // Much gained at once, hardly on the throttle
    if (off && timed && chance(0.06)) behind -= within(1.7, 2.4);
  }
  return pieces;
}

const LENGTH = 1500;
const speeds = Array.from({ length: 300 }, (_, i) => Math.fround(30 + 25 * Math.sin((i / 300) * 6 * Math.PI)));
const stretches = Array.from({ length: 300 }, () => {
  const from = round(within(-200, 1800), 2);
  const to = round(within(-200, 1800), 2);
  return { from, to, seconds: stretchTimeS(speeds, LENGTH, from, to) };
});

/** @param goesBack after some of the pieces the car is put back to an earlier moment: `backs` */
const driven = (goesBack: boolean, classic = false) => (_: unknown, n: number) => {
  const race = n % 4 !== 0;
  const preset = pick(["open_wheel", "endurance_sprint"] as const);
  const limits = race && chance(0.12) ? "off" : "auto";
  const resolved = resolveRaceRules("gt3", { rulePreset: preset, trackLimits: limits });
  const wallRule = pick(["lap", "lap", "lap", "run", null] as const);
  const cornerFrom = pick([1000, 1200, 1400]);
  const compared = chance(0.7);
  const pieces = drive(race, race && n % 8 === 3);
  const monitor = new TrackLimitsMonitor();
  if (race && classic && limits !== "off") monitor.reset("race", LEGACY_TRACK_LIMITS);
  else if (race) monitor.reset("race", { scoring: resolved.trackLimits, pointsAllowed: resolved.pointsAllowed });
  else monitor.reset("practice");
  let s = round(within(0, LENGTH), 1);
  const start = s;
  let x = 0;
  let wall = 0;
  let lap = 1;
  let lapTimeMs = 0;
  let clock = 0;
  let step = 0;
  const events: unknown[] = [];
  const readings: unknown[] = [];
  let shown = "";
  /** After which piece, by how many seconds, over the line, and to past the last corner */
  const backs: [number, number, boolean, boolean][] = [];
  for (const [piece, p] of pieces.entries()) {
    s += p.jump;
    if (s < 0) s += LENGTH;
    let behind = p.behind;
    for (let i = 0; i < p.steps; i++) {
      const moved = p.speed * p.dt;
      s += moved;
      x += moved * p.way;
      clock += p.dt;
      lapTimeMs += p.dt * 1000;
      if (s >= LENGTH) {
        s -= LENGTH;
        lap++;
        lapTimeMs = 0;
      }
      if (p.wall > 0 && i % p.wall === 0) wall += p.dt;
      if (behind !== null) behind += p.slower * p.dt;
      const event = monitor.update({
        nowMs: clock * 1000,
        dtS: p.dt,
        lapCount: lap,
        lapTimeMs,
        finalCornerZone: s >= cornerFrom,
        distM: s,
        lapLengthM: LENGTH,
        stretchRefS: compared ? (from, to) => stretchTimeS(speeds, LENGTH, from, to) : undefined,
        offTrack: p.off,
        throttle: p.throttle,
        brake: p.brake,
        lateralM: p.lateral,
        curvature: p.curvature,
        deltaS: behind,
        racePosition: p.place ?? undefined,
        competitors: p.others?.map(([id, bits, speed], n) => ({ id: String(id), position: n + (n + 1 >= p.place! ? 2 : 1), ...Object.fromEntries(WRONG.map((key, bit) => [key, (bits & (1 << bit)) !== 0])), speedMs: speed ?? undefined })),
        carContact: i === p.touched,
        active: p.judged,
        speedMs: p.speed,
        posX: x,
        posZ: 0,
        halfWidthM: p.half,
        wallContactS: wall,
        wallRule: wallRule ?? undefined,
      });
      if (event) events.push([step, event.kind, event.lap]);
      const now = monitor.snapshot(clock * 1000);
      // Where anything but a bar changes, and now and then with the bars
      const { pending } = now;
      const key = JSON.stringify([now.warnings, now.totalStrikes, now.penaltyS, pending && [pending.stage, pending.gainS, pending.giveBackPosition], now.message]);
      if (key !== shown || (pending?.stage === "give_back" && step % 50 === 0)) {
        shown = key;
        readings.push([
          step,
          now.warnings,
          now.strikesPerPenalty,
          now.ladder?.scoring === "weighted_pts",
          now.totalStrikes,
          now.penaltyS,
          pending && [pending.stage, pending.gainS, pending.giveBackPosition, pending.progress, pending.remainingS],
          now.message && [now.message.kind, now.message.text, now.message.detail ?? ""],
          monitor.judging,
          monitor.disqualified,
        ]);
      }
      step++;
    }
    if (goesBack && chance(0.3)) {
      const by = chance(0.1) ? 1000 : round(chance(0.5) ? within(0, 2) : within(0, 25), 3);
      const crossedLine = lap > 1 && chance(0.3);
      const inLastSector = chance(0.3);
      backs.push([piece, by, crossedLine, inLastSector]);
      if (crossedLine) lap--;
      s = round(inLastSector ? within(cornerFrom, LENGTH - 1) : within(0, cornerFrom - 1), 1);
      clock = Math.max(0, clock - by);
      monitor.noteFlashback(clock * 1000, by, { crossedLine, inLastSector });
      // A fault of the web's, mended here: a strike for riding a wall in the last frame before this would be charged again
      (monitor as unknown as { wallRestrike: boolean }).wallRestrike = false;
      backs[backs.length - 1].push(s as never);
    }
  }
  return {
    race,
    preset,
    limits,
    wallRule,
    cornerFrom,
    compared,
    start,
    // As lists, in the order above
    pieces: pieces.map((p) => Object.values(p)),
    events,
    readings,
    ...(goesBack ? { backs } : {}),
  };
};
const drives = Array.from({ length: 260 }, driven(false));

/** Races of made-up incidents between six cars, the last one the player's */
const CARS = ["AAA", "BBB", "CCC", "DDD", "EEE", "YOU"];
const PLAYER = 5;
const races = Array.from({ length: 90 }, () => {
  const control = new RaceIncidents("YOU");
  let now = 0;
  const steps: unknown[] = [];
  const count = 40 + Math.floor(within(0, 80));
  const last = new Map<string, unknown>();
  const out = new Set<number>();
  for (let i = 0; i < count; i++) {
    now += pick([1 / 60, 0.1, 0.5, 1.1, 2.5]);
    const happened: unknown[] = [];
    const incidents: FieldIncident[] = [];
    for (let k = pick([0, 0, 1, 1, 2, 3]); k > 0; k--) {
      const car = chance(0.3) ? PLAYER : Math.floor(within(0, 6));
      const other = (car + 1 + Math.floor(within(0, 5))) % 6;
      const isPlayer = car === PLAYER;
      const kind = pick(["contact", "contact", "contact", "damage", "spin", "retired"]);
      if (kind === "contact") {
        // Often near each other and to and fro across the road
        const c = {
          impactMs: round(within(0.5, 7), 3),
          dsM: round(within(0, 5.2), 3),
          aLatM: round(within(-3, 3), 3),
          bLatM: 0,
          aLatSpeedMs: round(within(-2.5, 2.5), 3),
          bLatSpeedMs: round(within(-2.5, 2.5), 3),
        };
        c.bLatM = round(c.aLatM + within(-2.4, 2.4), 3);
        incidents.push({ kind, a: CARS[car], b: CARS[other], aIsPlayer: isPlayer, bIsPlayer: other === PLAYER, ...c, aBraking: false, bBraking: false, s: 0 });
        happened.push([kind, car, other, c.impactMs, c.dsM, c.aLatM, c.bLatM, c.aLatSpeedMs, c.bLatSpeedMs]);
      } else if (kind === "damage") {
        const severity = round(within(0, 0.4), 3);
        incidents.push({ kind, code: CARS[car], isPlayer, report: { severity } as never, source: "car" });
        happened.push([kind, car, severity]);
      } else if (kind === "spin") {
        incidents.push({ kind, code: CARS[car], isPlayer, s: 0 });
        happened.push([kind, car]);
      } else if (!out.has(car) && chance(0.4)) {
        out.add(car);
        incidents.push({ kind: "retired", code: CARS[car], isPlayer, s: 0 });
        happened.push(["out", car]);
      }
    }
    control.update(now, incidents, false);
    if (chance(0.02)) {
      const seconds = pick([5, 10]);
      control.penalise(now, "YOU", seconds, "jump_start", seconds === 5 ? "Jump start" : "Jump start · well off the grid spot", true);
      happened.push(["jump", PLAYER, seconds]);
    }
    if (chance(0.01)) {
      control.penalise(now, "YOU", 5, "pit_speeding", "Pit lane speeding (over 60 km/h)", true);
      happened.push(["pits", PLAYER, 5]);
    }
    const all = {
      calls: control.live(now).map(({ kind, text, detail }) => [kind, text, detail ?? ""]),
      penalties: CARS.map((c) => control.penaltyOf(c)),
      cautions: CARS.map((c) => control.cautionOf(c, now)),
    };
    const changed = Object.fromEntries(Object.entries(all).filter(([key, value]) => JSON.stringify(value) !== last.get(key)));
    for (const [key, value] of Object.entries(all)) last.set(key, JSON.stringify(value));
    steps.push({ now, happened, ...changed });
  }
  return steps;
});

const back = Array.from({ length: 200 }, driven(true));
/** A room's races, whose rules are the older ones */
const classic = Array.from({ length: 200 }, driven(true, true));
process.stdout.write(JSON.stringify({ points, corners, speeds, stretches, drives, races, back, classic }) + "\n");
