/**
 * What the web version's force feedback works out, for `tests/ffb_test.cpp` to compare `sim/ffb_shaper` and
 * `sim/ffb_toolbox` with: fingerprints of the curve, the knee, the minimum force, the soft lock and the toolbox's
 * parts, and of the whole shaper on made-up cars, step after step. From the repository's root:
 *
 *   npx tsx native/tools/ffb-reference.ts > native/tests/ffb_reference.inc
 */
import {
  applyFfbCurve,
  applyFfbKnee,
  ffbCurveFromSlider,
  ffbCurveSliderValue,
  ffbKneeStart,
  FfbShaper,
  shapeFfbForce,
  softLockAt,
  unapplyFfbCurve,
  unapplyFfbKnee,
  type FfbShapeSettings,
} from "../../src/lib/input/ffb-shaper";
import {
  clampEased,
  CollisionGuard,
  DownforceCompensator,
  downforceCompMult,
  progressiveCue,
  ShiftCue,
  slipCue,
} from "../../src/lib/input/ffb-toolbox";
import { revRangeFor } from "../../src/lib/sim/rev-range";
import { WheelFfbClient } from "../../src/lib/input/wheel-ffb";
import type { WheelSettings } from "../../src/lib/input/device-input";
import type { CarTelemetry } from "../../src/types/f1";
import { around, printFingerprints, within } from "./fingerprint";

const COUNT = 100000;
const chance = (share: number) => within(0, 1) < share;

/** Cars and where their shift lights are all lit, which the C++ test has as numbers */
const SHIFT_LIGHTS: [string, number][] = [
  ["vw-scirocco-gtx", 7000],
  ["amg-gt3", 7250],
  ["lc25", 12050],
  ["liana", 6500],
  ["f12026-car", 12350],
];
for (const [id, rpm] of SHIFT_LIGHTS) if (revRangeFor(id)[1] !== rpm) throw new Error(`${id}'s shift lights moved`);

function settings(): FfbShapeSettings {
  const gain = chance(0.3) ? 1 : around(-0.2, 2.2);
  const minForce = chance(0.3) ? 0.05 : chance(0.3) ? 0 : around(-0.05, 0.25);
  const curve = chance(0.4) ? 1 : around(-0.2, 2.5);
  const filter = chance(0.6) ? 0 : around(-0.01, 0.06);
  const invert = chance(0.2);
  const guard = chance(0.7);
  const downforce = chance(0.5) ? 0 : around(-0.2, 1.3);
  const damping = chance(0.3) ? 0.1 : around(-0.2, 1.2);
  const kerb = around(-0.1, 1.1);
  const abs = around(-0.1, 1.1);
  const slip = chance(0.2) ? 0 : around(-0.1, 1.1);
  const shift = chance(0.4) ? 0 : around(-0.1, 1.1);
  return {
    ffbGain: gain,
    ffbMinForce: minForce,
    ffbCurve: curve,
    ffbFilterS: filter,
    ffbInvert: invert,
    ffbCollisionGuard: guard,
    ffbDownforceComp: downforce,
    ffbDamping: damping,
    ffbKerb: kerb,
    ffbAbs: abs,
    ffbSlip: slip,
    ffbShift: shift,
  };
}

/** A car that changes a little from one step to the next, now and then a lot */
class MadeUpCar {
  torque = 0;
  speed = 0;
  rim = 0;
  rpm = 3000;
  gear = 1;
  impactAt: number | null = null;
  slips = [0, 0, 0, 0];
  loads = [3000, 3000, 2500, 2500];
  car = 0;

