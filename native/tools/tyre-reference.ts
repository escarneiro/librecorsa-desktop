/**
 * What the web version's tyre functions give, for `tests/tyre_test.cpp` to compare `sim/` with: real tyres of the
 * game's cars as C++ data, with what `createTyreRuntime` makes of them, and fingerprints of the functions. From the
 * repository's root:
 *
 *   npx tsx native/tools/tyre-reference.ts > native/tests/tyre_reference.inc
 */
import { advanceTreadDirt, tyreCentrifugalGrowthM, wearGripMultiplier } from "../../src/lib/sim/ac-tyre";
import { PORSCHE_934_RSR_CONFIG } from "../../src/lib/sim/classic/Porsche934RsrConfig";
import { F12007_CONFIG } from "../../src/lib/sim/f1-2007/F12007Config";
import * as brush from "../../src/lib/sim/f12026-car/brush-tyre";
import { computeContactBandLoadShares, computeOverturningMomentNm } from "../../src/lib/sim/f12026-car/contact-patch-load";
import { queryContactPatch } from "../../src/lib/sim/f12026-car/ContactPatch";
import { blanketTempC, compoundData, F12026_CAR_CONFIG, racesOnBlankets, type CarPhysicsConfig, type CompoundSlot, type TyresCompoundData } from "../../src/lib/sim/f12026-car/F12026CarConfig";
import { createFlatSpotSample, evaluateFlatSpotGeometry } from "../../src/lib/sim/f12026-car/flat-spot";
import { createGroundHit, type GroundHit, type GroundQuery } from "../../src/lib/sim/f12026-car/TrackColliderQuery";
import { evaluateDryOverheatGrip, stepBandFlashTemps } from "../../src/lib/sim/f12026-car/tyre-flash-thermal";
import * as vehicle from "../../src/lib/sim/f12026-car/VehiclePhysics";
import { AMG_GT3_CONFIG } from "../../src/lib/sim/gt3/AmgGt3Config";
import { KA100_KART_CONFIG } from "../../src/lib/sim/kart/Ka100Config";
import { Lut, type LutPoints } from "../../src/lib/sim/lut";
import { SUZUKI_LIANA_CONFIG } from "../../src/lib/sim/road/SuzukiLianaConfig";
import { VW_SCIROCCO_CONFIG } from "../../src/lib/sim/road/VwSciroccoConfig";
import * as pressure from "../../src/lib/sim/tyre-pressure";
import * as slip from "../../src/lib/sim/tyre-slip";
import * as wet from "../../src/lib/sim/wet-tyres";
import { around, printFingerprints, within } from "./fingerprint";

// ---- The tyres

type Runtime = ReturnType<typeof vehicle.createTyreRuntime>;

/** A Magic Formula tyre, as a mod may make one: no car of the game has it. Without most of what data may leave out. */
function magic(decays: boolean): TyresCompoundData {
  const from = compoundData(F12026_CAR_CONFIG, F12026_CAR_CONFIG.compoundSlots.soft);
  const { dyCurve: _y, dxCurve: _x, brakeDxMod: _b, longStiffnessMult: _l, ...model } = from.modelData;
  const { gripLossPerPsi: _g, pressureGripLossPerPsi: _p, setPsi: _s, ...air } = from.pressureData as typeof from.pressureData & { gripLossPerPsi?: number };
  return {
    ...from,
    rearOverride: undefined,
    // Level at its best for a while: where that ends says where its cliff is
    wear: decays ? undefined : { ...from.wear!, curve: [[0, 98], [4, 100], [8, 100], [12, 97], [14, 94], [16, 86], [18, 78]] },
    pressureData: air,
    camberData: { ...from.camberData, contact_camber_c2: decays ? from.camberData.contact_camber_c2 : 0 },
    modelData: {
      ...model, curve: "magic", new_combined: true, use_slip_falloff: decays, falloff_level: 0.83, falloff_slope: 0.4,
      fx_shift_SA: 0.03, fx_scale_SA: 0.1, fy_shift_SR: -0.02, fy_scale_SR: 0.07,
    },
  };
}

const tyre = (car: CarPhysicsConfig, slot: CompoundSlot, rear: boolean): Runtime =>
  vehicle.createTyreRuntime(compoundData(car, car.compoundSlots[slot]!), rear);
