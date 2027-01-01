// The eight cars this port has, as upstream's V4 reads them: the envelope that `serializeCarConfigEnvelopeJson` writes
// for the game's own models (config, garage tables, and the id by which V4 gives a car its own calibration). Milestone
// 14's references drive these. Runs on upstream's code at physics V4 revision 10 (`bac648e5e`):
//   npx tsx native/tools/v4-cars-reference.ts > native/tests/v4_cars_reference.json
import { serializeCarConfigEnvelopeJson } from "../../src/lib/v4-aids-serializer";
import type { VehicleModelId } from "../../src/lib/cars/vehicle-models";

const CARS: VehicleModelId[] = [
  "vw-scirocco-gtx",
  "nissan-r33-jgtc",
  "nissan-r32-jtcc",
  "amg-gt3",
  "lc-gt3",
  "lc-lmdh",
  "lc25",
  "lc26",
];

const cars: Record<string, unknown> = {};
for (const id of CARS) cars[id] = JSON.parse(serializeCarConfigEnvelopeJson(id));
process.stdout.write(JSON.stringify({ cars }) + "\n");
