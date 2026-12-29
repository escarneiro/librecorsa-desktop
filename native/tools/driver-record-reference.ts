/**
 * The player's last races and totals as the web version keeps them (race-history.ts, driver-stats.ts): sessions of
 * races, time and laps on what was kept before, good or damaged, for `tests/driver_record_test.cpp`. From the
 * repository's root:
 *
 *   npx tsx native/tools/driver-record-reference.ts > native/tests/driver_record_reference.json
 */
import { averageFinish, DRIVER_STATS_KEY, loadDriverStats, mostDriven, recordDrivingTime, recordLapDistance, recordRaceResult } from "../../src/lib/sim/driver-stats";
import { loadRaceHistory, placesGained, recordFromResults, saveRaceRecord, type RaceRecord } from "../../src/lib/sim/race-history";
import type { RaceResultEntry } from "../../src/types/f1";

const RACES_KEY = "librecorsa.raceHistory";
let seed = 20261228;
const random = () => {
  seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0;
  return seed / 4294967296;
};
const pick = <T>(of: readonly T[]) => of[Math.floor(random() * of.length)];
const cars = ["mod:a.b/c", "mod:d.e/f", "lc26", 'odd "one" é\n'];
const tracks = ["test_pad", "mod:g.h/i", "spa"];

interface Op {
  what: "time" | "lap" | "race";
  value?: number;
  car?: string;
  track?: string;
  id?: string;
  at?: number;
  closed?: boolean;
  /** Each result: [player, grid (from 1), time or null, best or null, penalty, out] */
  results?: [boolean, number, number | null, number | null, number, boolean][];
}

function sessionOf(races: string | null, stats: string | null, ops: Op[]) {
  const data = new Map<string, string>();
  if (races !== null) data.set(RACES_KEY, races);
  if (stats !== null) data.set(DRIVER_STATS_KEY, stats);
  const storage = { getItem: (k: string) => data.get(k) ?? null, setItem: (k: string, v: string) => void data.set(k, v) };
  const read = { races: JSON.stringify(loadRaceHistory(storage)), stats: JSON.stringify(loadDriverStats(storage)) };
  for (const op of ops) {
    if (op.what === "time") recordDrivingTime(op.value as number, op.car as string, op.track as string, storage);
    else if (op.what === "lap") recordLapDistance(op.value as number, storage);
    else {
      const results = (op.results ?? []).map(([isPlayer, gridPosition, finishTimeS, bestLapMs, penaltyS, dnf], i) => ({ isPlayer, position: i + 1, gridPosition, finishTimeS, bestLapMs, penaltyS, dnf })) as unknown as RaceResultEntry[];
      const record = recordFromResults(results, op.closed === true, { id: op.id as string, atMs: op.at as number, trackId: op.track as string, carId: op.car as string, kind: "ai_race" });
      if (!record) continue;
      const me = results.find((r) => r.isPlayer);
      // As useRaceHistory works it out
      const fastest = me?.bestLapMs != null ? results.every((r) => r.bestLapMs == null || r.bestLapMs >= (me.bestLapMs as number)) : false;
      saveRaceRecord(record, storage);
      recordRaceResult(record, fastest, storage);
    }
  }
  const kept = loadRaceHistory(storage);
  const totals = loadDriverStats(storage);
  return {
    before: { races, stats },
    read,
    ops,
    races: JSON.stringify(kept),
    stats: JSON.stringify(totals),
    gained: kept.map((r) => placesGained(r.grid, r.finish)),
    average: averageFinish(totals),
    car: mostDriven(totals.carS) ?? "",
    track: mostDriven(totals.trackS) ?? "",
  };
}

