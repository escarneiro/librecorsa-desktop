/**
 * Shared setups as the web version reads and writes them (`setup-share.ts`), for `tests/share_test.cpp`: codes and
 * JSON pasted or read from a file, good, damaged and made up, decoded; setups built from the player's car; shared
 * setups put on a car. From the repository's root:
 *
 *   npx tsx native/tools/share-reference.ts > native/tests/share_reference.json
 *
 * Inputs are written as UTF-16 (base64 of the code units, little-endian), as JavaScript holds them: a JSON file can't
 * carry a lone surrogate, which a name may have.
 */
import { CHASSIS_LIMITS, type ChassisSetup, DEFAULT_CHASSIS_SETUP, type GarageTuner } from "../../src/lib/sim/car-setup";
import {
  buildSharedSetup,
  decodeSetupShareCode,
  encodeSetupShareCode,
  resolveSetupForCar,
  type SharedCarSetup,
} from "../../src/lib/sim/setup-share";
import { clampTyreSetup, TYRE_SETUP_LIMITS } from "../../src/lib/sim/tyre-setup";
import { VEHICLE_MODEL_IDS, type TyreSetup, type VehicleModelId } from "../../src/types/f1";
import { TUNER_DIALS } from "./garage-tables";

const CHASSIS_FIELDS = Object.keys(CHASSIS_LIMITS) as (keyof ChassisSetup)[];

/** Chance from a fixed seed (mulberry32) */
let seed = 20261221;
function chance(): number {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 2 ** 32;
}
const pick = <T>(list: readonly T[]): T => list[Math.floor(chance() * list.length)];
const maybe = (p: number) => chance() < p;

/** UTF-16 code units, little-endian, in base64 */
function utf16(text: string): string {
  const bytes = Buffer.alloc(text.length * 2);
  for (let i = 0; i < text.length; i++) bytes.writeUInt16LE(text.charCodeAt(i), i * 2);
  return bytes.toString("base64");
}
/** A text as it is, or as `{ utf16 }` when it has a lone surrogate, which JSON can't carry */
function carried(text: string): string | { utf16: string } {
  return text.isWellFormed() ? text : { utf16: utf16(text) };
}
/** The web's own `toBase64Url`, for codes of setups that skipped its parse */
function toBase64Url(text: string): string {
  return Buffer.from(new TextEncoder().encode(text)).toString("base64").replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/g, "");
}

const NAME_PIECES = [
  "Monza low", "  wet  ", "Qualy\u202E", "\u2066iso\u2069", "a\r\nb", "\t", "\u00A0", "\uFEFF", "\u3000x", "🏎️", "😀😀😀",
  "\uD83D", "\uDE00", "é", "Ω", "x".repeat(39), "y".repeat(45), "\u200E\u200F", "\\", "\"", "\u0001", "\u2028", "",
];
function madeName(): unknown {
  if (maybe(0.1)) return pick([42, null, true, ["a"], { a: 1 }]);
  let out = "";
  const n = 1 + Math.floor(chance() * 4);
  for (let i = 0; i < n; i++) out += pick(NAME_PIECES);
  return out;
}

function madeNumber(min: number, max: number): unknown {
  const r = chance();
  if (r < 0.04) return pick(["3", null, true, [], {}]);
  if (r < 0.07) return pick([1e999, -1e999]);
  if (r < 0.1) return -0;
  if (r < 0.2) return pick([min, max, min - 1, max + 1, 0]);
  if (r < 0.3) return Math.round(min + chance() * (max - min));
  if (r < 0.35) return (min - 50) + chance() * (max - min + 100);
  return Number((min + chance() * (max - min)).toFixed(pick([0, 1, 2, 3, 5, 9])));
}

const TUNER_RANGES: Record<string, [number, number]> = {
  tcLevel: [0, 12], tc2Level: [1, 12], tcSlipAngleLevel: [0, 12], absLevel: [0, 12], brakeBiasPct: [45, 80],
  brakeMigrationPct: [0, 6], diffEntry: [1, 12], diffMid: [1, 12], diffExit: [1, 12], engineMap: [1, 5],
  motorDeployKw: [0, 500], regenKw: [0, 500],
};

