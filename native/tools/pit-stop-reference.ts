/**
 * What the web's pit lane does with a car, for tests/pit_stop_test.cpp: where a car is in the lane (`PitLaneModel`,
 * `PitLaneTracker`), the player's stops (`PitStopManager`), the way into the box (`buildPitGuidePath`), and, for a car
 * that cannot move, `ImmobileCarDetector` and `TowToPit`.
 *
 * On the Test Pad with the made-up pit lanes of tests/pit_road_reference.json, driven by made-up cars from a fixed seed.
 *
 * In a checkout of upstream's main with this folder and `native/tests` copied into it, from the repository's root:
 *   npx tsx native/tools/pit-stop-reference.ts > native/tests/pit_stop_reference.json
 * For a circuit of one's own (never commit what comes of a mod):
 *   CIRCUIT=path/to/track_data.json npx tsx native/tools/pit-stop-reference.ts > that.json
 */
import { readFileSync } from "node:fs";
import path from "node:path";
import { getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";
import { TowToPit, towPlan } from "../../src/lib/sim/car-recovery";
import { ImmobileCarDetector } from "../../src/lib/sim/immobile-car";
import { pitBoxIndex } from "../../src/lib/sim/pit/ai-pit";
import { buildPitGuidePath, pitGuideWanted } from "../../src/lib/sim/pit/pit-guide";
import { PitLaneTracker, type PitLaneSpot } from "../../src/lib/sim/pit/pit-lane";
import { pitBoxShown, PitStopManager, repairS, tyreChangeS } from "../../src/lib/sim/pit/pit-stop";
import type { ControlInputs, TireCompound } from "../../src/types/f1";

/** mulberry32 */
function random(seed: number) {
  let a = seed >>> 0;
  return () => {
    a = (a + 0x6d2b79f5) >>> 0;
    let t = a;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}
const rnd = random(20261226);
const within = (a: number, b: number) => a + rnd() * (b - a);
const pick = <T>(list: readonly T[]): T => list[Math.floor(rnd() * list.length)];
const COMPOUNDS: readonly TireCompound[] = ["soft", "medium", "hard", "intermediate", "wet"];

type Track = ReturnType<typeof getActiveTrackData>;
type Lane = NonNullable<Track["pitLane"]>;

const spotOut = (s: PitLaneSpot | null) => (s ? [s.laneM, s.offsetM, s.trackS, s.inLimitZone] : null);

/** A place beside the lane, and how the road's own projection sees it */
function place(track: Track, lane: Lane, laneM: number, offset: number) {
  const p = lane.pointAt(laneM);
  const x = p.x - p.tz * offset;
  const z = p.z + p.tx * offset;
  const pr = track.projectWorldToTrack(x, z, lane.trackSAt(laneM));
  return { x, z, s: pr.s, lateral: pr.lateralOffset, off: Math.abs(pr.lateralOffset) - pr.sample.width / 2 };
}

function lanePlaces(track: Track, lane: Lane) {
  const L = track.totalLengthM;
  const located: unknown[] = [];
  for (let i = 0; i < 300; i++) {
    const at = place(track, lane, within(-40, lane.lengthM + 40), within(-12, 12) * (rnd() < 0.3 ? 2 : 0.6));
    const off = rnd() < 0.7 ? at.off : within(-3, 6);
    const staying = rnd() < 0.5;
    const spot = lane.locate(at.x, at.z, off, staying);
    located.push([at.x, at.z, off, staying, at.s, at.lateral, spotOut(spot), spot ? lane.turnsIn(spot, off, at.s) : false, lane.onEntryRoad(at.x, at.z, at.s, at.lateral)]);
  }
  const laps: unknown[] = [];
  for (let i = 0; i < 200; i++) {
    const s = rnd() < 0.7 ? (((lane.leaveTrackS + within(-250, 250)) % L) + L) % L : within(0, L);
    const margin = pick([60, 600, 0, within(0, 100)]);
    laps.push([s, margin, lane.besideLap(s, margin), lane.toEntryM(s), lane.nearEntry(s)]);
  }
  // Cars driven along it: down the lane from the road and back, or beside it, joining late, cutting across
  const walks: unknown[] = [];
  for (let w = 0; w < 5; w++) {
    const tracker = new PitLaneTracker(lane);
    const wide = pick([0, 0, 1, 3, 6]);
    const joinsAt = rnd() < 0.5 ? -60 : within(0, lane.lengthM * 0.6);
    const steps: unknown[] = [];
    let offset = joinsAt < 0 ? 0 : within(-9, 9);
    for (let m = -30; m < lane.lengthM + 30; m += within(1, 9)) {
      const target = m > joinsAt ? Math.sin(m / 23) * wide : offset;
      offset += (target - offset) * 0.3;
      const at = place(track, lane, m, offset);
      if (rnd() < 0.004) tracker.reset();
      const anywhere = rnd() < 0.01;
      steps.push([at.x, at.z, at.off, at.s, anywhere, tracker.spot === null, spotOut(tracker.update(at.x, at.z, at.off, at.s, anywhere))]);
    }
    walks.push(steps);
  }
  return { located, laps, walks };
}

/** What a stop does in one frame, and all it says */
function stopFrame(manager: PitStopManager, dt: number, orders: unknown[], spot: PitLaneSpot | null, s: number, speed: number, hurt: number, punctures: number, pedals: [number, number]) {
  // (a stop's own order: `update`, then the controls)
  const step = manager.update({ dtS: dt, lane: spot, trackS: s, speedMs: speed, damage: hurt, punctures, canService: true });
  const t = step.telemetry;
  const inputs = { throttle: pedals[0], brake: pedals[1] } as ControlInputs;
  manager.filterInputs(inputs, speed);
  const frame = [
    dt, orders, spotOut(spot), s, speed, hurt, punctures,
    t.phase, t.limiterOn, t.limitKmh, t.overLimit, t.speedingCount, t.toBoxM, t.entryM, t.entrySide, t.boxIndex, t.serviceLeftS, t.serviceTotalS, t.repairS,
    COMPOUNDS.indexOf(t.strategy.nextCompound), t.strategy.repairDamage, t.strategy.boxRequested, t.stopsMade,
    step.speeding, step.serviced ? [COMPOUNDS.indexOf(step.serviced.compound), step.serviced.repair] : null,
    manager.controlsLocked, pitBoxShown(t, true), pitGuideWanted(t), pedals, [inputs.throttle, inputs.brake],
  ];
  return { step, frame };
}

/** At the edges of the rules, which chance seldom meets: standing just in the box and just out of it, at the speeds
 * that count as standing, and over the limit for just long enough */
function edgeStops(track: Track, lane: Lane) {
  const box = lane.boxes[pitBoxIndex(lane, 0, 1)];
  const limitFrom = lane.limitStartM;
  const spotAt = (laneM: number, offsetM: number): PitLaneSpot => ({ laneM, offsetM, trackS: lane.trackSAt(laneM), inLimitZone: laneM >= limitFrom && laneM <= lane.limitEndM });
  const run = (frames: [spot: PitLaneSpot, speed: number][]) => {
    const manager = new PitStopManager(lane, "medium");
    manager.boxIndex = pitBoxIndex(lane, 0, 1);
    const chances: number[] = [];
    const dice = Math.random;
    Math.random = () => {
      chances.push(0.5);
      return 0.5;
    };
    const out = frames.map(([spot, speed]) => stopFrame(manager, 0.02, [], spot, spot.trackS, speed, 0, 0, [0.5, 0]).frame);
    Math.random = dice;
    return { chances, frames: out };
  };
  const stands = [2.55, 2.65, -2.55, -2.65].map((along) => [along, 0]).concat([1.95, 2.05, -1.95, -2.05].map((across) => [0, across]));
  return [
    ...stands.map(([along, across]) => run([[spotAt(box.laneM + along, box.offsetM + across), 0]])),
    ...[3.45, 3.55].map((kmh) => run([[spotAt(box.laneM, box.offsetM), kmh / 3.6]])),
    ...[2.9, 3.1].map((over) => run(Array.from({ length: 30 }, () => [spotAt(limitFrom + 1, 0), (lane.limitKmh + over) / 3.6]))),
  ];
}

/** A stop's clocks and calls, with a made-up car going down the lane, and what the crew's dice gave */
function stops(track: Track, lane: Lane | null, kind: number) {
  const manager = new PitStopManager(lane, "medium");
  if (lane) manager.boxIndex = pitBoxIndex(lane, 0, 1);
  const box = manager.box;
  const L = track.totalLengthM;
  const frames: unknown[] = [];
  const chances: number[] = [];
  const dice = Math.random;
  Math.random = () => {
    const v = rnd();
    chances.push(v);
    return v;
  };
  const leave = lane?.leaveM ?? 0;
  const end = lane?.lengthM ?? 400;
  // Metres along the lane, negative before it: there the car is on the lap
  let m = -700;
  let speed = 60;
  let stopsAt = kind % 4 === 3 ? NaN : box ? box.laneM + within(-2.9, 2.9) : NaN;
  const across = within(-2.2, 2.2);
  const hurt = kind % 3 === 1 ? within(0, 0.9) : 0;
  const punctures = kind % 5 === 2 ? 1 : 0;
  const hasty = kind % 2 === 1;
  let tow: { left: number; total: number } | null = null;
  let towed = false;
  for (let i = 0; i < 700 && m < end + 60; i++) {
    const dt = pick([0.02, 0.05, 0.1, 0.1, within(0.01, 0.25)]);
    const orders: unknown[] = [];
    if (i === 5 || rnd() < 0.01) {
      const to = { nextCompound: pick(COMPOUNDS), repairDamage: rnd() < 0.7, boxRequested: i === 5 || rnd() < 0.7 };
      manager.setStrategy(to);
      orders.push(["order", COMPOUNDS.indexOf(to.nextCompound), to.repairDamage, to.boxRequested]);
    }
    if (rnd() < 0.02) {
      manager.toggleLimiter();
      orders.push(["limiter"]);
    }
    if (rnd() < 0.002) {
      const compound = pick(COMPOUNDS);
      manager.reset(compound);
      orders.push(["reset", COMPOUNDS.indexOf(compound)]);
      tow = null;
    }
    if (!towed && kind % 4 === 2 && m > -100) {
      towed = true;
      tow = { left: 6, total: 6 };
      if (box) m = box.laneM;
    }
    if (tow) {
      tow.left = Math.max(0, tow.left - dt);
      if (tow.left > 0) {
        manager.holdForTow(tow.left, tow.total);
        orders.push(["tow", tow.left, tow.total]);
      } else {
        manager.endTow();
        orders.push(["endTow"]);
        tow = null;
      }
    }
    const inLane = lane !== null && m > leave && m < (lane.rejoinM ?? 0);
    const laneM = m;
    const offset = box && Math.abs(m - box.laneM) < 15 ? box.offsetM + across : 0;
    const spot: PitLaneSpot | null =
      inLane && lane ? { laneM, offsetM: offset, trackS: lane.trackSAt(laneM), inLimitZone: laneM >= lane.limitStartM && laneM <= lane.limitEndM } : null;
    const s = lane ? (m < 0 ? (((lane.trackSAt(0) + m) % L) + L) % L : lane.trackSAt(Math.min(m, end))) : ((m % L) + L) % L;
    const pedals: [number, number] = [rnd(), rnd() < 0.7 ? 0 : rnd()];
    const { step, frame } = stopFrame(manager, dt, orders, spot, s, speed, hurt, punctures, pedals);
    const t = step.telemetry;
    frames.push(frame);
    const limit = t.limitKmh / 3.6;
    const wanted = tow || manager.controlsLocked ? 0 : m < leave ? 55 : hasty ? limit * 1.15 : limit;
    const room = Number.isNaN(stopsAt) ? Infinity : stopsAt - m;
    if (step.serviced || room < -3 || (rnd() < 0.002 && speed === 0)) stopsAt = NaN;
    speed = tow ? 0 : room < 0.3 && room > -3 && !step.serviced ? 0 : Math.max(room < 25 && room > 0 ? 1 : 0, Math.min(wanted, Math.sqrt(2 * 8 * Math.max(0.2, room)), speed + 9 * dt));
    m += speed * dt;
    if (!tow && !manager.controlsLocked && speed === 0 && step.telemetry.phase !== "servicing" && rnd() < 0.05) stopsAt = NaN;
  }
  Math.random = dice;
  return { chances, frames };
}

const LINES = ["f1", "gt3", "road"] as const;

function guides(track: Track, lane: Lane) {
  const mid = pitBoxIndex(lane, 0, 1);
  return LINES.flatMap((line) =>
    [...new Set(line === "gt3" ? [0, mid, lane.boxes.length - 1] : [mid])].map((box) => {
      const path = buildPitGuidePath(track, lane, lane.boxes[box], line);
      return { line, box, join: path?.joinIndex, intoBox: path?.intoBoxIndex, points: path?.points.flatMap((p) => [p.x, p.y, p.z]) };
    })
  );
}

function circuit(track: Track) {
  const lane = track.pitLane;
  if (!lane) throw new Error("no pit lane");
  return { player: pitBoxIndex(lane, 0, 1), ...lanePlaces(track, lane), guides: guides(track, lane) };
}

/** Pedals held for a while each, as a driver's are */
function held(make: () => number) {
  let left = 0;
  let value = 0;
  return (dt: number) => {
    left -= dt;
    if (left <= 0) {
      left = within(0.2, 6);
      value = make();
    }
    return value;
  };
}

/** Trying for 3 s, a breath, and trying again for 1.5 s: stuck, if the breath was short enough */
function breaths() {
  return [1.9, 1.98, 2.02, 2.1].flatMap((breath) => {
    const watch = new ImmobileCarDetector();
    // (one not to be watched: a new start)
    const steps: [number, number][] = [[1, -1], [150, 1], [Math.round(breath / 0.02), 0], [75, 1]];
    return steps.flatMap(([times, throttle]) =>
      Array.from({ length: times }, () => {
        const found = watch.update({ dtS: 0.02, eligible: throttle >= 0, speedKmh: 0, throttle, brake: 0, handbrake: 0, clutch: 0, gear: 1, engineStalled: false, terminal: false, fuelEmpty: false, offTrack: false });
        return [0.02, throttle >= 0, 0, throttle, 0, 0, 0, 1, false, false, found ? [found.cause, found.actions] : null, false];
      })
    );
  });
}

function immobile() {
  const watch = new ImmobileCarDetector();
  const kmh = held(() => pick([0, 0, 0, 1, -2, 2.99, 3, 4, -4.5, 5, 30, -20]));
  const throttle = held(() => pick([0, 0.29, 0.3, 1, 1, 1]));
  const brake = held(() => pick([0, 0, 0, 0, 0.09, 0.1, 1]));
  const handbrake = held(() => pick([0, 0, 0, 0, 0.09, 0.1]));
  const clutch = held(() => pick([0, 0, 0, 0.49, 0.5]));
  const gear = held(() => pick([1, 1, 2, -1, 0]));
  const stalled = held(() => pick([0, 0, 0, 1]));
  const off = held(() => pick([0, 1, 1]));
  const dry = held(() => pick([0, 0, 0, 0, 0, 1]));
  const watched = held(() => (rnd() < 0.93 ? 1 : 0));
  const frames: unknown[] = [];
  for (let i = 0; i < 5000; i++) {
    const dtS = pick([0.02, 0.05, 0.1, 0.25]);
    const f = {
      dtS, eligible: watched(dtS) === 1, speedKmh: kmh(dtS), throttle: throttle(dtS), brake: brake(dtS), handbrake: handbrake(dtS), clutch: clutch(dtS),
      gear: gear(dtS), engineStalled: stalled(dtS) === 1, terminal: false, fuelEmpty: dry(dtS) === 1, offTrack: off(dtS) === 1,
    };
    const found = watch.update(f);
    frames.push([f.dtS, f.eligible, f.speedKmh, f.throttle, f.brake, f.handbrake, f.clutch, f.gear, f.engineStalled, f.offTrack, found ? [found.cause, found.actions] : null, f.fuelEmpty]);
  }
  return frames;
}

function tows() {
  const tow = new TowToPit();
  const offered = held(() => (rnd() < 0.8 ? 1 : 0));
  const key = held(() => (rnd() < 0.5 ? 1 : 0));
  const frames: unknown[] = [];
  for (let i = 0; i < 2500; i++) {
    const dtS = pick([0.02, 0.05, 0.1, 0.25]);
    const repair = rnd() < 0.5 ? 0 : within(0, 14);
    const asked = rnd() < 0.004;
    const cancelled = rnd() < 0.002;
    if (cancelled) tow.cancel();
    const timeS = towPlan({ sM: 100, boxS: 50, lapLengthM: 5000, repairS: repair, countsForward: false }).timeS;
    // (shorter, so that more of them end)
    const takes = timeS / 5;
    const f = { dtS, offered: offered(dtS) === 1, held: key(dtS) === 1, asked, timeS: takes };
    const step = tow.update(f);
    frames.push([f.dtS, f.offered, f.held, f.asked, repair, timeS, cancelled, step.started, step.done, step.hold, step.towing ? [step.towing.leftS, step.towing.totalS] : null]);
  }
  return frames;
}

if (process.env.CIRCUIT) {
  const file = path.resolve(process.env.CIRCUIT);
  setActiveTrack("own", JSON.parse(readFileSync(file, "utf8")) as RawTrackJson);
  const track = getActiveTrackData(1200);
  process.stdout.write(`${JSON.stringify({ circuits: [{ circuitFile: file, ...circuit(track), stops: [0, 1, 2].map((k) => stops(track, track.pitLane ?? null, k)) }] })}\n`);
} else {
  const base = JSON.parse(readFileSync("test-content/tracks/test_pad/track_data.json", "utf8")) as RawTrackJson;
  const made = JSON.parse(readFileSync("native/tests/pit_road_reference.json", "utf8")) as { circuits: { pitLane: unknown; mesh: unknown; pitboxes?: number }[] };
  const lanes = made.circuits.slice(0, 6).map((c, k) => {
    // One with a limit of its own
    const pitLane = k === 1 ? { ...(c.pitLane as object), limitKmh: 80 } : c.pitLane;
    return { ...c, pitLane };
  });
  const make = (c: (typeof lanes)[number], name: string, of: (track: Track) => object[]) => {
    const raw = JSON.parse(JSON.stringify(base));
    raw.pitLane = c.pitLane;
    raw.metadata.mesh = c.mesh;
    if (c.pitboxes !== undefined) raw.metadata.pitboxes = c.pitboxes;
    setActiveTrack(name, raw);
    const track = getActiveTrackData(1200);
    return { pitLane: raw.pitLane, mesh: c.mesh, ...(c.pitboxes !== undefined ? { pitboxes: c.pitboxes } : {}), ...circuit(track), stops: of(track) };
  };
  const circuits = lanes.map((c, k) => make(c, `pit_${k}`, (track) => [2 * k, 2 * k + 1].map((n) => stops(track, track.pitLane ?? null, n))));
  const chances: unknown[] = [];
  for (let i = 0; i < 200; i++) {
    const [a, b] = [rnd(), rnd()];
    let n = 0;
    chances.push([a, b, tyreChangeS(() => (n++ === 0 ? a : b))]);
  }
  const repairs: unknown[] = [];
  for (let i = 0; i < 200; i++) {
    const damage = pick([0, 0.0299, 0.03, 1, rnd()]);
    const punctures = pick([0, 0, 1, 4]);
    repairs.push([damage, punctures, repairS(damage, punctures)]);
  }
  const moves = [...immobile(), ...breaths()];
  const towed = tows();
  // Made last, so that chance gives the others what it gave them: the edges, on a lane that starts off the road and
  // whose limit starts late
  const { centerline, boxes } = lanes[0].pitLane as { centerline: unknown[]; boxes: unknown[] };
  const extra = [make({ ...lanes[0], pitLane: { v: 2, leaveM: 0, rejoinM: 358, limitStartM: 130, centerline: centerline.slice(13), boxes } }, "pit_edges", (track) => edgeStops(track, track.pitLane!))];
  process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/pit-stop-reference.ts", circuits: [...circuits, ...extra], chances, repairs, immobile: moves, tows: towed })}\n`);
}