const TYRES: Record<string, Runtime> = {
  "GT3 soft front": tyre(AMG_GT3_CONFIG, "soft", false),
  "GT3 soft rear": tyre(AMG_GT3_CONFIG, "soft", true),
  "GT3 wet front": tyre(AMG_GT3_CONFIG, "wet", false),
  "F1 soft front": tyre(F12026_CAR_CONFIG, "soft", false),
  "F1 soft rear": tyre(F12026_CAR_CONFIG, "soft", true),
  "F1 intermediate rear": tyre(F12026_CAR_CONFIG, "intermediate", true),
  "F1 2007 soft front": tyre(F12007_CONFIG, "soft", false),
  "F1 2007 soft rear": tyre(F12007_CONFIG, "soft", true),
  "Scirocco front": tyre(VW_SCIROCCO_CONFIG, "soft", false),
  "Scirocco rear": tyre(VW_SCIROCCO_CONFIG, "soft", true),
  "Liana front": tyre(SUZUKI_LIANA_CONFIG, "soft", false),
  "Porsche 934 soft rear": tyre(PORSCHE_934_RSR_CONFIG, "soft", true),
  "Kart front": tyre(KA100_KART_CONFIG, "soft", false),
  "magic": vehicle.createTyreRuntime(magic(false)),
  "magic, decaying": vehicle.createTyreRuntime(magic(true)),
};
const tyres = Object.values(TYRES);

const points = (p: LutPoints): string => `lcd::CurvePoints{${p.map(([x, y]) => `P{${x}, ${y}}`).join(", ")}}`;
/** A field only when the data has it: what is left out must be right in `tyre_data.hpp` */
const fields = (all: Record<string, unknown>): string =>
  `{${Object.entries(all)
    .filter(([, v]) => v !== undefined)
    .map(([k, v]) => `.${k} = ${Array.isArray(v) ? `{${v.join(", ")}}` : v}`)
    .join(", ")}}`;
const maybe = (p?: LutPoints): string | undefined => p && points(p);

function printTyre(name: string, t: Runtime): void {
  const { modelData: m, thermalData: h, pressureData: p, camberData: c, wetTraits: w, wear } = t.data;
  // Which axle a runtime is for isn't kept: only the sizes differ
  const size = name.endsWith("rear") ? t.data.rear : t.data.front;
  const rim = h.rimGas ?? {};
  const number = (v: number): string => (v === Infinity ? "kInfinity" : String(v));
  console.log(`    {"${name}",
     lcd::TyreData{
         .size = ${fields({ width: size.width, radius: size.radius, rimRadius: size.rimRadius, springScale: size.verticalRateScale, growthPerSpin: size.radiusGrowthPerRadS })},
         .force = ${fields({
           curve: m.curve === "brush" ? "lcd::TyreCurve::Brush" : undefined,
           frictionY: m.Dy0, frictionX: m.Dx0, loadExponentY: m.lsExpY, loadExponentX: m.lsExpX,
           frictionCurveY: maybe(m.dyCurve), frictionCurveX: maybe(m.dxCurve),
           // The rear's, scaled when its data has none
           referenceLoad: t.fz0, brakingGain: m.brakeDxMod,
           peakSlipAngle: m.friction_limit_angle || undefined, peakSlipRatio: m.slip_ratio_limit, stiffestLoad: m.pKy2,
           slidingLevel: m.falloff_level, decays: m.use_slip_falloff, slidingDecay: m.falloff_slope,
           crossed: m.new_combined, xShiftByY: m.fx_shift_SA, xLossByY: m.fx_scale_SA, yShiftByX: m.fy_shift_SR, yLossByX: m.fy_scale_SR,
           fullness: m.curveFullness, peakSlipLoadGain: m.peakSlipLoadGain, peakSlipLoad: m.peakSlipLoadRefN,
           peakSlipPressureGain: m.peakSlipPressureGain, combinedExponent: m.combinedExponent, stiffnessRatio: m.longStiffnessMult,
           slidingSpeedLoss: m.speedSensitivity, relaxationX: m.relaxationLengthX, relaxationY: m.relaxationLengthY,
         })},
         .heat = ${fields({
           grip: points(h.thermalPerformanceCurve), best: h.optimalTempC,
           surfaceCapacity: h.surfaceHeatCapacity, carcassCapacity: h.coreHeatCapacity, surfaceToCarcass: h.surfaceToCore,
           bulkCapacity: h.subsurfaceHeatCapacity, surfaceToBulk: h.surfaceToSubsurfaceTransfer, bulkToCarcass: h.subsurfaceToCoreTransfer,
           rim: fields({ stretch: rim.carcassVolumeStretchPerPsi }),
           springPerDegree: h.thermalVerticalK, springTemperature: h.thermalVerticalRefC,
           overheating: h.dryOverheatSensitivity, heatHistory: h.heatHistoryLoss,
         })},
         .pressure = ${fields({
           best: p.optimalPsi, set: p.setPsi, coldTemperature: p.coldRefC, blanketTemperature: p.blanketC,
           springRate: points(p.pressureSpringCurve), gripLoss: p.pressureGripSensitivity, gripLossPerPsi: p.pressureGripLossPerPsi,
         })},
         .camber = ${fields({ thrustLinear: c.contact_camber_c1, thrustCubic: c.contact_camber_c2, gripYCurve: maybe(c.dcamberLut) })},
         .wet = ${w ? `lcd::WetTraits${traits(w)}` : "std::nullopt"},
         .wear = ${wear ? `lcd::TyreWearData{.curve = ${points(wear.curve)}}` : "std::nullopt"}},
     ${t.thermalSize},
     {${[
       t.tanPeakAngle, t.peakForceY0, t.nominalPeakBrakeSlip, t.nominalPeakDriveSlip, t.B, t.C, t.camberThrustLimit,
       ...t.peakWindowC, t.grain.grainBelow, t.grain.healTo, t.grain.blisterAbove, t.dryOverheatSensitivity,
       t.wearOutKm, t.wearCliff, t.heatHistoryLoss, t.layers.cSub, t.layers.g12, t.layers.g23, t.rimGas.carcassVolumeStretchPerPsi,
       vehicle.defaultColdPressurePsi(t.data), Number(racesOnBlankets(t.data.pressureData)), blanketTempC(t.data),
     ].map(number).join(", ")}}},`);
}
const traits = (w: wet.WetTyreTraits): string =>
  fields({
    wetGrip: w.wetGrip, clears: w.clearMm, treadDepth: w.treadDepthMm, temperatureShift: w.tempShiftC,
    dryWear: w.dryWearScale, dryHeat: w.dryHeatScale, wetWear: w.wetWearScale,
  });

