/**
 * The engineer's garage as the web version has it, for `tests/setup_test.cpp`: saved setups as it reads them back
 * (`loadChassisSetup`, `loadTyreSetup`), the Scirocco's setup sheet (each row's value, what setting it writes, the whole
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
import { VW_SCIROCCO_SIM_PROFILE } from "../../src/lib/sim/road/VwSciroccoSim";
import { CHASSIS_LIMITS, type ChassisSetup, DEFAULT_CHASSIS_SETUP, type GarageTuner, loadChassisSetup } from "../../src/lib/sim/car-setup";
import { clampChassisToCarSheet, clampSetupToSheet, setupSheet, type SetupState } from "../../src/lib/sim/setup-sheet";
import { loadTyreSetup, TYRE_SETUP_LIMITS } from "../../src/lib/sim/tyre-setup";
import type { TyreSetup } from "../../src/types/f1";
import { getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";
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

/** The Scirocco's sheet over made-up setups */
function sheets() {
  const out = [];
  for (let i = 0; i < 250; i++) {
    const own = someTyreSetup();
    const sheet = setupSheet(MODEL, TYRE_SETUP_LIMITS[MODEL], own);
    const rows = garageTables(MODEL).sheet.flatMap((g) => g.params);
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
    const clamped = clampSetupToSheet(MODEL, state, TYRE_SETUP_LIMITS[MODEL], own);
    out.push({
      own: tyreValues(own),
      chassis: CHASSIS_FIELDS.map((k) => state.chassis[k]),
      tyres: tyreValues(state.tyre),
      tuner: tunerValues(state.tuner),
      values,
      sets,
      clamped: { chassis: CHASSIS_FIELDS.map((k) => clamped.chassis[k]), tyres: tyreValues(clamped.tyre), tuner: tunerValues(clamped.tuner) },
      chassisClamped: (() => {
        const c = clampChassisToCarSheet(MODEL, state.chassis);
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
    frontHeight: config.aero.front_target_height,
    rearHeight: config.aero.rear_target_height,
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
  });
  tyreValues(t).forEach((x, i) => (out[`tyres.${TYRE_FIELDS[i]}`] = x));
  v.wheels.forEach((w, i) => {
    Object.assign(out, { [`wheel${i}.staticHubDist`]: w.staticHubDist, [`wheel${i}.springPreload`]: w.springPreload, [`wheel${i}.coldPressure`]: w.coldPressurePsi, [`wheel${i}.pressure`]: w.pressurePsi });
  });
  return out;
}

function cars() {
  const track = pad();
  const out = [];
  for (const car of Object.keys(CARS))
    for (let i = 0; i < 50; i++) {
      const sim = new F12026CarSim(track, null, CARS[car]);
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
        if (tyres) sim.setTyreSetup(tyres);
        if (chassis) sim.applyChassisSetup(chassis);
        const grid = some(0.3);
        if (grid) sim.resetToStartGrid(false);
        return { ...(tyres ? { tyres: tyreValues(tyres) } : {}), ...(chassis ? { chassis: CHASSIS_FIELDS.map((key) => chassis[key]) } : {}), grid, then: readings(sim) };
      });
      out.push({ car, steps });
    }
  return out;
}

const names = Object.keys(readings(new F12026CarSim(pad(), null, VW_SCIROCCO_SIM_PROFILE)));
console.log(JSON.stringify({
  chassisFields: CHASSIS_FIELDS,
  names,
  odd: { ...ODD, tables: { startFuelKg: 22, garage: garageTables(MODEL) } },
  saved: saved(),
  sheets: sheets(),
  cars: cars().map(({ car, steps }) => ({ car, steps: steps.map(({ then, ...s }) => ({ ...s, then: names.map((n) => then[n]) })) })),
}));
