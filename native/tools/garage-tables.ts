/**
 * The engineer's garage tables of one of the web version's cars, for the car's file (`tables.garage`): its fuel load,
 * steering ratio and wing clicks (`car-setup.ts`) and its setup sheet (`setup-sheet.ts`), with the sheet's English
 * words. The native version reads them in `content/car_file.cpp`.
 */
import { CHASSIS_LIMITS, type ChassisSetup, DEFAULT_CHASSIS_SETUP, FUEL_KG_PER_L, FUEL_LOAD, STEER_RATIO_BASE, WING_CLICK_DEG } from "../../src/lib/sim/car-setup";
import { setupSheet, type SetupParam, type SetupState } from "../../src/lib/sim/setup-sheet";
import { TYRE_SETUP_LIMITS } from "../../src/lib/sim/tyre-setup";
import type { VehicleModelId } from "../../src/types/f1";
import { OLD_TC_LEVEL_ON_SCALE } from "../../src/lib/sim/tc-levels";
import { OLD_ABS_LEVEL_ON_SCALE } from "../../src/lib/sim/abs-levels";
import { vehicleModelSpec } from "../../src/lib/cars/vehicle-models";
import { factoryProAids } from "../../src/lib/sim/effective-assists";
import { hasOneAeroPackage } from "../../src/lib/sim/aero-package";

/** The dials a setup sheet can show, in the order the native version numbers them (`TunerDial`) */
export const TUNER_DIALS = ["tcLevel", "tc2Level", "tcSlipAngleLevel", "absLevel", "brakeBiasPct", "brakeMigrationPct", "diffEntry", "diffMid", "diffExit", "engineMap", "motorDeployKw", "regenKw"];
/** Its tyre values, in the order of `TyreSetupField` */
export const TYRE_FIELDS = ["psiFL", "psiFR", "psiRL", "psiRR", "camberFront", "camberRear"];
const CHASSIS_FIELDS = Object.keys(CHASSIS_LIMITS) as (keyof ChassisSetup)[];

/** How the sheet shows a chassis offset: its value is `base` + offset × this (`chassisParam`'s `perUnit`) */
function perUnit(p: SetupParam, key: keyof ChassisSetup): number {
  const at = (offset: number): number => p.get({ chassis: { ...DEFAULT_CHASSIS_SETUP, [key]: offset }, tyre: TYRE, tuner: {} } as SetupState);
  // Measured far out, then as the fraction it is (the sheet's own are 1 / 1.5, 1 / 5, b / 100): the same double as
  // the web's, which a value read back to 4 places isn't
  const rough = (at(1e6) - at(0)) / 1e6;
  for (let d = 1; d <= 1000; d++) {
    const n = Math.round(rough * d);
    if (Math.abs(n / d - rough) < 1e-9) return n / d;
  }
  return rough;
}
/** An anti-roll bar's row in whole clicks: a single-seater's is a dial like the others */
function isClicked(p: ReturnType<typeof setupSheet>[number]["params"][number]): boolean {
  if (p.id !== "arbFrontPct" && p.id !== "arbRearPct") return false;
  const state = { chassis: { ...DEFAULT_CHASSIS_SETUP }, tyre: TYRE, tuner: {} } as Parameters<typeof p.set>[0];
  return p.set(state, 11.4).chassis[p.id] === p.set(state, 11).chassis[p.id];
}
/** A tyre setup only for reading the sheet: each car brings its own defaults, the bases of the tyre rows */
const TYRE = { coldPressurePsi: { fl: 25, fr: 25, rl: 25, rr: 25 }, camberDeg: { front: -1, rear: -1 } };

/** The garage's tables (`car-setup.ts`) and the car's setup sheet (`setup-sheet.ts`) with its English words */
export function garageTables(car: VehicleModelId) {
  const fuel = FUEL_LOAD[car];
  const spec = vehicleModelSpec(car);
  const sheet = setupSheet(car, TYRE_SETUP_LIMITS[car], TYRE).map((group) => ({
    id: group.id,
    label: group.label,
    short: group.short,
    extras: group.extras ?? [],
    params: group.params.map((p) => {
      const kind =
        p.writes === "tuner" ? "tuner" : p.writes === "tyre" ? "tyre" : p.id === "tyreBlankets" ? "blankets" : isClicked(p) ? "antiRollBar" : "chassis";
      const list = kind === "tuner" ? TUNER_DIALS : kind === "tyre" ? TYRE_FIELDS : CHASSIS_FIELDS;
      const field = list.indexOf(p.id);
      if (field < 0) throw new Error(`${p.id}: not a ${kind} field the native version knows`);
      return {
        id: p.id,
        label: p.label,
        kind,
        field,
        min: p.min,
        max: p.max,
        step: p.step,
        ...(kind === "tyre" ? {} : { base: p.base }),
        ...(kind === "chassis" ? { perUnit: perUnit(p, p.id as keyof ChassisSetup) } : {}),
        toggle: p.toggle ?? false,
        invert: p.invert ?? false,
        more: p.fx.more,
        less: p.fx.less,
        // What the row shows at each value on its grid, from min by step
        texts: Array.from({ length: Math.round((p.max - p.min) / p.step) + 1 }, (_, k) => p.format(Number((p.min + k * p.step).toFixed(6)))),
      };
    }),
  }));
  return {
    fuelKg: [fuel.minKg, fuel.defaultKg, fuel.maxKg],
    fuelKgPerLitre: FUEL_KG_PER_L,
    steerRatio: STEER_RATIO_BASE[car],
    wingClickDeg: [WING_CLICK_DEG[car].front, WING_CLICK_DEG[car].rear],
    // A saved TC or ABS level from before the scales (a preset without `tcScale`, `absScale`) on this one
    oldTcLevels: OLD_TC_LEVEL_ON_SCALE[car],
    oldAbsLevels: OLD_ABS_LEVEL_ON_SCALE[car],
    // The aids the car raced with: the only ones it can have on the Pro preset
    racedTc: factoryProAids(car).tc,
    racedAbs: factoryProAids(car).abs,
    // The garage's extras: a car on one tyre names it; one with a single aero package offers no choice
    ...(spec.onlyTyre ? { onlyTyre: spec.onlyTyre } : {}),
    oneAeroPackage: spec.simProfile ? hasOneAeroPackage(spec.simProfile.aeroPackagesDeg) : true,
    sheet,
  };
}