// ---- The functions, with their inputs in the order of tests/tyre_test.cpp

const load = () => around(0, 12000);
const strips = (low: number, high: number): [number, number, number] => [around(low, high), around(low, high), around(low, high)];
const shares = (): [number, number, number] => [within(0.05, 0.6), within(0.05, 0.6), within(0.05, 0.6)];
const traitsOf = (i: number) => tyres[i % tyres.length].data.wetTraits ?? wet.SLICK_TRAITS;
const brushOf = (i: number) => TYRES[Object.keys(TYRES)[i % 13]].brush!;
const BRUSH_EXPONENTS = [2, 1.8, 2.5];

const TABLE: LutPoints = [[3, 1], [-2, 4], [0, 0.5], [0, 7], [9, -3], [4.5, 2]];
const SURFACES = ["road", "kerb", "sausage", "runoff", "pitlane", "grass", "gravel"] as const;

/** Slopes with steps and holes, which the test makes alike */
function madeUpGround(i: number): GroundQuery {
  const slopeX = within(-0.15, 0.15);
  const slopeZ = within(-0.15, 0.15);
  const step = i % 3 === 0 ? 0 : within(0, i % 3 === 1 ? 0.004 : 0.06);
  const cells = within(2, 9);
  const holes = i % 5 === 0;
  const inv = 1 / Math.sqrt(1 + slopeX * slopeX + slopeZ * slopeZ);
  return {
    smooth: i % 16 === 0,
    query(x: number, z: number, probeY: number, out: GroundHit): boolean {
      const cell = Math.floor(x * cells) + 2 * Math.floor(z * cells);
      if (holes && cell % 5 === 0) return false;
      const height = slopeX * x + slopeZ * z + (cell % 2 === 0 ? 0 : step);
      if (height > probeY) return false;
      out.height = height;
      out.nx = -slopeX * inv;
      out.ny = inv;
      out.nz = -slopeZ * inv;
      out.grip = cell;
      return true;
    },
  };
}

/** Mostly even wear with a worn place, in 32-bit numbers as the vehicle keeps it */
function treadWear(): Float32Array {
  const wear = new Float32Array(16);
  const even = within(0, 0.5);
  for (let k = 0; k < 16; k++) wear[k] = even + within(0, 0.001);
  const at = Math.floor(within(0, 16));
  wear[at] += within(0, 0.08);
  wear[(at + 1) % 16] += within(0, 0.04);
  return wear;
}

const wheel = (): slip.WheelSlip => ({ loadN: around(-100, 9000), slipAngleRad: around(-0.5, 0.5), ndSlip: around(0, 3), slipRatio: around(-1, 1), onRoad: within(0, 1) < 0.8 });

console.log(`// Made by tools/tyre-reference.ts: don't edit
const ReferenceTyre kTyres[] = {`);
for (const [name, t] of Object.entries(TYRES)) printTyre(name, t);
console.log("};\n");

