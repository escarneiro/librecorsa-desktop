/**
 * What the web version's driving controls give, for `tests/controls_test.cpp` to compare `sim/steering_assist` and
 * `input/driving` with: fingerprints of the stick's curve, the keys' pedals and their help, and the steering assist on
 * made-up cars, step after step. From the repository's root:
 *
 *   npx tsx native/tools/controls-reference.ts > native/tests/controls_reference.inc
 */
import { KeyboardPedalAssist, rampKeyPedal } from "../../src/lib/input/keyboard-pedals";
import { keyboardRampScales, keyboardSteerSpeedRate, type KeyboardSteerProfile } from "../../src/lib/input/keyboard-steer";
import { shapeStick } from "../../src/lib/input/stick-shape";
import {
  deviceAssistTuning,
  PeakSlipEstimator,
  selfSteerDeg,
  SteeringAssist,
  steeringAssistSettings,
  steeringRateMult,
  type DeviceAssistTuning,
  type SteeringAssistCarState,
} from "../../src/lib/sim/steering-assist";
import type { AxleSlipSample } from "../../src/lib/sim/tyre-slip";
import { around, printFingerprints, within } from "./fingerprint";

const COUNT = 100000;
const chance = (share: number) => within(0, 1) < share;

/** Sliders, now and then out of their range or broken */
function sliders(): DeviceAssistTuning {
  return {
    selfSteerStrength: around(-0.2, 1.2),
    dampingStrength: around(-0.2, 1.2),
    speedSensitivity: around(-0.2, 1.2),
    slipLimitMargin: around(-0.3, 0.3),
    maxSelfSteerAngleDeg: around(0, 40),
  };
}

function profile(): KeyboardSteerProfile {
  return chance(0.2)
    ? { lowSpeedRate: 1, highSpeedRate: 1, returnRate: 1 }
    : { lowSpeedRate: around(0.5, 1.6), highSpeedRate: around(0.5, 1.6), returnRate: around(0.5, 1.6) };
}

function slip(): AxleSlipSample {
  return {
    frontSlipDeg: around(0, 15),
    frontNdSlip: around(0, 2),
    rearNdSlip: around(0, 2),
    totalNdSlip: around(0, 2),
    brakeNdSlip: around(0, 2),
    frontSlipRatioAbs: chance(0.7) ? within(0, 0.03) : around(0, 0.3),
    frontOnRoad: chance(0.9),
    frontGrounded: chance(0.9),
  };
}

/** A car that changes a little from one step to the next, now and then a lot */
class MadeUpCar {
  vx = 0;
  vy = 0;
  yaw = 0;
  next(): (brake: number) => SteeringAssistCarState {
    const jump = chance(0.02);
    this.vx = jump ? around(-15, 90) : this.vx + within(-0.3, 0.3);
    this.vy = jump ? around(-12, 12) : this.vy * 0.98 + within(-0.2, 0.2);
    this.yaw = jump ? around(-2, 2) : this.yaw * 0.98 + within(-0.05, 0.05);
    const wheelbase = within(2.2, 3.6);
    const front = within(0.35, 0.6);
    const state: Omit<SteeringAssistCarState, "brake"> = {
      vxMs: this.vx,
      vyMs: this.vy,
      yawRateRadS: this.yaw,
      cgToFrontAxleM: wheelbase * (1 - front),
      cgToRearAxleM: wheelbase * front,
      wheelbaseM: wheelbase,
      maxSteerAngleRad: within(0.2, 0.7),
      frontPeakSlipRad: around(0.06, 0.2),
      maxLateralAccel: around(5, 40),
      slip: slip(),
      frontComplianceRad: around(-0.02, 0.02),
      keyboardSteer: chance(0.3) ? undefined : profile(),
    };
    return (brake) => ({ ...state, brake });
  }
}

function settings() {
  return steeringAssistSettings(
    { ...sliders(), steeringRate: around(0.2, 0.9) },
    { ...sliders(), steerRiseS: around(-0.1, 0.7), steerReturnS: around(-0.1, 0.5) }
  );
}

let assist = new SteeringAssist();
let car = new MadeUpCar();
let peak = new PeakSlipEstimator();
let pedals = new KeyboardPedalAssist();
let keys = 0;

printFingerprints("controls-reference.ts", COUNT, {
  shapeStick: () => shapeStick(around(-1.3, 1.3), around(0, 0.3), around(0, 0.3), around(0.3, 3)),
  rampKeyPedal: () => rampKeyPedal(around(0, 1), chance(0.3) ? 0 : chance(0.5) ? 1 : within(0, 1), around(0, 0.05), around(0, 0.5), around(0, 0.2)),
  keyBrakeHelp: (i) => {
    if (i === 0) pedals = new KeyboardPedalAssist();
    return pedals.brakeScale(chance(0.7), chance(0.2) ? 0 : within(0, 1), around(0, 2), around(0, 0.04), chance(0.95), around(-0.2, 1.2));
  },
  keyThrottleHelp: (i) => {
    if (i === 0) pedals = new KeyboardPedalAssist();
    return pedals.throttleScale(chance(0.7), chance(0.2) ? 0 : within(0, 1), around(0, 2), around(0, 80), around(0, 0.04), chance(0.95), around(-0.2, 1.2));
  },
  keyboardSteerSpeedRate: () => keyboardSteerSpeedRate(profile(), around(-5, 80)),
  keyboardRampScales: () => {
    const s = keyboardRampScales(around(-0.2, 1), around(-0.2, 1));
    return [s.riseScale, s.returnScale];
  },
  deviceAssistTuning: () => Object.values(deviceAssistTuning(sliders(), chance(0.5) ? "keyboard" : "controller")),
  steeringRateMult: () => steeringRateMult(around(-5, 100), around(3, 45), around(0.2, 1), around(-0.6, 0.4)),
  selfSteerDeg: () => selfSteerDeg(around(-120, 120), deviceAssistTuning(sliders(), "controller"), around(5, 40)),
  peakSlip: (i) => {
    if (i === 0) peak = new PeakSlipEstimator();
    const base = chance(0.995) ? 7 : around(3, 12);
    return peak.update(base, chance(0.95) ? slip() : undefined, around(-1, 1), around(0, 60), around(0, 0.01));
  },
  steeringAssist: (i) => {
    if (i === 0) {
      assist = new SteeringAssist();
      car = new MadeUpCar();
      keys = 0;
    }
    if (chance(0.0005)) assist.reset();
    if (chance(0.0005)) assist.settings = settings();
    // Keys held for a while, a stick that wanders, now and then a wheel
    if (chance(0.01)) keys = chance(0.4) ? 0 : chance(0.5) ? 1 : -1;
    const withKeys = !chance(0.05);
    const withStick = chance(0.6);
    const withWheel = chance(0.03);
    const inputs = {
      steerLeft: 0,
      steerRight: 0,
      brake: chance(0.7) ? 0 : around(0, 1),
      ...(withKeys ? { kbSteer: keys } : {}),
      ...(withStick ? { padSteer: chance(0.3) ? within(-0.05, 0.05) : around(-1, 1) } : {}),
      ...(withWheel ? { analogSteer: around(-1, 1) } : {}),
    };
    const out = assist.steer(inputs, chance(0.9), car.next(), chance(0.9) ? 0.002 : around(0, 0.02));
    return [out, ["keyboard", "controller", "direct"].indexOf(assist.source ?? "")];
  },
});
