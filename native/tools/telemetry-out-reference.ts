/**
 * The telemetry packet sent over UDP (`telemetry-out.ts` as upstream has it at bac648e5e, copied beside this tool) for
 * `tests/telemetry_out_test.cpp`: packets written from made-up telemetry (missing values and values out of range too) as
 * the web writes them, rest packets, the 60-a-second schedule over uneven frames, pitch and roll of made-up
 * orientations, and each model's figures for dashboards. The packets of real drives are in `driven-car-reference.ts`.
 * From the repository's root:
 *
 *   npx tsx native/tools/telemetry-out-reference.ts > native/tests/telemetry_out_reference.json
 */
import { revRangeFor } from "../../src/lib/sim/rev-range";
import { vehicleModelSpec } from "../../src/lib/cars/vehicle-models";
import { handlingCues } from "../../src/lib/sim/handling-cues";
import { buildNeutralTelemetryPacket, buildTelemetryPacket, chassisAngles, TelemetryOutScheduler } from "./telemetry-out-bac648e5e";

let seed = 20790;
/** mulberry32 */
function chance(): number {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = seed;
  t = Math.imul(t ^ (t >>> 15), t | 1);
  t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
}
const between = (lo: number, hi: number) => lo + chance() * (hi - lo);
/** Now and then missing, or far out of its range */
const some = (lo: number, hi: number): number | null => {
  const r = chance();
  if (r < 0.04) return null;
  if (r < 0.08) return NaN;
  if (r < 0.12) return between(lo, hi) * 40 - between(lo, hi) * 20;
  return between(lo, hi);
};
const four = (lo: number, hi: number) => [some(lo, hi), some(lo, hi), some(lo, hi), some(lo, hi)];
const SURFACES = ["asphalt", "kerb", "runoff", "grass"];
const flag = () => chance() < 0.3;

/** Telemetry as the web's car gives it, as far as the packet reads it; `null` for what it doesn't have */
function madeUp() {
  return {
    speedKmh: some(0, 340),
    rpm: some(0, 15000),
    gear: chance() < 0.05 ? null : Math.floor(between(-1, 9)),
    throttle: some(0, 1),
    brake: some(0, 1),
    steering: some(-1, 1),
    clutch: some(0, 1),
    lateralG: some(-5, 5),
    longitudinalG: some(-5, 3),
    chassisVerticalG: chance() < 0.1 ? null : some(-1, 4),
    ersBatteryPercent: some(0, 100),
    manualOverrideActive: chance() < 0.1 ? null : flag(),
    f12026: chance() < 0.1 ? null : { CHANGED_DRS_OPEN: flag(), absActive: flag(), tcActive: flag() },
    activeAeroMode: chance() < 0.1 ? null : chance() < 0.5 ? "Z_MODE" : "X_MODE",
    fuelKg: some(0, 110),
    tireTempsC: four(20, 140),
    tirePressuresPsi: four(15, 30),
    tireWearPct: four(0, 100),
    brakeTempsC: four(20, 1100),
    wheelSlipRatios: four(-1, 1),
    suspensionTravelMm: four(-20, 80),
    wheelSurfaces: [0, 1, 2, 3].map(() => (chance() < 0.05 ? null : SURFACES[Math.floor(chance() * 4)])),
    tireSlipRatio: four(0, 2),
    wheelSlipAnglesDeg: four(-15, 15),
    wheelLoadsN: four(0, 9000),
    lapCount: chance() < 0.05 ? null : Math.floor(between(0, 60)),
    currentLapTimeMs: some(0, 200000),
    lastLapTimeMs: chance() < 0.3 ? null : some(60000, 200000),
    bestLapTimeMs: chance() < 0.3 ? null : some(60000, 200000),
    race: chance() < 0.5 ? null : { position: Math.floor(between(1, 30)) },
    trackProgress: some(0, 1),
    onKerbLeft: flag(),
    onKerbRight: flag(),
    offTrack: flag(),
    ffbTorqueNorm: some(-1.5, 1.5),
  };
}