  next(t: CarTelemetry): void {
    const jump = chance(0.01);
    this.torque = jump ? around(-1.5, 1.5) : this.torque + within(-0.02, 0.02);
    this.speed = jump ? around(-10, 330) : Math.max(0, this.speed + within(-0.5, 0.5));
    this.rpm = jump ? around(0, 14000) : this.rpm + within(-40, 60);
    if (chance(0.003)) this.gear = Math.floor(within(-1, 8));
    if (chance(0.002)) this.impactAt = chance(0.2) ? null : within(0, 1e6);
    if (chance(0.0005)) this.car = Math.floor(within(0, SHIFT_LIGHTS.length));
    for (let i = 0; i < 4; i++) {
      this.slips[i] = chance(0.01) ? around(0, 2.5) : Math.max(0, this.slips[i] + within(-0.03, 0.03));
      this.loads[i] = chance(0.005) ? around(-100, 9000) : Math.max(0, this.loads[i] + within(-60, 60));
    }
    const count = chance(0.3) ? 0 : Math.floor(within(1, 9));
    const samples: number[] = [];
    for (let i = 0; i < count; i++) samples.push(chance(0.01) ? around(-1.5, 1.5) : this.torque + within(-0.05, 0.05));
    t.ffbTorqueNorm = this.torque;
    t.ffbSubframeSamples = count > 0 ? samples : undefined;
    t.wheelLoadsN = this.loads.map((n) => Math.round(n)) as [number, number, number, number];
    t.frontDownforceN = chance(0.5) ? 0 : around(-100, 6000);
    t.speedKmh = this.speed;
    t.lateralG = chance(0.002) ? around(-30, 30) : within(-3, 3);
    t.longitudinalG = chance(0.002) ? around(-30, 30) : within(-3, 3);
    const grass = chance(0.1);
    const grassRight = chance(0.5);
    t.wheelSurfaces = [grass && !grassRight ? "grass" : "asphalt", grass && grassRight ? "grass" : "asphalt", "asphalt", "asphalt"];
    const kerbed = chance(0.1);
    t.wheelKerbHit = [kerbed ? around(0, 1) : 0, kerbed ? around(0, 1) : 0, 0, 0];
    t.kerbHitHz = [kerbed ? around(0, 90) : 0, kerbed ? around(0, 90) : 0];
    const abs = chance(0.1);
    const tc = chance(0.1);
    const wallContact = chance(0.01);
    t.f12026 = {
      ...t.f12026,
      carId: SHIFT_LIGHTS[this.car][0],
      absActive: abs,
      tcActive: tc,
      wallContact,
      wallImpact: this.impactAt === null ? null : { speedMs: 5, atMs: this.impactAt, localX: 0, localZ: 0 },
    } as CarTelemetry["f12026"];
    t.throttle = chance(0.01) ? around(-0.2, 1.2) : within(0, 1);
    t.rpm = Math.round(this.rpm);
    t.gear = this.gear;
    t.tireSlipRatio = [...this.slips] as [number, number, number, number];
    t.wheelSlipAnglesDeg = [within(-10, 10), within(-10, 10), within(-10, 10), within(-10, 10)];
    t.wheelSlipRatios = [within(-0.3, 0.3), within(-0.3, 0.3), within(-0.3, 0.3), within(-0.3, 0.3)];
  }

  /** The rim, turned a little each step, now and then far */
  turn(): number | null {
    if (chance(0.05)) return null;
    this.rim = chance(0.01) ? around(-600, 600) : this.rim + within(-4, 4);
    return this.rim;
  }
}

let shaper = new FfbShaper();
let shaping = settings();
let car = new MadeUpCar();
let telemetry = {} as CarTelemetry;
let lock = 900;
let compensator = new DownforceCompensator();
let guard = new CollisionGuard();
let shiftCue = new ShiftCue();

/** The web's meter, given forces instead of a car: nothing is sent anywhere */
function meterOf() {
  const client = new WheelFfbClient();
  const own = client as unknown as { keepConnection: () => void; send: () => boolean; shaper: { shape: () => unknown } };
  own.keepConnection = () => {};
  own.send = () => true;
  let force = 0;
  let shaped = 0;
  own.shaper.shape = () => ({ force, shaped, kerb: 0, kerbHz: 40, abs: 0, rough: 0, slide: 0, shift: 0, downforceMult: 1, collisionGuard: 0, gyroFactor: 0, subframes: undefined });
  return {
    client,
    add(f: number, s: number, gain: number, curve: number, now: number) {
      force = f;
      shaped = s;
      const wheel = { ffbEnabled: true, hidFfb: false, ffbGain: gain, ffbCurve: curve, ffbMinForce: 0, ffbPerCar: {}, ffbDownforceComp: 0, ffbFriction: 0, ffbInertia: 0, steerLockPerCar: {}, steer: null } as unknown as WheelSettings;
      client.update({} as CarTelemetry, wheel, [], now, true);
    },
  };
}
let meter: ReturnType<typeof meterOf>;
let meterNow = 0;
let meterGain = 1;
let meterCurve = 1;
let meterHard = 1;

