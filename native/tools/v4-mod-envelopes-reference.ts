// What upstream's V4 is told of a changed car (a mod on a model, by its physics file): `serializeCarConfigEnvelopeJson`
// on the profile `modSimProfile` makes of the file. The test content's Bonneville, and any mod car given in MODS
// (`folder/mod.json`'s cars, separated by `:`), for trials on the player's own. Runs on upstream's code at physics V4
// revision 10 (`bac648e5e`):
//   npx tsx native/tools/v4-mod-envelopes-reference.ts > native/tests/v4_mod_envelopes_reference.json
import { existsSync, readFileSync } from "node:fs";
import { dirname, join } from "node:path";
import { modSimProfile } from "../../src/lib/mods/mod-physics";
import { VEHICLE_MODELS } from "../../src/lib/cars/vehicle-models";
import { serializeCarConfigEnvelopeJson } from "../../src/lib/v4-aids-serializer";
import type { VehicleModelId } from "../../src/lib/cars/vehicle-models";

const here = dirname(new URL(import.meta.url).pathname);
const mods = [join(here, "../../test-content/cars/pontiac-bonneville-1958/mod.json")];
for (const more of (process.env.MODS ?? "").split(":").filter(Boolean)) mods.push(join(more, "mod.json"));

const cars: Record<string, unknown> = {};
for (const manifest of mods) {
  const mod = JSON.parse(readFileSync(manifest, "utf8"));
  for (const car of mod.cars ?? []) {
    const base = car.physics?.base as VehicleModelId | undefined;
    const file = car.physics?.file ? join(dirname(manifest), car.physics.file) : null;
    if (!base || !file || !existsSync(file)) continue;
    const physics = readFileSync(file, "utf8");
    const made = modSimProfile(VEHICLE_MODELS[base].simProfile, JSON.parse(physics), `mod:${mod.id}/${car.id}`);
    if (!made.ok) throw new Error(`${mod.id}/${car.id}: ${made.errors.join("; ")}`);
    cars[`${mod.id}/${car.id}`] = { base, physics, envelope: JSON.parse(serializeCarConfigEnvelopeJson(base, made.profile)) };
  }
}
process.stdout.write(JSON.stringify({ cars }) + "\n");
