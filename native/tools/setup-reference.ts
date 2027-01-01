/**
 * The engineer's garage as the web version has it, for `tests/setup_test.cpp`: saved setups as it reads them back
 * (`loadChassisSetup`, `loadTyreSetup`), the Scirocco's and the R33's setup sheets (each row's value, what setting it writes, the whole
 * setup clamped to the sheet), and cars with made-up setups put on them (the car's data and the values the setup
 * sets, after each of three setups in a row). From the repository's root:
 *
 *   npx tsx native/tools/setup-reference.ts > native/tests/setup_reference.json
 *
 * Drives with setups are in `driven-car-reference.ts`.
 */
import { readFileSync } from "node:fs";
import path from "node:path";
import { F12026CarSim, type CarSimProfile } from "../../src/lib/sim/f12026-car/F12026CarSim";
import { AMG_GT3_SIM_PROFILE } from "../../src/lib/sim/gt3/AmgGt3Sim";
import { LC26_SIM_PROFILE } from "../../src/lib/sim/f12026-car/Lc26Sim";
import { LC_GT3_SIM_PROFILE } from "../../src/lib/sim/gt3/LcGt3Sim";
import { LC25_SIM_PROFILE } from "../../src/lib/sim/f12025-car/Lc25Sim";
import { LC_LMDH_SIM_PROFILE } from "../../src/lib/sim/proto/LcLmdhSim";
import { NISSAN_R32_SIM_PROFILE } from "../../src/lib/sim/classic/NissanR32Sim";
import { NISSAN_R33_SIM_PROFILE } from "../../src/lib/sim/classic/NissanR33Sim";
import { VW_SCIROCCO_SIM_PROFILE } from "../../src/lib/sim/road/VwSciroccoSim";
import { aeroPackageEffect } from "../../src/lib/sim/aero-package";
import { WING_CLICK_DEG, CHASSIS_LIMITS, type ChassisSetup, DEFAULT_CHASSIS_SETUP, type GaragePreset, type GarageTuner, loadChassisSetup, loadGaragePresets, saveGaragePresets } from "../../src/lib/sim/car-setup";
import { clampChassisToCarSheet, clampSetupToSheet, setupSheet, type SetupState } from "../../src/lib/sim/setup-sheet";
import { loadTyreSetup, TYRE_SETUP_LIMITS } from "../../src/lib/sim/tyre-setup";
import type { LiveTunerPatch, TyreSetup, VehicleModelId } from "../../src/types/f1";
import { getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";
import { AID_DIALS, forgetAidLevels, loadAidLevels, saveAidLevels } from "../../src/lib/sim/player-aids";
import { bonnevilleProfile } from "./trace-recorder/scenarios";
import { garageTables, TUNER_DIALS, TYRE_FIELDS } from "./garage-tables";

const ROOT = path.resolve(__dirname, "../..");
const MODEL = "vw-scirocco-gtx";
const CHASSIS_FIELDS = Object.keys(CHASSIS_LIMITS) as (keyof ChassisSetup)[];

/** The browser's storage, which the web's garage reads its saved setups from */
const stored = new Map<string, string>();
const storage = { getItem: (key: string) => stored.get(key) ?? null, setItem: (key: string, value: string) => void stored.set(key, value), removeItem: (key: string) => void stored.delete(key) };
Object.assign(globalThis, { localStorage: storage, window: { localStorage: storage } });

/** Chance from a fixed seed (mulberry32) */
let seed = 20261220;
function chance(): number {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 2 ** 32;
}
const between = (a: number, b: number) => a + (b - a) * chance();
const pick = <T>(list: readonly T[]): T => list[Math.floor(chance() * list.length)];
const some = (share: number) => chance() < share;
const rounded = (x: number, digits: number) => Number(x.toFixed(digits));

/** A number for an offset: in its range, on or between its steps, at its ends, past them or far past */
function offsetFor(key: keyof ChassisSetup): number {
  const r = CHASSIS_LIMITS[key];
  if (some(0.1)) return pick([r.min, r.max, 0]);
  if (some(0.1)) return rounded(between(r.min * 3 - 5, r.max * 3 + 5), 3);
  if (some(0.05)) return pick([1e300, -1e300, 5e-324, -100, -100.0001, -99.9999, -99.9999995, -150, 0.0005, -0.0005, r.step / 2, -r.step / 2]);
  if (some(0.4)) return Math.round(between(r.min, r.max) / r.step) * r.step;
  return rounded(between(r.min, r.max), pick([1, 2, 3, 6]));
}

/** What a saved setup's text may hold: offsets, other values, the old dampers' keys, other words */
function savedChassis(): unknown {
  if (some(0.04)) return pick([5, "setup", null, [], true, [1, 2]]);
  const out: Record<string, unknown> = {};
  for (const key of CHASSIS_FIELDS) {
    if (!some(0.4)) continue;
    out[key] = some(0.9) ? offsetFor(key) : pick(["5", null, true, {}, [3], "", "NaN"]);
  }
  if (some(0.2)) out.bumpPct = some(0.8) ? offsetFor("bumpFrontPct") : "10";
  if (some(0.2)) out.reboundPct = offsetFor("reboundRearPct");
  if (some(0.1)) out.somethingElse = 7;
  return out;
}

function savedTyres(): unknown {
  if (some(0.05)) return pick([5, "x", null, [], {}]);
  const psi = () => (some(0.9) ? rounded(between(5, 60), pick([0, 1, 2, 5])) : pick([null, "30", true]));
  const pressures = some(0.15) ? { front: psi(), rear: psi() } : some(0.05) ? pick([null, 30, "p"]) : { fl: psi(), fr: psi(), rl: psi(), rr: psi() };
  const camber = () => (some(0.95) ? rounded(between(-6, 2), pick([1, 2, 4])) : pick([null, "-1"]));
  const cambers = some(0.05) ? pick([null, -1, {}]) : { front: camber(), rear: camber() };
  return some(0.03) ? { coldPressurePsi: pressures } : some(0.03) ? { camberDeg: cambers } : { coldPressurePsi: pressures, camberDeg: cambers };
}

/** Saved setups read back, broken JSON among them */
function saved() {
  const chassis = Array.from({ length: 800 }, () => {
    const text = some(0.03) ? pick(["{", "", "not json", "{\"springFrontPct\": 3,}"]) : JSON.stringify(savedChassis());
    stored.set(`lc.garage.chassis.${MODEL}`, text);
    const read = loadChassisSetup(MODEL);
    return { text, read: CHASSIS_FIELDS.map((k) => read[k]) };
  });
  const tyres = Array.from({ length: 500 }, () => {
    const text = some(0.03) ? pick(["{", "", "nope"]) : JSON.stringify(savedTyres());
    stored.set(`bugesera.tyreSetup.${MODEL}`, text);
    const read = loadTyreSetup(MODEL);
    return { text, read: read && tyreValues(read) };
  });
  return { chassis, tyres };
}

function tyreValues(t: TyreSetup): number[] {
  const p = t.coldPressurePsi;
  return [p.fl, p.fr, p.rl, p.rr, t.camberDeg.front, t.camberDeg.rear];
}
function someTyreSetup(): TyreSetup {
  const psi = () => rounded(between(12, 50), pick([0, 1, 2]));
  return { coldPressurePsi: { fl: psi(), fr: psi(), rl: psi(), rr: psi() }, camberDeg: { front: rounded(between(-4, 1), 2), rear: rounded(between(-3, 1), 2) } };
}
function someChassis(share: number): ChassisSetup {
  const out = { ...DEFAULT_CHASSIS_SETUP };
  for (const key of CHASSIS_FIELDS) if (some(share)) out[key] = offsetFor(key);
  return out;
}
function someTuner(): GarageTuner {
  const out: Record<string, number> = {};
  for (const dial of TUNER_DIALS) if (some(0.4)) out[dial] = some(0.5) ? Math.round(between(-3, 16)) : rounded(between(-3, 90), 4);
  return out as GarageTuner;
}
const tunerValues = (t: GarageTuner) => TUNER_DIALS.map((d) => (t as Record<string, number | undefined>)[d] ?? null);

/** A car's sheet over made-up setups */
function sheets(model: "vw-scirocco-gtx" | "nissan-r33-jgtc" | "nissan-r32-jtcc" | "amg-gt3" | "lc-gt3" | "lc-lmdh" | "lc25" | "lc26" = MODEL, count = 250) {
  const out = [];
  for (let i = 0; i < count; i++) {
    const own = someTyreSetup();
    const sheet = setupSheet(model, TYRE_SETUP_LIMITS[model], own);
    const rows = garageTables(model).sheet.flatMap((g) => g.params);
    const state: SetupState = { chassis: someChassis(0.5), tyre: someTyreSetup(), tuner: someTuner() };
    const params = sheet.flatMap((g) => g.params);
    // The value each row shows, and what setting it to a made-up value writes
    const values = params.map((p) => p.get(state));
    const sets = params.map((p, k) => {
      const value = some(0.3) ? pick([p.min, p.max, p.base, p.min - p.step, p.max + p.step]) : some(0.5) ? Math.round(between(p.min - 3, p.max + 3)) : rounded(between(p.min - 3, p.max + 3), pick([1, 2, 4]));
      const after = p.set(state, value);
      const row = rows[k];
      const written = row.kind === "tuner" ? (after.tuner as Record<string, number>)[TUNER_DIALS[row.field]] : row.kind === "tyre" ? tyreValues(after.tyre)[row.field] : after.chassis[CHASSIS_FIELDS[row.field]];
      return [value, written];
    });
    const clamped = clampSetupToSheet(model, state, TYRE_SETUP_LIMITS[model], own);
    // What each row shows of a setup in the sheet, as the garage only holds those
    const texts = params.map((p) => p.format(p.get(clamped)));
    out.push({
      own: tyreValues(own),
      chassis: CHASSIS_FIELDS.map((k) => state.chassis[k]),
      tyres: tyreValues(state.tyre),
      tuner: tunerValues(state.tuner),
      values,
      texts,
      sets,
      clamped: { chassis: CHASSIS_FIELDS.map((k) => clamped.chassis[k]), tyres: tyreValues(clamped.tyre), tuner: tunerValues(clamped.tuner) },
      chassisClamped: (() => {
        const c = clampChassisToCarSheet(model, state.chassis);
        return CHASSIS_FIELDS.map((k) => c[k]);
      })(),
    });
  }
  return out;
}

// ---- Cars with setups on

/**
 * A car as a mod may make it: pressures stated at another temperature, its own ranges, bars that come off, a bump
 * stop that the garage can take to its least, wishbones in front and third springs on both axles
 */
const ODD = structuredClone(VW_SCIROCCO_SIM_PROFILE) as CarSimProfile;
Object.assign(ODD, { id: "odd-garage", model: MODEL, setupPressureRefC: 24, coldPsiRange: [22, 36], frontCamberRange: [-2.5, -0.5], rearCamberRange: [-1.5, 0] });
ODD.config.suspensions.front.allowNoArb = true;
ODD.config.suspensions.rear.allowNoArb = true;
ODD.config.suspensions.front.bumpStop.range = 0.009;
{
  // Each axle's own: the web's data shares one third spring and its dampers between both, as a mod's file never does
  const s = ODD.config.suspensions;
  s.front.type = "SuspensionType_DoubleWishbone";
  s.front.heave = { ...s.front.heave, rate: 30000, gap: 0, packerGap: 0.02, packerRate: 150000 };
  s.rear.heave = { ...s.rear.heave, rate: 42000, gap: 0.012, packerGap: 0.008, packerRate: 180000 };
  s.dampers_controller.front.heave = { slow_bump: 2100, fast_bump: 1300, slow_rebound: 3400, fast_rebound: 2500 };
  s.dampers_controller.rear.heave = { slow_bump: 2600, fast_bump: 1700, slow_rebound: 3900, fast_rebound: 2800 };
}
const CARS: Record<string, CarSimProfile> = { [MODEL]: VW_SCIROCCO_SIM_PROFILE, bonneville: bonnevilleProfile(), odd: ODD };

function pad() {
  const raw = JSON.parse(readFileSync(path.join(ROOT, "test-content/tracks/test_pad/track_data.json"), "utf8"));
  setActiveTrack("test_pad", raw as RawTrackJson);
  return getActiveTrackData();
}

type Axle = "front" | "rear";
/** What a setup changes, by name: the car's data, and what the car keeps beside it */
function readings(sim: F12026CarSim): Record<string, number> {
  const config = (sim as unknown as { config: CarSimProfile["config"] }).config;
  const v = sim.vehicle;
  const links = (v as unknown as { frontSuspHardpoints: Record<"tyreTop" | "tyreBottom" | "carTopFront" | "carTopRear", number[]> }).frontSuspHardpoints;
  const out: Record<string, number> = {};
  for (const axle of ["front", "rear"] as Axle[]) {
    const s = config.suspensions[axle];
    const d = config.suspensions.dampers_controller[axle];
    Object.assign(out, {
      [`${axle}.wheelRate`]: s.springs.wheel_rate,
      [`${axle}.arb`]: s.arb,
      [`${axle}.bumpStopRate`]: s.bumpStop.rate,
      [`${axle}.bumpStopRange`]: s.bumpStop.range,
      [`${axle}.packerGap`]: s.bumpStop.packerGap ?? 0,
      [`${axle}.camber`]: s.staticCamber,
      [`${axle}.slowBump`]: d.base.slow_bump,
      [`${axle}.fastBump`]: d.base.fast_bump,
      [`${axle}.slowRebound`]: d.base.slow_rebound,
      [`${axle}.fastRebound`]: d.base.fast_rebound,
    });
    // Only a wishbone suspension has a third spring
    const third = s.type.includes("DoubleWishbone");
    for (const [name, value] of [
      ["heaveRate", s.heave.rate],
      ["heavePackerGap", s.heave.packerGap],
      ["heaveSlowBump", d.heave.slow_bump],
      ["heaveFastBump", d.heave.fast_bump],
      ["heaveSlowRebound", d.heave.slow_rebound],
      ["heaveFastRebound", d.heave.fast_rebound],
    ] as const)
      out[`${axle}.${name}`] = third ? value : NaN;
  }
  const t = sim.getTyreSetup();
  Object.assign(out, {
    brakeTorque: config.brakes.maxTorqueNm,
    diffPreload: config.differential.settings.preload,
    diffPower: config.differential.settings.power,
    diffCoast: config.differential.settings.coast,
    finalDrive: config.gearbox.finalDrive,
    couplingMost: config.awd?.centre.maxTorqueNm ?? NaN,
    couplingSlope: config.awd?.centre.rampNmPerRadS ?? NaN,
    wastegate: config.engine.turbo ? v.turboWastegateScale : 1,
    frontTrack: config.chassis.trackWidthFront,
    rearTrack: config.chassis.trackWidthRear,
    upperBall: links.tyreTop[2],
    upperFront: links.carTopFront[2],
    upperRear: links.carTopRear[2],
    lowerBall: links.tyreBottom[2],
    frontHeight: config.aero.front_target_height,
    rearHeight: config.aero.rear_target_height,
    frontWing: config.aero.wings.find((w) => w.name === "FRONT_WING")?.angleDeg ?? NaN,
    rearWing: config.aero.wings.find((w) => w.name === "REAR_WING")?.angleDeg ?? NaN,
    lock: v.maxSteerRad,
    frontToe: v.staticToeRad.front,
    rearToe: v.staticToeRad.rear,
    engineBraking: v.engineBrakingScale,
    frontDucts: v.brakeDuctScale.front,
    rearDucts: v.brakeDuctScale.rear,
    blankets: v.tyreBlankets === null ? -1 : Number(v.tyreBlankets),
    rideHeight: v.rideHeightOffsetM,
    fuel: v.fuelMassKg,
    mass: v.totalMassKg,
    brakeSteps: v.ebbUser,
    migration: v.liveBrakeMigrationAmount,
    engineMap: v.engineMap,
    frontDuctSteps: v.coolingSteps.brakeDuctFront,
    rearDuctSteps: v.coolingSteps.brakeDuctRear,
    radiatorSteps: v.coolingSteps.radiator,
    ratios: config.gearbox.ratios.reduce((sum, r, i) => sum + r * (i + 1), config.gearbox.reverse),
    slideLevel: sim.profile.tcSlipAngleDial ? sim.tcSlipAngleLevel : NaN,
  });
  // The dials as the garage reads them back
  const tuner = sim.getLiveTunerState();
  for (const dial of ["tcLevel", "tc2Level", "absLevel", "brakeBiasPct", "brakeMigrationPct", "engineMap", "motorDeployKw", "regenKw", "diffEntry", "diffMid", "diffExit"] as const)
    // A differential without these dials tells of them too
    out[`tuner.${dial}`] = (dial.startsWith("diff") && !sim.profile.cockpitDiff ? undefined : tuner[dial]) ?? NaN;
  tyreValues(t).forEach((x, i) => (out[`tyres.${TYRE_FIELDS[i]}`] = x));
  v.wheels.forEach((w, i) => {
    Object.assign(out, { [`wheel${i}.staticHubDist`]: w.staticHubDist, [`wheel${i}.springPreload`]: w.springPreload, [`wheel${i}.mount`]: w.hardpoint.x, [`wheel${i}.coldPressure`]: w.coldPressurePsi, [`wheel${i}.pressure`]: w.pressurePsi });
  });
  return out;
}

const AERO_PACKAGES = ["low_downforce", "balanced", "high_downforce"] as const;
const COMPOUNDS = ["soft", "medium", "hard", "intermediate", "wet"] as const;
function cars(from: Record<string, CarSimProfile>, withPackages = false) {
  const track = pad();
  const out = [];
  for (const car of Object.keys(from))
    for (let i = 0; i < 50; i++) {
      const sim = new F12026CarSim(track, null, from[car]);
      sim.resetToStartGrid(false);
      const steps = Array.from({ length: 3 }, (_, k) => {
        // Now and then only one part, or none, to see what stays
        const tyres = k === 0 || some(0.5) ? someTyreSetup() : undefined;
        // One that isn't a number stays as it was (JSON writes it as null)
        if (tyres && some(0.25)) {
          const which = Math.floor(between(0, 6));
          if (which < 4) tyres.coldPressurePsi[(["fl", "fr", "rl", "rr"] as const)[which]] = NaN;
          else tyres.camberDeg[which === 4 ? "front" : "rear"] = NaN;
        }
        const chassis = k === 0 || some(0.7) ? someChassis(some(0.5) ? 0.2 : 0.7) : undefined;
        // The electronics' dials, as the garage turns them
        const dials = some(0.6) ? someTuner() : undefined;
        if (tyres) sim.setTyreSetup(tyres);
        if (chassis) sim.applyChassisSetup(chassis);
        if (dials) sim.setLiveTuner(dials as LiveTunerPatch);
        const aero = withPackages && some(0.6) ? pick(AERO_PACKAGES) : undefined;
        if (aero) sim.aeroPreset = aero;
        const compound = withPackages && some(0.4) ? pick(COMPOUNDS) : undefined;
        if (compound) sim.tireCompound = compound;
        const grid = some(0.3);
        if (grid) sim.resetToStartGrid(false);
        return {
          ...(tyres ? { tyres: tyreValues(tyres) } : {}),
          ...(chassis ? { chassis: CHASSIS_FIELDS.map((key) => chassis[key]) } : {}),
          ...(dials ? { tuner: tunerValues(dials) } : {}),
          ...(aero ? { aero } : {}),
          ...(compound ? { compound } : {}),
          grid,
          then: readings(sim),
        };
      });
      out.push({ car, steps });
    }
  return out;
}

/** A saved dial: a level, a share, out of range, or not a number */
const savedDial = () => (some(0.85) ? (some(0.6) ? Math.round(between(-2, 14)) : rounded(between(-5, 90), pick([1, 3]))) : pick([null, "5", true]));

/** One saved setup as a player's browser may hold it: whole, from before the scales, or damaged */
function savedPreset(): unknown {
  if (some(0.05)) return pick([null, 3, "setup", [], { id: "a" }, { name: 7 }]);
  const tuner: Record<string, unknown> = {};
  for (const dial of TUNER_DIALS) if (some(0.5)) tuner[dial] = savedDial();
  if (some(0.1)) tuner.ersMode = "BAL";
  const preset: Record<string, unknown> = {
    id: some(0.95) ? Math.floor(between(1e11, 1e12)).toString(36) : 42,
    name: pick(["Setup 1", "Monza low", "wet", "", "Quali “fast”"]),
    savedAt: Math.floor(between(1.7e12, 1.8e12)),
    vehicle: pick([MODEL, "amg-gt3"]),
    chassis: savedChassis(),
    tyre: some(0.9) ? savedTyres() : undefined,
    compound: pick(["soft", "medium", "hard"]),
    aero: pick(["balanced", "low_downforce"]),
    tuner: some(0.92) ? tuner : pick([null, 4, "x"]),
  };
  if (some(0.6)) preset.tcScale = some(0.9) ? 2 : 1;
  if (some(0.6)) preset.absScale = some(0.9) ? 2 : "2";
  if (some(0.1)) preset.notes = "kept as it was";
  return preset;
}

/** The dials as JSON can hold them: missing as null, not a number as the text "NaN" */
const dialsOf = (t: unknown) => TUNER_DIALS.map((d) => {
  const v = t && typeof t === "object" ? (t as Record<string, unknown>)[d] : undefined;
  return v === undefined ? null : typeof v === "number" ? (Number.isNaN(v) ? "NaN" : v) : "NaN";
});
const tyreNumber = (v: unknown) => (typeof v === "number" ? v : "NaN");

/** Lists of saved setups read as the web reads them, written back, and each loaded onto a made-up setup */
function presets() {
  const out = [];
  for (let i = 0; i < 400; i++) {
    const text = some(0.04) ? pick(["[", "", "{}", "5", "null"]) : JSON.stringify(Array.from({ length: Math.floor(between(0, 7)) }, savedPreset));
    stored.set(`lc.garage.presets.${MODEL}`, text);
    const loaded = loadGaragePresets(MODEL);
    saveGaragePresets(MODEL, loaded);
    const written = stored.get(`lc.garage.presets.${MODEL}`);
    const own = someTyreSetup();
    const current: SetupState = { chassis: someChassis(0.3), tyre: someTyreSetup(), tuner: someTuner() };
    out.push({
      text,
      own: tyreValues(own),
      current: { chassis: CHASSIS_FIELDS.map((k) => current.chassis[k]), tyres: tyreValues(current.tyre), tuner: tunerValues(current.tuner) },
      loaded: loaded.map((x: GaragePreset) => {
        const tyre = x.tyre as unknown;
        const t = tyre && typeof tyre === "object" ? (tyre as { coldPressurePsi?: Record<string, unknown>; camberDeg?: Record<string, unknown> }) : null;
        // As the garage loads it onto the car (`loadPreset`): a damaged one may throw
        let applied: unknown = null;
        try {
          const s = clampSetupToSheet(MODEL, { chassis: x.chassis ?? current.chassis, tyre: x.tyre ?? current.tyre, tuner: { ...current.tuner, ...(x.tuner ?? {}) } }, TYRE_SETUP_LIMITS[MODEL], own);
          applied = { chassis: CHASSIS_FIELDS.map((k) => s.chassis[k]), tyres: tyreValues(s.tyre), tuner: tunerValues(s.tuner) };
        } catch {
          applied = "throws";
        }
        return {
          name: x.name,
          chassis: CHASSIS_FIELDS.map((k) => x.chassis[k]),
          tyres: t ? [t.coldPressurePsi?.fl, t.coldPressurePsi?.fr, t.coldPressurePsi?.rl, t.coldPressurePsi?.rr, t.camberDeg?.front, t.camberDeg?.rear].map(tyreNumber) : null,
          tuner: dialsOf(x.tuner),
          applied,
        };
      }),
      written,
    });
  }
  return out;
}

const ASSIST_PRESETS = ["pro", "semi_pro", "assisted"] as const;
/** Some aid dials, as a player set them or a file holds them */
const someAidDials = () => Object.fromEntries(AID_DIALS.filter(() => some(0.5)).map((d) => [d, savedDial()]));

/** A player's own TC and ABS levels as a browser may hold them: on today's scales, from before them, or damaged */
function savedAids(): unknown {
  if (some(0.05)) return pick([null, 3, "x", [], [{}]]);
  const presets: Record<string, unknown> = {};
  for (const p of [...ASSIST_PRESETS, "other"]) if (some(0.5)) presets[p] = some(0.9) ? someAidDials() : pick([null, 5, []]);
  const out: Record<string, unknown> = { presets: some(0.95) ? presets : pick([null, [], 4]) };
  if (some(0.6)) out.tcScale = some(0.85) ? 2 : pick([1, "2", null]);
  if (some(0.6)) out.absScale = some(0.85) ? 2 : pick([1, "2", null]);
  return out;
}

/** The aid levels kept per car and preset (player-aids.ts): read for each preset, then kept and forgotten in turn */
function aids(model: "vw-scirocco-gtx" | "nissan-r33-jgtc" | "amg-gt3" = MODEL) {
  const key = `lc.garage.aids.${model}`;
  const out = [];
  for (let i = 0; i < 400; i++) {
    const text = some(0.04) ? pick(["{", "", "nope"]) : JSON.stringify(savedAids());
    stored.set(key, text);
    const read = ASSIST_PRESETS.map((p) => dialsOf(loadAidLevels(model, p) ?? {}));
    const steps = [];
    for (let k = 0; k < 3; k++) {
      const preset = pick(ASSIST_PRESETS);
      if (some(0.3)) {
        forgetAidLevels(model, preset);
        steps.push({ preset, forget: true, then: stored.get(key) ?? null });
      } else {
        const levels = someAidDials();
        saveAidLevels(model, preset, levels);
        steps.push({ preset, levels: dialsOf(levels), then: stored.get(key) ?? null });
      }
    }
    out.push({ text, read, steps });
  }
  return out;
}

/** The R33 with other packages, and wing clicks of its own size in the garage's table below */
const WINGED = structuredClone(NISSAN_R33_SIM_PROFILE) as CarSimProfile;
Object.assign(WINGED, { aeroPackagesDeg: { low_downforce: [-3.5, -1.25], balanced: [0.5, 0.25], high_downforce: [1.5, 6] } });

/** Without a map of ride heights: its wings have their own ways with them */
const FLAT = structuredClone(WINGED) as CarSimProfile;
delete FLAT.config.aero.rhMap;
// A floor among them, which no package turns
FLAT.config.aero.wings = [...FLAT.config.aero.wings, { ...structuredClone(FLAT.config.aero.wings[0]), name: "VENTURI_FLOOR" }];
/** What the garage says a package does, with wing clicks on top */
function packageEffects() {
  const out = [];
  for (const [car, profile] of [["nissan-r33-jgtc", NISSAN_R33_SIM_PROFILE], ["winged", WINGED], ["flat", FLAT]] as const)
    for (let i = 0; i < 20; i++) {
      const chassis = someChassis(0.3);
      const click = WING_CLICK_DEG["nissan-r33-jgtc"];
      const trim = { front: chassis.frontWingClicks * click.front, rear: chassis.rearWingClicks * click.rear };
      out.push({ car, chassis: CHASSIS_FIELDS.map((k) => chassis[k]), effects: AERO_PACKAGES.map((p) => aeroPackageEffect(profile.config.aero, profile.aeroPackagesDeg, p, trim)).map((e) => [e.downforceN, e.dragN]) });
    }
  return out;
}

/** What JSON has no NaN for is null */
const listed = (of: ReturnType<typeof cars>) => of.map(({ car, steps }) => ({ car, steps: steps.map(({ then, ...s }) => ({ ...s, then: names.map((n) => then[n]) })) }));
const names = Object.keys(readings(new F12026CarSim(pad(), null, VW_SCIROCCO_SIM_PROFILE)));
console.log(JSON.stringify({
  chassisFields: CHASSIS_FIELDS,
  names,
  odd: { ...ODD, tables: { startFuelKg: 22, garage: garageTables(MODEL) } },
  saved: saved(),
  presets: presets(),
  aids: aids(),
  sheets: sheets(),
  cars: listed(cars(CARS)),
  winged: { ...WINGED, tables: { startFuelKg: 30, garage: garageTables("nissan-r33-jgtc") } },
  flat: { ...FLAT, tables: { startFuelKg: 30, garage: garageTables("nissan-r33-jgtc") } },
  packageEffects: packageEffects(),
  r33Sheets: sheets("nissan-r33-jgtc", 120),
  r33Cars: listed(cars({ "nissan-r33-jgtc": NISSAN_R33_SIM_PROFILE, winged: WINGED }, true)),
  r32Sheets: sheets("nissan-r32-jtcc", 120),
  r32Cars: listed(cars({ "nissan-r32-jtcc": NISSAN_R32_SIM_PROFILE }, true)),
  // Raced with ABS and without traction control: the Pro preset leaves it the one
  r33Aids: aids("nissan-r33-jgtc"),
  gt3Sheets: { "amg-gt3": sheets("amg-gt3", 120), "lc-gt3": sheets("lc-gt3", 120) },
  gt3Cars: listed(cars({ "amg-gt3": AMG_GT3_SIM_PROFILE, "lc-gt3": LC_GT3_SIM_PROFILE }, true)),
  gt3Aids: aids("amg-gt3"),
  lmdhSheets: sheets("lc-lmdh", 120),
  lmdhCars: listed(cars({ "lc-lmdh": LC_LMDH_SIM_PROFILE }, true)),
  lc25Sheets: sheets("lc25", 120),
  lc25Cars: listed(cars({ lc25: LC25_SIM_PROFILE }, true)),
  lc26Sheets: sheets("lc26", 120),
  lc26Cars: listed(cars({ lc26: LC26_SIM_PROFILE }, true)),
  // Which rows each preset shows, by the sheet's pages
  presetRows: [MODEL, "nissan-r33-jgtc", "nissan-r32-jtcc", "amg-gt3", "lc-lmdh", "lc25", "lc26", "f1-2007"].flatMap((car) =>
    ASSIST_PRESETS.map((preset) => ({
      car,
      preset,
      pages: setupSheet(car as VehicleModelId, TYRE_SETUP_LIMITS[car as VehicleModelId], someTyreSetup(), preset).map((g) => [g.id, ...g.params.map((p) => p.id)]),
    })),
  ),
}));