printFingerprints("ffb-reference.ts", COUNT, {
  applyFfbCurve: () => applyFfbCurve(chance(0.8) ? around(-1.5, 1.5) : around(-1e3, 1e3), chance(0.2) ? undefined : around(-0.5, 3)),
  unapplyFfbCurve: () => unapplyFfbCurve(around(-1.5, 1.5), chance(0.2) ? undefined : around(-0.5, 3)),
  ffbCurveSliderValue: () => ffbCurveSliderValue(around(-0.5, 4)),
  ffbCurveFromSlider: () => ffbCurveFromSlider(around(-80, 80)),
  ffbKneeStart: () => ffbKneeStart(around(-0.5, 3)),
  applyFfbKnee: () => applyFfbKnee(around(-3, 3), around(-0.5, 3)),
  unapplyFfbKnee: () => unapplyFfbKnee(around(-1.5, 1.5), around(-0.5, 3)),
  shapeFfbForce: () => {
    const torque = around(-1.5, 1.5);
    const shape = settings();
    const speed = chance(0.3) ? undefined : around(-5, 20);
    return shapeFfbForce(torque, shape, speed);
  },
  softLockAt: () => softLockAt(around(-800, 800), around(-100, 1200)),
  downforceCompMult: () => downforceCompMult(around(-500, 6000), around(-500, 9000), around(-0.5, 1.5)),
  clampEased: () => {
    const v = around(-2, 2);
    const lo = around(-1, 0.5);
    const hi = around(-0.5, 1);
    return clampEased(v, lo, hi, around(-0.2, 1));
  },
  progressiveCue: () => {
    const x = around(0, 2);
    const start = around(0.5, 1.2);
    const end = around(0.8, 2);
    return chance(0.5) ? progressiveCue(x, start, end) : progressiveCue(x, start, end, around(0, 1));
  },
  slipCue: () => slipCue(around(0, 2.5), around(0, 2.5), around(-0.1, 1), chance(0.3)),
  downforceCompensator: (i) => {
    if (i === 0 || chance(0.001)) compensator = new DownforceCompensator();
    const loads = [around(-100, 9000), around(-100, 9000), 0, 0];
    const front = around(-100, 6000);
    const seconds = chance(0.9) ? 0.002 : around(-0.01, 0.2);
    const k = chance(0.1) ? 0 : around(-0.2, 1.3);
    const m = compensator.step(loads, front, seconds, k);
    return [m, compensator.currentFrontN, compensator.staticFrontN];
  },
  collisionGuard: (i) => {
    if (i === 0) guard = new CollisionGuard();
    if (chance(0.001)) guard.reset();
    if (chance(0.002)) guard.trigger();
    if (chance(0.01)) guard.sustain();
    const x = around(-1.5, 1.5);
    const seconds = chance(0.9) ? 0.002 : around(-0.01, 0.2);
    return [guard.step(x, seconds), guard.blend, guard.active ? 1 : 0];
  },
  shiftCue: (i) => {
    if (i === 0) shiftCue = new ShiftCue();
    if (chance(0.001)) shiftCue.reset();
    const rpm = chance(0.01) ? around(-100, 15000) : within(5000, 8000);
    const gear = chance(0.01) ? around(-1, 8) : Math.floor(within(1, 3));
    const throttle = around(-0.1, 1);
    const rear = around(0, 2);
    const shift = chance(0.01) ? around(-100, 9000) : 7000;
    const seconds = chance(0.9) ? 0.002 : around(-0.01, 0.2);
    return shiftCue.step(rpm, gear, throttle, rear, shift, seconds) ? 1 : 0;
  },
  // A made-up car driven step after step, its settings changed and the shaper reset now and then
  shaper: (i) => {
    if (i === 0) {
      shaper = new FfbShaper();
      shaping = settings();
      car = new MadeUpCar();
      telemetry = { f12026: {} } as CarTelemetry;
      lock = 900;
    }
    if (chance(0.001)) shaping = settings();
    if (chance(0.001)) shaper.reset();
    if (chance(0.001)) lock = around(-100, 1200);
    car.next(telemetry);
    const rimDeg = car.turn();
    const dtS = chance(0.5) ? 0.002 : chance(0.8) ? 1 / 60 : around(-0.01, 0.2);
    const out = shaper.shape({ telemetry, wheel: shaping, dtS, rimDeg, carLockDeg: lock, hwDamper: false });
    return [
      out.force,
      out.shaped,
      ...(out.subframes ?? [NaN]),
      out.kerb,
      out.kerbHz,
      out.abs,
      out.rough,
      out.slide,
      out.shift,
      out.downforceMult,
      out.collisionGuard,
      out.gyroFactor,
    ];
  },
  // The meter over made-up stretches of light and hard driving
  meter: (i) => {
    if (i === 0) {
      meter = meterOf();
      meterNow = 5000;
      meterGain = meterCurve = meterHard = 1;
      meter.add(0, 0, 1, 1, meterNow);
      meter.client.resetMeter();
    }
    if (chance(0.0004)) meterHard = within(0, 1.8);
    if (chance(0.0002)) meterGain = chance(0.1) ? 0 : within(0.05, 2);
    if (chance(0.0002)) meterCurve = within(0.5, 2);
    if (chance(0.0001)) meter.client.resetMeter();
    meterNow += chance(0.001) ? within(100, 3000) : within(5, 30);
    const shaped = within(-meterHard, meterHard);
    meter.add(shaped + within(-0.1, 0.1), shaped, meterGain, meterCurve, meterNow);
    const m = meter.client.meter;
    return [m.force, m.clipping ? 1 : 0, m.peak, m.suggestedGain ?? NaN];
  },
});
