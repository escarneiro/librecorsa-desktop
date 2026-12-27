/**
 * What the web's computer drivers do in the pit lane, for tests/pit_run_test.cpp: their way down it (`AiPitRun`), when
 * they mean to stop (`plannedStopLaps`, `ownStopWanted`), whose box is whose (`pitBoxIndex`), and which tyres they call
 * for as the weather changes (`AiWeatherTyres`).
 *
 * On the Test Pad with the made-up pit lanes of tests/pit_road_reference.json, all from a fixed seed.
 *
 * In a checkout of upstream's main with this folder and `native/tests` copied into it, from the repository's root:
 *   npx tsx native/tools/pit-run-reference.ts > native/tests/pit_run_reference.json
 */
import { readFileSync } from "node:fs";
import { getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";
import { AiPitRun, lanePassesLine, ownStopWanted, pitBoxIndex, plannedStopLaps } from "../../src/lib/sim/pit/ai-pit";
import { AiWeatherTyres } from "../../src/lib/sim/pit/ai-weather-tyres";
import { seededRng } from "../../src/lib/sim/ai-tuning";
import type { TireCompound } from "../../src/types/f1";

const rnd = seededRng(20261227);
const within = (a: number, b: number) => a + rnd() * (b - a);
const pick = <T>(list: readonly T[]): T => list[Math.floor(rnd() * list.length)];
const COMPOUNDS: readonly TireCompound[] = ["soft", "medium", "hard", "intermediate", "wet"];
const PHASES = ["in", "service", "out"];
/** Every so many steps of a run are written down */
const EVERY = 61;

type Lane = NonNullable<ReturnType<typeof getActiveTrackData>["pitLane"]>;

function run(lane: Lane, k: number) {
  const boxed = k % 5 === 4 ? null : pick(lane.boxes);
  // Some boxes lie far from the lane
  const offsetM = k >= 10 ? pick([-14, 12.5]) : undefined;
  const box = boxed && offsetM !== undefined ? { ...boxed, offsetM } : boxed;
  const at = lane.pointAt(within(0, lane.leaveM + 30));
  const aside = within(-9, 9);
  const start = { x: at.x - at.tz * aside, z: at.z + at.tx * aside, speedMs: pick([within(5, 25), within(25, 80)]) };
  const seed = Math.floor(within(1, 1e6));
  const repairS = pick([0, 0, within(1, 14)]);
  const car = new AiPitRun(lane, box, start, { compound: "soft", repairS }, seededRng(seed));
  const dt = pick([1 / 60, 1 / 100, 1 / 500, 0.05]);
  // Others come by: from, to (of the steps out of the box)
  const busy = pick([[0, 0], [0, 300], [0, 1e9], [200, 900]]);
  const steps: number[][] = [];
  let out = 0;
  for (let i = 0; i < 60000; i++) {
    const clear = out < busy[0] || out >= busy[1];
    if (car.phase === "out") out++;
    const r = car.step(dt, clear);
    if (i % EVERY === 0 || r.serviced || r.release)
      steps.push([i, r.pose.x, r.pose.z, r.pose.yawRad, r.pose.speedMs, r.pose.laneM, r.pose.offsetM, PHASES.indexOf(car.phase), car.serviceLeftS, Number(r.serviced), Number(r.release)]);
    if (r.release) return { box: boxed ? lane.boxes.indexOf(boxed) : null, ...(offsetM !== undefined ? { offset: offsetM } : {}), ...start, seed, repairS, dt, busy, steps };
  }
  throw new Error("a run that doesn't end");
}

/** A race of six cars whose road gets wet and dry again, with stops as they fall due */
function calls(seed: number) {
  const tyres = new AiWeatherTyres();
  tyres.reset(seed);
  const cars = Array.from({ length: 6 }, (_, i) => ({ id: ["KIG", "MUS", "NYA", "RUB", "HUY", "GIS"][i], compound: pick(COMPOUNDS.slice(0, 3)), laps: 0, wants: false }));
  const steps: unknown[] = [];
  let water = 0;
  let toward = 0;
  let now = 0;
  for (let i = 0; i < 900; i++) {
    now += within(0.2, 1.5);
    if (rnd() < 0.02) toward = pick([0, 0, 0.12, 0.17, 0.3, 0.9, 1.2, 2]);
    water += (toward - water) * 0.05;
    const said = cars.map((c, rank) => {
      if (rnd() < 0.015) c.laps++;
      const car = { id: c.id, compound: c.compound, rank, lapsDone: c.laps, lapsLeft: Math.max(1, 24 - c.laps), racing: rnd() < 0.97 };
      const call = tyres.update(now, water, car);
      const forStop = tyres.stopCompound(c.id, c.compound);
      if (call.due) c.wants = true;
      const last = rnd() < 0.05;
      const open = tyres.entryOpen(c.id, now, last);
      let went = 0;
      if (c.wants && rnd() < 0.2) {
        if (open) {
          tyres.noteEntry(c.id, now);
          c.compound = forStop ?? pick(COMPOUNDS.slice(0, 3));
          tyres.noteStop(c.id, now, c.laps, c.compound);
          c.wants = false;
          went = 2;
        } else {
          tyres.turnedAway(c.id, now);
          went = 1;
        }
      }
      return [COMPOUNDS.indexOf(car.compound), car.lapsDone, car.lapsLeft, Number(car.racing), Number(last), COMPOUNDS.indexOf(call.compound), Number(call.change), Number(call.due), forStop ? COMPOUNDS.indexOf(forStop) : -1, Number(open), went, COMPOUNDS.indexOf(c.compound)];
    });
    steps.push([now, water, said]);
  }
  return { seed, codes: cars.map((c) => c.id), steps };
}

const base = JSON.parse(readFileSync("test-content/tracks/test_pad/track_data.json", "utf8"));
const made = JSON.parse(readFileSync("native/tests/pit_road_reference.json", "utf8")) as { circuits: { pitLane: unknown; mesh: unknown; pitboxes?: number }[] };
const circuits = made.circuits.slice(0, 6).map((c, k) => {
  const raw = structuredClone(base);
  raw.pitLane = c.pitLane;
  raw.metadata.mesh = c.mesh;
  if (c.pitboxes !== undefined) raw.metadata.pitboxes = c.pitboxes;
  setActiveTrack(`pit_${k}`, raw as RawTrackJson);
  const track = getActiveTrackData(1200);
  const lane = track.pitLane!;
  const near = Array.from({ length: 60 }, () => {
    const p = lane.pointAt(within(-20, lane.lengthM + 20));
    const [x, z, most] = [p.x + within(-15, 15), p.z + within(-15, 15), pick([lane.leaveM + 60, within(1, lane.lengthM)])];
    const at = lane.nearestLaneM(x, z, most);
    return [x, z, most, at.laneM, at.offsetM];
  });
  const before = [0, 35, 400].map((m) => [m, lane.entryTrackS(m)]);
  const boxes = [1, 2, 3, 6, 12, 40].flatMap((cars) => Array.from({ length: cars }, (_, slot) => [slot, cars, pitBoxIndex(lane, slot, cars)]));
  return { pitLane: c.pitLane, mesh: c.mesh, ...(c.pitboxes !== undefined ? { pitboxes: c.pitboxes } : {}), near, before, passesLine: lanePassesLine(lane), boxes, runs: Array.from({ length: 12 }, (_, i) => run(lane, i)) };
});
const plans = Array.from({ length: 400 }, () => {
  const [laps, stops, seed] = [Math.floor(within(1, 52)), Math.floor(within(0, 4)), Math.floor(within(1, 1e6))];
  return [laps, stops, seed, plannedStopLaps(laps, stops, seededRng(seed))];
});
const own = Array.from({ length: 300 }, () => {
  const [wear, damage, left, on] = [pick([1, 0.999, within(0, 2)]), pick([0.35, 0.3499, within(0, 1)]), Math.floor(within(0, 6)), rnd() < 0.8];
  return [wear, damage, left, on, ownStopWanted(wear, damage, left, on)];
});
process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/pit-run-reference.ts", circuits, plans, own, races: [11, 12, 13, 14].map(calls) })}\n`);
