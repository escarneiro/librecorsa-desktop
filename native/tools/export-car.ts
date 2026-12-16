/**
 * One of the web version's own cars as the data file that the native version carries (`content/cars/`), with every
 * value as the web version has it. From the repository's root, after a change to the car:
 *
 *   npx tsx native/tools/export-car.ts vw-scirocco-gtx
 */
import { writeFileSync } from "node:fs";
import path from "node:path";
import { VW_SCIROCCO_SIM_PROFILE } from "../../src/lib/sim/road/VwSciroccoSim";

const CARS = { "vw-scirocco-gtx": VW_SCIROCCO_SIM_PROFILE };

/** JSON has no word for some values, and would drop or change them without saying so */
function check(value: unknown, where: string): void {
  if (typeof value === "number" && (!Number.isFinite(value) || Object.is(value, -0))) throw new Error(`${where} is ${value}`);
  if (value === null || typeof value === "function") throw new Error(`${where} can't be in a file`);
  if (typeof value === "object") for (const [key, inside] of Object.entries(value as object)) check(inside, `${where}.${key}`);
}

const id = process.argv[2] as keyof typeof CARS;
if (!Object.hasOwn(CARS, id)) throw new Error(`Which car? One of: ${Object.keys(CARS).join(", ")}`);
check(CARS[id], id);
// Points and short lists on one line
const text = JSON.stringify(CARS[id], null, 1).replace(/\[[^\][{}]*\]/g, (list) => list.replace(/\s+/g, " "));
const file = path.resolve(__dirname, `../content/cars/${id}.json`);
writeFileSync(file, `${text}\n`);
console.log(file);
