/**
 * What the career's screens say of its cars and circuits when their files aren't there: names, lengths, outlines.
 * Writes `native/career/catalogue.json`, built into the program. From the repository's root, after a change there:
 *
 *   npx tsx native/tools/export-career-catalogue.ts
 *
 * RISE Motordrome's outline is left out: the circuit is all rights reserved.
 */
import { readFileSync, writeFileSync } from "node:fs";
import path from "node:path";
import { CAREER_SERIES } from "../../src/lib/career/ladder";
import { BUILT_IN_CAR_IDS, anyCarById, type CarId } from "../../src/lib/cars/car-registry";

const root = path.join(__dirname, "../..");
const read = (file: string) => JSON.parse(readFileSync(path.join(root, file), "utf8"));
const index = read("public/tracks/index.json") as { id: string; name: string; layout: string; country: string; city: string; lengthM: number; turns: number; defaultTimeOfDay?: string }[];
const outlines = read("src/lib/home/circuit-outlines.json") as Record<string, { w: number; h: number; d: string }>;

const circuits = [...new Set(CAREER_SERIES.flatMap((s) => s.calendar))].sort().map((id) => {
  const t = index.find((x) => x.id === id);
  if (!t) throw new Error(`no circuit ${id}`);
  return {
    id,
    name: t.name,
    layout: t.layout,
    country: t.country,
    city: t.city,
    lengthM: t.lengthM,
    turns: t.turns,
    night: t.defaultTimeOfDay === "night",
    outline: id.startsWith("rwanda") ? null : { w: outlines[id].w, h: outlines[id].h, d: outlines[id].d },
  };
});
const cars = [...new Set(CAREER_SERIES.flatMap((s) => s.cars as string[]))].sort().map((id) => {
  const c = BUILT_IN_CAR_IDS.has(id) ? anyCarById(id as CarId) : undefined;
  if (!c) throw new Error(`no car ${id}`);
  return { id, title: c.title, year: c.year, class: c.classId };
});
const out = path.join(__dirname, "../career/catalogue.json");
writeFileSync(out, JSON.stringify({ circuits, cars }) + "\n");
console.log(`${circuits.length} circuits, ${cars.length} cars`);