function madeSetup(): Record<string, unknown> {
  const out: Record<string, unknown> = {};
  if (maybe(0.9)) out.v = maybe(0.95) ? 1 : pick([2, "1", null, 1.5]);
  out.vehicle = maybe(0.93) ? pick([...VEHICLE_MODEL_IDS, "vf26"]) : pick(["bogus", 3, null, "VW-SCIROCCO-GTX", "é"]);
  if (maybe(0.7)) out.name = madeName();
  if (maybe(0.7)) {
    if (maybe(0.04)) out.chassis = pick([null, [], 3, "x"]);
    else {
      const chassis: Record<string, unknown> = {};
      const n = Math.floor(chance() * 14);
      for (let i = 0; i < n; i++) {
        const k = pick(CHASSIS_FIELDS);
        const { min, max } = CHASSIS_LIMITS[k] as { min: number; max: number };
        chassis[k] = (k === "arbFrontPct" || k === "arbRearPct") && maybe(0.2) ? pick([-100, -150, -99.9]) : madeNumber(min, max);
      }
      if (maybe(0.1)) chassis.notAField = 3;
      out.chassis = chassis;
    }
  }
  if (maybe(0.6)) {
    if (maybe(0.05)) out.tyre = pick([null, [], 4]);
    else {
      const psi: Record<string, unknown> = {};
      if (maybe(0.75)) for (const w of ["fl", "fr", "rl", "rr"]) { if (maybe(0.97)) psi[w] = madeNumber(5, 55); }
      if (maybe(0.3)) { psi.front = madeNumber(5, 55); psi.rear = madeNumber(5, 55); }
      const camber: Record<string, unknown> = {};
      if (maybe(0.95)) camber.front = madeNumber(-9, 3);
      if (maybe(0.95)) camber.rear = madeNumber(-9, 3);
      out.tyre = { coldPressurePsi: maybe(0.95) ? psi : pick([null, [1, 2], "x"]), camberDeg: maybe(0.95) ? camber : null };
    }
  }
  if (maybe(0.4)) out.compound = maybe(0.85) ? pick(["supersoft", "soft", "medium", "hard", "intermediate", "wet"]) : pick(["slick", 1, null]);
  if (maybe(0.4)) out.aero = maybe(0.85) ? pick(["low_downforce", "balanced", "high_downforce"]) : pick(["low", 0]);
  if (maybe(0.7)) {
    if (maybe(0.04)) out.tuner = pick([null, [], "x"]);
    else {
      const tuner: Record<string, unknown> = {};
      const n = Math.floor(chance() * 8);
      for (let i = 0; i < n; i++) {
        const k = pick(TUNER_DIALS);
        const [min, max] = TUNER_RANGES[k];
        tuner[k] = madeNumber(min, max);
      }
      out.tuner = tuner;
    }
  }
  if (maybe(0.6)) out.tcScale = maybe(0.8) ? 2 : pick([1, "2", null, 3, 0, 2.5]);
  if (maybe(0.6)) out.absScale = maybe(0.8) ? 2 : pick([1, "2", null, 3, 0, 2.5]);
  if (maybe(0.1)) out.extra = { deep: [1, 2, { x: "y" }] };
  return out;
}

