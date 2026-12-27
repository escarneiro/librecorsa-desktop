/**
 * Every web car's setup sheet, for reading shared setups (`setup-share.ts`) as the web version does: a share code
 * names its car model, and is clamped to that model's sheet whichever car the player has. Writes
 * `native/content/setup-share-cars.json`, built into the program. From the repository's root, after a change there:
 *
 *   npx tsx native/tools/export-share-sheets.ts
 */
import { writeFileSync } from "node:fs";
import path from "node:path";
import { VEHICLE_MODEL_IDS } from "../../src/types/f1";
import { SETUP_CLASS } from "../../src/lib/sim/setup-sheet";
import { carBoardTag } from "../../src/lib/cars/board-tag";
import { carTyreCompounds } from "../../src/lib/cars/vehicle-models";
import { garageTables } from "./garage-tables";

const cars: Record<string, unknown> = {};
for (const id of VEHICLE_MODEL_IDS) {
  const tables = garageTables(id);
  cars[id] = {
    // The name the web's menus give the car model (`carBoardTag`)
    label: carBoardTag(id).label,
    // The F1 sheet keeps the differential's dials (`clampSetupToSheet`)
    f1: SETUP_CLASS[id] === "f1",
    // The compound the car starts on, which the Garage's share code names
    compound: carTyreCompounds(id)[0],
    // The rows' shown texts aren't needed to clamp a setup
    garage: { ...tables, sheet: tables.sheet.map((g) => ({ ...g, params: g.params.map(({ texts: _, ...p }) => p) })) },
  };
}
const out = path.join(__dirname, "../content/setup-share-cars.json");
writeFileSync(out, JSON.stringify(cars) + "\n");
console.log(`${Object.keys(cars).length} cars in ${path.relative(process.cwd(), out)}`);