const table = new Lut(TABLE);
printFingerprints("tyre-reference.ts", 100_000, {
  curve: () => [table.evaluate(around(-4, 11)), table.maxY],

  pressureAtTemperature: () => pressure.tyreGaugePressureAtTemperature(around(0, 40), around(0, 100), around(0, 150)),
  hotPressure: () => pressure.tyreGaugePressureOfGas(around(0, 40), around(0, 100), around(0, 150), around(0, 0.004)),
  coldPressure: () => pressure.tyreColdPressureForGas(around(0, 40), around(0, 100), around(0, 150), around(0, 0.004)),

  wetness: () => wet.wetnessFromWater(around(-0.5, 5)),
  wetGrip: (i) => wet.wetGripFactor(traitsOf(i), around(-0.5, 5), around(-5, 95), around(0, 1.2), around(-0.1, 1.1)),
  wetRubberGrip: (i) => wet.evaluateWlfGripMultiplier(traitsOf(i), around(0, 160), around(0, 40), load(), around(-0.1, 1.2)),
  wetTrail: (i) => wet.wetPneumaticTrailScale(traitsOf(i), around(-0.5, 5), around(-5, 95), around(-0.1, 1.1)),
  wetRelaxation: () => wet.dynamicBristleRelaxationScale(load(), around(300, 6000), around(-0.1, 1.2)),
  waterDrag: () => wet.hydrodynamicDragN(around(0, 6), around(0, 110), around(0.1, 0.5), load()),
  wetSurfaceGrip: () => wet.surfaceWetMultiplier(around(0.4, 1), around(-0.1, 1.2), around(0, 1.2)),
  wetWear: (i) => wet.wetWearScale(traitsOf(i), around(-0.1, 1.2)),
  wetHeat: (i) => wet.wetHeatScale(traitsOf(i), around(-0.1, 1.2)),
  wetRoadCooling: () => wet.wetRoadCoolingWK(around(-0.1, 1.2), around(-5, 95)),
  wetAirCooling: () => wet.wetExternalGasCoolingWK(around(-0.1, 1.2), around(-5, 95)),
  wetRimCooling: () => wet.rimWetEnvironmentCoolingWK(around(-0.1, 1.2), around(-5, 95)),

  stripLoads: () => {
    const out: [number, number, number] = [0, 0, 0];
    computeContactBandLoadShares(out, around(-0.15, 0.15), around(10, 40), around(-2, 35), around(0, 1), around(0, 0.005), around(-1, 9), around(-3, 3));
    return out;
  },
  stripLoadGrip: () => vehicle.stripLoadGrip(shares(), around(0.5, 1), around(0.5, 1), around(0.5, 1), around(-0.1, 1)),
  tippingMoment: (i) => computeOverturningMomentNm(around(-100, 12000), around(-15000, 15000), within(0.1, 0.45), i % 2 === 0 ? 1 : -1, shares(), around(-10, 300000), around(0, 0.6)),

  stepFlash: () => {
    const flash = strips(-5, 80);
    const mean = stepBandFlashTemps(flash, shares(), around(-100, 150000), around(0, 3), around(-5, 95), around(-0.1, 1.2), around(0, 1.6), around(0, 0.01));
    return [...flash, mean];
  },
  overheatedGrip: () => evaluateDryOverheatGrip(strips(40, 180), strips(0, 60), strips(40, 160), shares(), around(70, 120), around(-0.1, 1.5)),
  rollingHeatShare: () => vehicle.rollingHeatLoss(around(0, 200), around(50, 120)),
  wearAtTemperature: () => vehicle.wearTemperatureFactor(around(0, 200), around(50, 120)),
  heatHistoryGrip: () => vehicle.heatHistoryGrip(around(-100, 2e6), around(0, 0.01)),

  wornGrip: () => wearGripMultiplier(around(-0.2, 1.2)),
  treadDirt: (i) => advanceTreadDirt(around(0, 1), SURFACES[i % 7], around(-5, 95), around(0, 0.1), around(-0.2, 1.2)),
  beltGrowth: () => tyreCentrifugalGrowthM(around(-600, 600)),
  radiusLoss: () => {
    const wear = treadWear();
    const out = evaluateFlatSpotGeometry(around(0, 0.1), around(-20, 20), around(-300, 300), wear, around(0.1, 0.4), around(0, 0.2), createFlatSpotSample());
    return [out.radiusDropM, out.radiusDropRateMs];
  },
  flatSpotShake: () => vehicle.flatSpotThumpNm(around(0, 0.1), around(-20, 20), around(-300, 300), load(), treadWear()),

  carSlip: () => {
    const s = slip.axleSlip(wheel(), wheel(), wheel(), wheel());
    return [s.frontSlipDeg, s.frontNdSlip, s.rearNdSlip, s.totalNdSlip, s.brakeNdSlip, s.frontSlipRatioAbs, Number(s.frontOnRoad), Number(s.frontGrounded)];
  },
  slipMargins: () => [slip.keyboardThrottleSlipAllowance(around(0, 300), around(-0.2, 1.2)), slip.keyboardBrakeSlipMargin(around(-0.2, 1.2))],

  groundUnder: (i) => {
    const ground = madeUpGround(i);
    const out = createGroundHit();
    out.height = -99;
    const angle = within(-4, 4);
    const found = queryContactPatch(
      ground, within(-3, 3), within(-3, 3), within(0, 4), Math.sin(angle), Math.cos(angle),
      within(-0.005, 0.25), within(0.05, 0.2), within(0.13, 0.4), within(0.05, 0.6), out
    );
    return [Number(found), out.height, out.nx, out.ny, out.nz, out.grip];
  },

  brushPeakSlip: (i) => brush.brushPeakSlipTan(brushOf(i), load(), around(0.2, 1.2), around(0.5, 1.5)),
  brushForces: (i) => {
    const out = { fx: 0, fy: 0, slipNorm: 0 };
    brush.brushForces({ ...brushOf(i), exponent: BRUSH_EXPONENTS[i % 3] }, around(-1.2, 1.2), around(-0.8, 0.8), around(0.03, 0.3), out);
    return [out.fx, out.fy, out.slipNorm];
  },
  brushStiffness: (i) => brush.brushSlipStiffness(brushOf(i), around(0.03, 0.3)),
  brushRelaxation: (i) => brush.brushRelaxationLength(brushOf(i), load(), around(-0.1, 2)),
  brushSpeedGrip: (i) => [brush.brushSpeedGrip(brushOf(i), around(0, 60)), brush.brushSpeedGrip(brushOf(i), around(0, 60), around(0, 6))],

  grip: (i) => tyres[i % tyres.length].thermal.evaluate(around(-20, 250)),
  springRate: (i) => tyres[i % tyres.length].pressureSpring.evaluate(around(0, 60)),
  camberGrip: (i) => tyres[i % tyres.length].camberLut?.evaluate(around(-8, 8)) ?? 0,
  wearGrip: (i) => tyres[i % tyres.length].wearCurve?.evaluate(around(0, 40)) ?? 0,
  friction: (i) => [vehicle.tyrePeakMu(tyres[i % tyres.length], load(), "y"), vehicle.tyrePeakMu(tyres[i % tyres.length], load(), "x")],
  stiffness: (i) => vehicle.tyreCorneringStiffnessLoadFactor(tyres[i % tyres.length], load()),
  peakSlipAt: (i) => vehicle.tyrePeakSlipTan(tyres[i % tyres.length], load()),
  magicForces: (i) => {
    const t = tyres[i % tyres.length];
    const out = { fx: 0, fy: 0, sx: 0, sy: 0 };
    vehicle.combinedSlipForces(t, t.data.modelData, around(-4, 4), around(-4, 4), out);
    return [out.fx, out.fy, out.sx, out.sy];
  },
  pressureGrip: (i) => vehicle.tyrePressureGrip(tyres[i % tyres.length].data.pressureData, around(5, 45)),
  warmStiffness: (i) => vehicle.tyreCarcassStiffnessFactor(tyres[i % tyres.length].data.thermalData, around(0, 200)),

  /** The curves of docs/physics (scripts/physics/physics-report.ts): a tyre at its best, at 50 m/s */
  sidewaysForce: (i) => {
    const { data, thermal, brush: t, ...rest } = TYRES[Object.keys(TYRES)[i % 13]];
    const [fz, degrees] = [within(500, 12000), within(0, 15)];
    const [low, high] = data.thermalData.optimalTempC;
    const grip = thermal.evaluate(0.5 * (low + high)) * vehicle.tyrePressureGrip(data.pressureData, data.pressureData.optimalPsi);
    const tan = Math.tan(degrees * (Math.PI / 180));
    const out = { fx: 0, fy: 0, slipNorm: 0 };
    brush.brushForces(t!, 0, tan, brush.brushPeakSlipTan(t!, fz, grip, 1), out);
    return vehicle.tyrePeakMu({ data, ...rest }, fz, "y") * grip * brush.brushSpeedGrip(t!, 50 * tan) * fz * out.fy;
  },
});