/** Spaces and line breaks a chat program may put in a code */
function wrapped(code: string): string {
  let out = "";
  for (const c of code) out += (maybe(0.03) ? pick([" ", "\n", "\r\n", "\t", "\u00A0", "\u2028"]) : "") + c;
  return (maybe(0.3) ? "  \n" : "") + out + (maybe(0.3) ? " \n" : "");
}
/** A code or a text damaged as it can be on the way */
function damaged(text: string): string {
  const r = chance();
  if (r < 0.25) return text.slice(0, Math.floor(chance() * text.length));
  if (r < 0.5) {
    const at = Math.floor(chance() * text.length);
    return text.slice(0, at) + pick(["=", "+", "/", "!", "A", "é", "", "-", "_", "\u0000"]) + text.slice(at + 1);
  }
  if (r < 0.6) return text + pick(["=", "==", "A", "AB"]);
  if (r < 0.7) return text.replace("LC1-", pick(["LC2-", "lc1-", "LC1", "LC1--"]));
  if (r < 0.8) return text.replace(/"/, "'");
  return text + pick([",", "}", "x", " {}"]);
}

/** What a JSON text with a key twice, or numbers past a double's range, looks like */
function oddJson(): string {
  const vehicle = pick(VEHICLE_MODEL_IDS);
  return pick([
    `{"vehicle":"${vehicle}","tuner":{"absLevel":3,"absLevel":7},"absScale":2}`,
    `{"vehicle":"x","vehicle":"${vehicle}"}`,
    `{"vehicle":"${vehicle}","chassis":{"springFrontPct":1e999}}`,
    `{"vehicle":"${vehicle}","chassis":{"springFrontPct":1e-400}}`,
    `{"vehicle":"${vehicle}","name":"\\ud83d\\ude00\\ud83d"}`,
    `{"vehicle":"${vehicle}","name":"${"\\ud83d\\ude00".repeat(25)}"}`,
    `{"vehicle":"${vehicle}","name":"a\\u202Eb\\u0000c"}`,
    `{"vehicle":"${vehicle}","tuner":{"brakeBiasPct":55.55555}}`,
    `{"vehicle":"${vehicle}" , "v" : 1.0 }`,
    `{"vehicle":"${vehicle}","chassis":{"fuelDeltaKg":-0.0}}`,
    `{"vehicle":"${vehicle}","name":"${"z".repeat(5000)}"}`,
    `{"vehicle":"${vehicle}",}`,
    `{"vehicle":"${vehicle}","a":01}`,
    `{"vehicle":"${vehicle}","a":-}`,
    `{"vehicle":"${vehicle}","a":"\\x"}`,
    `{"vehicle":"${vehicle}","a":[[[[[[[[[[1]]]]]]]]]]}`,
    `{"vehicle":"${vehicle}","a":"tab\there"}`,
    `{"vehicle":"${vehicle}","tuner":{"tcLevel":3.5,"absLevel":11.49},"tcScale":1}`,
    `{"vehicle":"${vehicle}","tyre":{"coldPressurePsi":{"front":20,"rear":21},"camberDeg":{"front":-2,"rear":-1.5}}}`,
    `{"vehicle":"${vehicle}","name":"\\uDE00x"}`,
    `\uFEFF{"vehicle":"${vehicle}"}`,
    `{"vehicle":"${vehicle}"} {}`,
  ]);
}

/** A text as typed or pasted: JSON, a code, or neither */
function madeInput(): string {
  const setup = madeSetup();
  const json = JSON.stringify(setup);
  const r = chance();
  // Long: spaces inside the JSON or between a code's letters, to about either side of the most taken
  if (maybe(0.02)) {
    const room = Math.max(0, pick([8100, 8192, 8193, 9000, 12000]) - json.length);
    if (maybe(0.5)) return `{${" ".repeat(room)}${json.slice(1)}`;
    const code = `LC1-${toBase64Url(json)}`;
    return code.slice(0, 6) + " ".repeat(Math.max(0, room - 4 * json.length / 3)) + code.slice(6);
  }
  if (r < 0.3) return (maybe(0.2) ? " \n\t" : "") + json;
  if (r < 0.65) return wrapped(`LC1-${toBase64Url(json)}`);
  if (r < 0.8) return damaged(maybe(0.5) ? json : `LC1-${toBase64Url(json)}`);
  if (r < 0.9) return oddJson();
  if (r < 0.95) return `LC1-${toBase64Url(oddJson())}`;
  // Bytes that aren't UTF-8, in a code
  const bytes = Buffer.from(new TextEncoder().encode(json));
  for (let i = 0; i < 3; i++) bytes[Math.floor(chance() * bytes.length)] = pick([0x80, 0xc3, 0xe2, 0xf0, 0xff, 0xed, 0xa0]);
  return `LC1-${bytes.toString("base64").replace(/\+/g, "-").replace(/\//g, "_").replace(/=+$/g, "")}`;
}

/** What the test checks of a decoded setup */
function written(setup: SharedCarSetup | null) {
  if (!setup) return null;
  let code: string | null;
  try {
    code = encodeSetupShareCode(setup);
  } catch {
    code = null;
  }
  // JSON.stringify writes a lone surrogate as its escape, so these are plain text
  return { json: JSON.stringify(setup), ...(maybe(0.2) ? { file: JSON.stringify(setup, null, 2) } : {}), code };
}

const decoded = [];
for (let k = 0; k < 3000; k++) {
  const input = madeInput();
  decoded.push({ input: carried(input), out: written(decodeSetupShareCode(input)) });
}

const tyreOf = (vehicle: VehicleModelId): TyreSetup => {
  const l = TYRE_SETUP_LIMITS[vehicle];
  const psi = () => Number((l.pressurePsi.min - 2 + chance() * (l.pressurePsi.max - l.pressurePsi.min + 4)).toFixed(1));
  return {
    coldPressurePsi: { fl: psi(), fr: psi(), rl: psi(), rr: psi() },
    camberDeg: { front: Number((l.camberFrontDeg.min + chance() * (l.camberFrontDeg.max - l.camberFrontDeg.min)).toFixed(2)), rear: Number((l.camberRearDeg.min + chance() * (l.camberRearDeg.max - l.camberRearDeg.min)).toFixed(2)) },
  };
};
const chassisOf = (): ChassisSetup => {
  const out = { ...DEFAULT_CHASSIS_SETUP };
  for (const k of CHASSIS_FIELDS) {
    if (!maybe(0.3)) continue;
    const { min, max } = CHASSIS_LIMITS[k] as { min: number; max: number };
    out[k] = Number((min - 5 + chance() * (max - min + 10)).toFixed(pick([0, 1, 2])));
  }
  return out;
};
const tunerOf = (): GarageTuner => {
  const out: GarageTuner = {};
  for (const k of TUNER_DIALS) {
    if (!maybe(0.4)) continue;
    const [min, max] = TUNER_RANGES[k];
    (out as Record<string, number>)[k] = Number((min - 2 + chance() * (max - min + 4)).toFixed(pick([0, 1, 2])));
  }
  return out;
};
const fields = (chassis: ChassisSetup) => CHASSIS_FIELDS.map((k) => chassis[k]);
const tunerList = (tuner: GarageTuner) => TUNER_DIALS.map((k) => (tuner as Record<string, number | undefined>)[k] ?? null);
const tyreList = (t: TyreSetup) => [t.coldPressurePsi.fl, t.coldPressurePsi.fr, t.coldPressurePsi.rl, t.coldPressurePsi.rr, t.camberDeg.front, t.camberDeg.rear];

const built = [];
for (let k = 0; k < 600; k++) {
  const vehicle = pick(VEHICLE_MODEL_IDS);
  const name = maybe(0.8) ? (madeName() as string) : "";
  const chassis = chassisOf();
  const tyre = maybe(0.9) ? tyreOf(vehicle) : undefined;
  const compound = maybe(0.8) ? pick(["soft", "medium", "supersoft"] as const) : undefined;
  const aero = maybe(0.8) ? pick(["balanced", "low_downforce"] as const) : undefined;
  const tuner = tunerOf();
  const setup = buildSharedSetup({ vehicle, name: typeof name === "string" ? name.trim() || undefined : undefined, chassis, tyre, compound, aero, tuner });
  built.push({
    vehicle,
    name: carried(typeof name === "string" ? name : ""),
    chassis: fields(chassis),
    tyre: tyre ? tyreList(tyre) : null,
    compound: compound ?? null,
    aero: aero ?? null,
    tuner: tunerList(tuner),
    out: written(setup),
  });
}

const resolved = [];
for (let k = 0; k < 600; k++) {
  const shared = decodeSetupShareCode(JSON.stringify(madeSetup()));
  if (!shared) {
    k--;
    continue;
  }
  const target = maybe(0.5) ? "vw-scirocco-gtx" : pick(VEHICLE_MODEL_IDS);
  const tyre = tyreOf(target);
  const tuner = tunerOf();
  const fuel = maybe(0.8) ? Number((-10 + chance() * 60).toFixed(1)) : undefined;
  const preset = pick(["pro", "semi_pro", "assisted"] as const);
  const r = resolveSetupForCar(shared, target, tyre, (t) => clampTyreSetup(target, t), "soft", "balanced", tuner, fuel, preset);
  const l = TYRE_SETUP_LIMITS[target];
  resolved.push({
    shared: JSON.stringify(shared),
    target,
    preset,
    limits: [l.pressurePsi.min, l.pressurePsi.max, l.camberFrontDeg.min, l.camberFrontDeg.max, l.camberRearDeg.min, l.camberRearDeg.max],
    tyre: tyreList(tyre),
    tuner: tunerList(tuner),
    fuel: fuel ?? null,
    chassis: fields(r.chassis),
    outTyre: tyreList(r.tyre),
    outTuner: tunerList(r.tuner),
    differentCar: r.differentCar,
  });
}

process.stdout.write(JSON.stringify({ decoded, built, resolved }) + "\n");