const packets = [];
for (let i = 0; i < 400; i++) {
  const t = madeUp();
  const extra = {
    car: ["vw-scirocco-gtx", "mod:someone.car/name", "lc26", 'odd "quoted" \\ one'][i % 4],
    track: ["spa", "mod:alp-yalay.rise-motordrome/gp", ""][i % 3],
    maxRpm: between(5000, 20000),
    ...(i % 5 === 0 ? {} : { limiterRpm: between(5000, 19000), shiftRpm: between(5000, 19000), gearCount: Math.floor(between(1, 9)) }),
    yawRateRadS: some(-3, 3)!,
    pitchRad: some(-0.5, 0.5)!,
    rollRad: some(-0.5, 0.5)!,
    nowMs: between(0, 5e6),
  };
  // As the web's car has it: missing values are undefined there (NaN stays NaN)
  const given = JSON.parse(JSON.stringify(t, (_, v) => (Number.isNaN(v) ? "NaN" : v)), (_, v) => (v === "NaN" ? NaN : v === null ? undefined : v));
  const live = buildTelemetryPacket(given as never, extra as never);
  // NaN written as "NaN": JSON's null is what the car didn't say, which the tyres' slip reads otherwise
  const written = JSON.parse(JSON.stringify(t, (_, v) => (Number.isNaN(v) ? "NaN" : v)));
  packets.push({ telemetry: written, extra, live: JSON.stringify(live), neutral: JSON.stringify(buildNeutralTelemetryPacket(live, extra.nowMs + 16.7)) });
}

// The schedule over frames of uneven length, with pauses and long stalls, switched off now and then
const frames = [];
{
  const scheduler = new TelemetryOutScheduler(60);
  let now = 0;
  for (let i = 0; i < 6000; i++) {
    const r = chance();
    now += r < 0.02 ? between(100, 900) : r < 0.5 ? 16.67 + between(-0.6, 0.6) : r < 0.7 ? 8.33 : r < 0.85 ? 6.94 : between(1, 40);
    const enabled = !(i % 1500 > 1400);
    const live = !(i % 700 > 620) && chance() > 0.01;
    frames.push([now, Number(enabled), Number(live), ["live", "neutral", "none"].indexOf(scheduler.step(now, enabled, live))]);
  }
}

// Pitch and roll of orientations, and the cues of made-up tyres
const angles = [];
for (let i = 0; i < 300; i++) {
  const q = [between(-1, 1), between(-1, 1), between(-1, 1), between(-1, 1)];
  const n = Math.hypot(...q) * (i % 10 === 0 ? between(0.9, 1.1) : 1);
  const [x, y, z, w] = q.map((v) => v / n);
  const out = chassisAngles({ x, y, z, w }, { pitchRad: 0, rollRad: 0 });
  angles.push([x, y, z, w, out.pitchRad, out.rollRad]);
}
const cues = [];
for (let i = 0; i < 300; i++) {
  const t = { tireSlipRatio: [0, 1, 2, 3].map(() => between(0, 1.6)), wheelSlipAnglesDeg: [0, 1, 2, 3].map(() => between(-12, 12)), wheelLoadsN: [0, 1, 2, 3].map(() => (chance() < 0.1 ? 0 : between(0, 8000))), wheelSlipRatios: [0, 1, 2, 3].map(() => between(-0.5, 0.5)) };
  const out = handlingCues(t);
  cues.push({ ...t, understeer: out.understeer, oversteer: out.oversteer });
}

// What a dashboard is told of each model the port drives: the rev dial's top, the limiter, the shift point, the gears
const MODELS = ["vw-scirocco-gtx", "nissan-r33-jgtc", "nissan-r32-jtcc", "amg-gt3", "lc-gt3", "lc-lmdh", "lc25", "lc26", "f12026-car"] as const;
const models = Object.fromEntries(
  MODELS.map((id) => {
    const model = vehicleModelSpec(id);
    const limiterRpm = model.limiterRpm;
    return [id, { maxRpm: model.telemetryMaxRpm, limiterRpm, shiftRpm: Math.min(revRangeFor(id)[1], limiterRpm), gearCount: model.simProfile?.config.gearbox.ratios.length ?? 0 }];
  }),
);

process.stdout.write(JSON.stringify({ packets, frames, angles, cues, models }) + "\n");
