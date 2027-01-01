/**
 * One of the web version's own cars as the data file that the native version carries (`content/cars/`), with every
 * value as the web version has it. From the repository's root, after a change to the car:
 *
 *   npx tsx native/tools/export-car.ts vw-scirocco-gtx
 *
 * A car's first time also needs its line in `content/CMakeLists.txt` and in `kOwnCars` of `content/car_file.cpp`.
 */
import { writeFileSync } from "node:fs";
import path from "node:path";
import { GGV_TABLES } from "../../src/lib/sim/ai/ggv";
import { carWheelLockDeg } from "../../src/lib/input/device-input";
import { LAUNCH_RPM } from "../../src/lib/sim/race-start";
import { racecraftStyleFor } from "../../src/lib/sim/ai-racecraft";
import { revRangeFor } from "../../src/lib/sim/rev-range";
import { DEFAULT_CHASSIS_SETUP, startingFuelKg } from "../../src/lib/sim/car-setup";
import { garageTables } from "./garage-tables";
import { NISSAN_R32_SIM_PROFILE } from "../../src/lib/sim/classic/NissanR32Sim";
import { NISSAN_R33_SIM_PROFILE } from "../../src/lib/sim/classic/NissanR33Sim";
import { AMG_GT3_SIM_PROFILE } from "../../src/lib/sim/gt3/AmgGt3Sim";
import { LC_GT3_SIM_PROFILE } from "../../src/lib/sim/gt3/LcGt3Sim";
import { LC26_SIM_PROFILE } from "../../src/lib/sim/f12026-car/Lc26Sim";
import { LC25_SIM_PROFILE } from "../../src/lib/sim/f12025-car/Lc25Sim";
import { LC_LMDH_SIM_PROFILE } from "../../src/lib/sim/proto/LcLmdhSim";
import { VW_SCIROCCO_SIM_PROFILE } from "../../src/lib/sim/road/VwSciroccoSim";

const CARS = {
  "vw-scirocco-gtx": VW_SCIROCCO_SIM_PROFILE,
  "nissan-r33-jgtc": NISSAN_R33_SIM_PROFILE,
  "nissan-r32-jtcc": NISSAN_R32_SIM_PROFILE,
  "amg-gt3": AMG_GT3_SIM_PROFILE,
  "lc-gt3": LC_GT3_SIM_PROFILE,
  "lc-lmdh": LC_LMDH_SIM_PROFILE,
  lc25: LC25_SIM_PROFILE,
  lc26: LC26_SIM_PROFILE,
};

/** An energy that a lap has no limit for: the native version takes it as missing */
const isUnlimited = (key: string, value: unknown) => value === Infinity && (key === "deployPerLapJ" || key === "harvestPerLapJ");

/**
 * A downforce that the web version works out for any speed, as the table it reads it from: one every 5 m/s up to 100.
 * It never reads the last one itself, only a little way towards it
 */
function downforceTable(at: (speedMs: number) => number): number[] {
  const table = Array.from({ length: 20 }, (_, i) => at(i * 5));
  const share = 0.999;
  return [...table, table[19] + (at((19 + share) * 5) - table[19]) / share];
}

/** JSON has no word for some values, and would drop or change them without saying so */
function check(value: unknown, where: string): void {
  // An engine's drag at a standstill: 0 is as good there
  if (Object.is(value, -0) && /\.coastCurve\.0\.1$/.test(where)) return;
  if (typeof value === "number" && (!Number.isFinite(value) || Object.is(value, -0))) throw new Error(`${where} is ${value}`);
  if (value === null || typeof value === "function") throw new Error(`${where} can't be in a file`);
  if (typeof value === "object") for (const [key, inside] of Object.entries(value as object)) if (!isUnlimited(key, inside)) check(inside, `${where}.${key}`);
}

const id = process.argv[2] as keyof typeof CARS;
if (!Object.hasOwn(CARS, id)) throw new Error(`Which car? One of: ${Object.keys(CARS).join(", ")}`);
const { speedsMs, latG, brakeG, accelG, compressionGain } = GGV_TABLES[id];
/** With what the web version keeps in tables by the car's id */
const profile = CARS[id];
const at = profile.speedProfile && "downforceCoefAt" in profile.speedProfile ? profile.speedProfile.downforceCoefAt : undefined;
const car = {
  ...profile,
  ...(at ? { speedProfile: { ...profile.speedProfile, downforceCoefAt: downforceTable(at) } } : {}),
  tables: {
    startFuelKg: startingFuelKg(id, DEFAULT_CHASSIS_SETUP),
    // The steering wheel's turn lock to lock (degrees): the player's own rim turns as far
    wheelLockDeg: carWheelLockDeg(id),
    // Where the rev lights come on, the first and all of them: the shift warning in the wheel sits at the second
    revLightsRpm: revRangeFor(id),
    // The engine speeds to hold through the start's lights, where somebody has tried
    ...(LAUNCH_RPM[id] ? { launchRpm: [...LAUNCH_RPM[id]] } : {}),
    // How its drivers race others: by the car, whatever the class
    racecraft: racecraftStyleFor("gt3", id),
    limits: { speedsMs, latG, brakeG, accelG, ...(compressionGain === undefined ? {} : { compressionGain }) },
    // The engineer's garage
    garage: garageTables(id),
  },
};
check(car, id);
// Points and short lists on one line
const text = JSON.stringify(car, (key, value) => (isUnlimited(key, value) ? undefined : value), 1).replace(/\[[^\][{}]*\]/g, (list) => list.replace(/\s+/g, " "));
const file = path.resolve(__dirname, `../content/cars/${id}.json`);
writeFileSync(file, `${text}\n`);
console.log(file);