const race = (id: string, extra: Partial<Record<keyof RaceRecord, unknown>> = {}) => ({
  id, atMs: 1, trackId: "spa", carId: "lc26", kind: "ai_race", grid: 5, finish: 2, fieldSize: 10, bestLapMs: 90000, raceTimeS: 600.25, penaltyS: 0, final: true, ...extra,
});
const results = (n: number): Op["results"] => {
  const player = random() < 0.05 ? -1 : Math.floor(random() * n);
  const lap = 80000 + Math.floor(random() * 5);
  return Array.from({ length: n }, (_, i) => {
    const out = random() < 0.2;
    return [i === player, 1 + Math.floor(random() * n), (out && random() < 0.7) || random() < 0.1 ? null : 600 + i * random(), random() < 0.2 ? null : lap + Math.floor(random() * 3), random() < 0.2 ? 5 : 0, out];
  });
};
const session = (n: number): Op[] => {
  // The first is time: the web works its first totals out of a history that has the race of this moment already
  const ops: Op[] = [{ what: "time", value: 2, car: cars[0], track: tracks[0] }];
  let id = 0;
  for (let i = 0; i < n; i++) {
    const kind = random();
    if (kind < 0.3) ops.push({ what: "time", value: pick([0.4, 0.999, 1, 61.5, 1000 * random()]), car: pick(cars), track: pick(tracks) });
    else if (kind < 0.5) ops.push({ what: "lap", value: pick([0, -1, 5793, 5000 * random()]) });
    else {
      if (random() < 0.6) id++;
      ops.push({ what: "race", id: `r${id}`, at: 1700000000000 + i, car: pick(cars), track: pick(tracks), closed: random() < 0.5, results: results(1 + Math.floor(random() * 8)) });
    }
  }
  return ops;
};

const many = JSON.stringify(Array.from({ length: 55 }, (_, i) => race(`m${i}`, { finish: i % 7 === 0 ? null : 1 + (i % 9), raceTimeS: i % 7 === 0 ? null : 100 + i })));
const stats = (extra: object) => JSON.stringify({ version: 1, drivingS: 10.5, distanceM: 1000, races: 3, finishes: 2, wins: 1, podiums: 1, fastestLaps: 1, finishSum: 9, carS: { z: 2, a: 2, m: 1 }, trackS: { spa: 5 }, counted: [{ id: "r1", finish: 3, fastestLap: true }], ...extra });
const before: [string | null, string | null][] = [
  [null, null],
  ["{not json", "{not json"],
  ["{}", "[]"],
  [many, null],
  [many, stats({})],
  [JSON.stringify([race("a"), 3, null, race("b", { kind: "other" }), race("c", { atMs: "1" }), race("d", { fieldSize: null }), race("e", { grid: "x", finish: null, bestLapMs: true, penaltyS: "5", final: 1 }), race("f", { kind: "room_race" }), race("g", { id: 7 }), race("h", { trackId: null }), race("i", { carId: 1 }), race("j", { kind: "open_race", raceTimeS: 0, carId: "alone", trackId: "alone" })]), null],
  ["[{\"id\":\"big\",\"atMs\":1e999,\"trackId\":\"a\",\"carId\":\"b\",\"kind\":\"ai_race\",\"fieldSize\":3}]", null],
  [null, stats({ version: 2 })],
  [null, stats({ version: "1" })],
  [null, stats({ races: -3, wins: "x", finishes: null, carS: { a: -1, b: 5, c: "7", d: 0 }, trackS: 4, counted: [{ id: 1 }, null, 5, { id: "ok", finish: 2 }, { id: "low", finish: 0.5 }, { id: "yes", finish: 1, fastestLap: 1 }] })],
  [null, stats({ counted: Array.from({ length: 60 }, (_, i) => ({ id: `r${i}`, finish: 1 + (i % 5), fastestLap: i % 3 === 0 })) })],
  [null, stats({ counted: "none" })],
];
const sessions = before.flatMap(([races, kept]) => [sessionOf(races, kept, []), sessionOf(races, kept, session(30))]);
for (let i = 0; i < 20; i++) sessions.push(sessionOf(null, null, session(20 + i * 10)));
console.log(JSON.stringify({ sessions }));
