/**
 * The energy rules of 2026 by upstream's own code, on made-up circuits: what a lap may charge and where the motor
 * gives less (`f1-energy-circuits.ts`), the straights (`straight-mode-zones.ts`), how far the next braking zone is,
 * the overtake mode (`overtaking-rules.ts`) and what a computer driver does with its battery (`ai-racecraft.ts`).
 *
 *   npx tsx native/tools/energy-reference.ts > native/tests/energy_reference.json
 */
import { getActiveTrackData, RWANDA_DRS_ZONES, setActiveTrack, type RawTrackJson } from "../../src/lib/track-data";
import { chooseAiErsIntent, type AiErsIntent } from "../../src/lib/sim/ai-racecraft";
import { f1EnergyCircuit } from "../../src/lib/sim/f1-energy-circuits";
import { createLc26Sim } from "../../src/lib/sim/f12026-car/Lc26Sim";
import { OvertakeGrant } from "../../src/lib/sim/overtaking-rules";
import { straightModeWindows } from "../../src/lib/sim/straight-mode-zones";
import { mulberry32 } from "../../src/lib/audio/ui-sound";

const dice = mulberry32(26);
const between = (a: number, b: number) => a + dice() * (b - a);
const pick = <T>(from: readonly T[]): T => from[Math.floor(dice() * from.length)];
const short = (x: number, places = 3) => Number(x.toFixed(places));

/** A round lap, or one with so many straight sides, with bends of every size put on it */
function madeUp(id: string, length: number) {
  const n = 120;
  const waves = Array.from({ length: 1 + Math.floor(dice() * 7) }, () => [1 + Math.floor(dice() * 14), between(0, 6.28), between(0, 0.13)]);
  const sidesOf = pick([0, 3, 4, 5, 7]);
  const bends = sidesOf ? 0.15 : 1;
  const turn = (Math.PI * 2) / sidesOf;
  const radius = (a: number) => (sidesOf ? Math.cos(turn / 2) / Math.cos((a % turn) - turn / 2) : 1) + bends * waves.reduce((sum, [times, from, size]) => sum + (size / Math.sqrt(times)) * Math.sin(a * times + from), 0);
  const round = Array.from({ length: n }, (_, i) => {
    const a = (i / n) * Math.PI * 2;
    return [Math.cos(a) * radius(a), Math.sin(a) * radius(a)];
  });
  const sides = round.map((p, i) => Math.hypot(round[(i + 1) % n][0] - p[0], round[(i + 1) % n][1] - p[1]));
  const scale = length / sides.reduce((a, b) => a + b, 0);
  let s = 0;
  const points = round.map(([x, z], i) => {
    const point = [short(s), short(x * scale), short(z * scale)];
    s += sides[i] * scale;
    return point;
  });
  const zones = Array.from({ length: Math.floor(dice() * 4) }, (_, k) => {
    const detection = pick([between(0, 1), 0.5, 0.95]);
    return { id: `ZONE_${k}`, detection: short(detection), start: short((detection + between(0.01, 0.06)) % 1), end: short((detection + between(0.08, 0.2)) % 1) };
  });
  return { id, length, points, zones };
}
/** Its file: tests/energy_test.cpp makes the same */
const fileOf = (of: ReturnType<typeof madeUp>) =>
  ({
    metadata: { name: of.id, lengthMeters: of.length, baseAltitudeM: 0 },
    drsZones: of.zones,
    cameras: [],
    turns: [],
    spawnGrid: [],
    samples: of.points.map(([s, x, z]) => ({ s, p: [x, 0, z], yProf: Array(9).fill(0), ro: 0, w: 12, b: 0, sec: 1, turn: 0, zone: "road", kL: 0, kR: 0, rL: 5, rR: 5, gL: 5, gR: 5, wL: 20, wR: 20 })),
  }) as unknown as RawTrackJson;

const given = [
  ...Array.from({ length: 3 }, () => madeUp("monaco", 3309.26)),
  // Another build of it: none of the event's own rules
  madeUp("monaco", 3310.3),
  ...Array.from({ length: 3 }, () => madeUp("spielberg", 4314.25)),
  madeUp("spielberg", 4312.5),
  ...Array.from({ length: 32 }, () => madeUp("made-up", short(between(900, 7800)))),
];
const circuits = given.map((one) => {
  setActiveTrack(one.id, fileOf(one));
  const track = getActiveTrackData();
  const straights = straightModeWindows(track);
  const rules = f1EnergyCircuit(track.id ?? "", track.samples, track.totalLengthM, straights, RWANDA_DRS_ZONES);
  const vehicle = createLc26Sim(track).vehicle as unknown as { ersBrakeAheadAt: (s: number) => number };
  // (JSON has no word for infinity)
  const ahead = Array.from({ length: 40 }, () => between(-one.length, 2 * one.length)).map((s) => [s, Number.isFinite(vehicle.ersBrakeAheadAt(s)) ? vehicle.ersBrakeAheadAt(s) : null]);
  return { ...one, straights: straights.map((w) => [w.start, w.end]), rules, ahead };
});

const overtakes = Array.from({ length: 30 }, () => {
  const mode = new OvertakeGrant();
  const lines = { detection: pick([0.9, 0.2, 0]), activation: pick([0.95, 0.3, 0.02]) };
  let p = dice();
  let racing = dice() < 0.8;
  let near = true;
  let shut = false;
  const steps = Array.from({ length: 100 }, () => {
    if (dice() < 0.03) racing = !racing;
    if (dice() < 0.3) near = !near;
    if (dice() < 0.1) shut = !shut;
    const again = dice() < 0.02;
    if (again) mode.reset();
    const from = p;
    // Now and then backwards, or put somewhere else
    p = (((p + (dice() < 0.1 ? between(-0.6, 0.6) : between(0, 0.045))) % 1) + 1) % 1;
    const control = { racing, earnedAtDetection: () => near, aidsLocked: shut };
    mode.observeLines(from, p, lines, control);
    return [from, p, racing, near, shut, mode.earned, mode.active, mode.available(control), mode.extraRechargeJ(control), mode.activations, again];
  });
  return { lines: [lines.detection, lines.activation], steps };
});

const INTENTS: AiErsIntent[] = ["conserve", "balanced", "attack"];
const battery = Array.from({ length: 700 }, () => {
  const of = {
    soc: pick([dice(), dice(), 0.18, 0.28, 0.45, 0.55, 1.2, -1]),
    attacking: dice() < 0.25,
    defending: dice() < 0.25,
    isolated: dice() < 0.5,
    yellow: dice() < 0.1,
    prevIntent: pick(INTENTS),
    holdElapsedS: pick([0, between(0, 4), 2]),
  };
  return [of.soc, of.attacking || of.defending, of.isolated, of.yellow, INTENTS.indexOf(of.prevIntent), of.holdElapsedS, INTENTS.indexOf(chooseAiErsIntent(of))];
});

console.log(JSON.stringify({ circuits, overtakes, battery }));
