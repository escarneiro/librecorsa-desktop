/**
 * What the web version makes of a mod package's `mod.json`, for `tests/mod_manifest_test.cpp` to compare
 * `content/mod_manifest` with: the web's own `validateModManifest` (with the game's known ids, `modDefinitions`) over
 * made-up manifests — the test Bonneville's and packages of circuits, liveries and cars, whole and broken field by
 * field (missing, of another kind, at and past their limits, unsafe paths, odd https addresses, numbers past a double,
 * astral characters counted as JavaScript counts them, lists too long, more than 50 problems). Each case's answer is
 * the checked manifest as JSON.stringify writes it, or the problems in order. Only the repository's own test package
 * is used: never a package of one's own. From the repository's root:
 *
 *   npx tsx native/tools/mod-manifest-reference.ts > native/tests/mod_manifest_reference.json
 */
import { readFileSync } from "node:fs";
import { validateModManifest } from "../../src/lib/mods/mod-manifest";
import { modDefinitions } from "../../src/lib/mods/mod-content";

/** mulberry32 from a fixed seed: the texts are written out with their answers, so any repeatable chance will do */
let seed = 0x40d5eed1;
function within(lo: number, hi: number): number {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = seed;
  t = Math.imul(t ^ (t >>> 15), t | 1);
  t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
  return lo + (((t ^ (t >>> 14)) >>> 0) / 4294967296) * (hi - lo);
}
const chance = (share: number) => within(0, 1) < share;
const pick = <T>(list: readonly T[]): T => list[Math.floor(within(0, list.length))];

const COUNT = 2000;
/** Written into the text as 1e999, which JSON.parse reads as Infinity */
const TOO_BIG = 7.77e307;

const known = modDefinitions();
const bonneville = JSON.parse(readFileSync(new URL("../../test-content/cars/pontiac-bonneville-1958/mod.json", import.meta.url), "utf8"));

const ASTRAL = "\u{1D538}";
const STRINGS = [
  "", " ", "\u00a0", "\t\n", "\ufeff", "\u3000x", "a", "Monza", "Ñandú — über", `${ASTRAL}stral`,
  "x".repeat(16), "x".repeat(17), "x".repeat(24), "x".repeat(32), "x".repeat(33), "x".repeat(60), "x".repeat(61),
  "x".repeat(64), "x".repeat(65), "x".repeat(80), "x".repeat(81), ASTRAL.repeat(40), ASTRAL.repeat(41),
  "é".repeat(80), "x".repeat(120), "x".repeat(121), "x".repeat(200), "x".repeat(201), "x".repeat(500), "x".repeat(501),
  "x".repeat(1000), "x".repeat(1001),
];
const IDS = ["a", "full", "road-1", "x_y", "A", "-a", "1", "", "a".repeat(16), "a".repeat(17), "a.b", "é", "gp", "short"];
const PACKAGE_IDS = ["test.pack", "a.b", "author-1.name_2", "a".repeat(16) + ".b", "a".repeat(17) + ".b", "a." + "b".repeat(24),
  "a." + "b".repeat(25), "nodot", "a.b.c", "A.b", ".b", "a.", "-a.b", "a.-b", "test.pontiac-1958"];
const PATHS = ["a.json", "full/track_data.json", "x/y.glb", "X/Y.GLB", "/abs.json", "../up.json", "a/./b.json", "a//b.json",
  "a\\b.json", "c:/x.json", "q?.json", "h#.json", "ctl\u0001.json", "del\u007f.glb", "", "p/".repeat(119) + "a.json",
  "p/".repeat(120) + "a.json", "skins/s/carpaint.JPG", "a.webp", "a.ktx2", "a.jpeg", "a.png", "dir/", "a.json.txt",
  `${ASTRAL}/a.json`, "cars/car/audio", "cars/car/physics.json", "cars/bonneville-58/bonneville-58.glb"];
const URLS = ["https://example.com", "https://a", "http://x.com", "https://", "https://exa mple.com", "https://ex\u0085.com",
  "https://user@host.com/path?q#f", "https://host:8080", "https://host:99999", "https://host:65535", "https://host:",
  "https://:80", "https://[::1]/", "https://[zz]", "https://1.2.3.4", "https://1.2.3.256", "https://256.1.1.1",
  "https://0x10.1", "https://999", "https://4294967295", "https://4294967296", "https://a%41.com", "https://a%zz.com",
  "https://a<b.com", "https://a^b", "https://a|b", "https:///triple.com", "https://\\back.com", "https://münchen.de",
  "https://a.b.", "https://@host.com", "https://host.com@", "https://a\u00a0b", "https://x.y/" + "p".repeat(490),
  "https://x.y/" + "p".repeat(488), "HTTPS://x.com", " https://x.com", "https://x.com/a b", "https://08.1", "https://1.2.3.4.5"];
const COLOURS = ["#ccff00", "#CCFF00", "#ccff0", "ccff00", "#ggffff", "#000000"];
const NUMBERS = [0, 1, -1, 2.5, 99.9, 100, 1000, 999, 1500, 1890, 1889, 2100, 2101, 1958.5, 500, 501, 25000, 25001,
  100000, 100000.5, 10020, 7, TOO_BIG, -TOO_BIG, 1e-320];
const KINDS = (likely: readonly unknown[]): unknown => {
  if (chance(0.75)) return pick(likely);
  return pick([null, true, false, [], {}, "5", 5, ["a"], { a: 1 }]);
};

const credit = () => {
  const c: Record<string, unknown> = { author: pick(["Me", "Street Corsa Mods", "LibreCorsa"]), license: pick(["CC0 1.0", "CC BY 4.0", "unknown"]) };
  if (chance(0.5)) c.url = pick(URLS.slice(0, 3));
  if (chance(0.3)) c.authorUrl = "https://example.org/me";
  if (chance(0.3)) c.licenseUrl = "https://creativecommons.org/licenses/by/4.0/";
  if (chance(0.3)) c.note = "For personal use";
  return c;
};
const track = (i: number) => ({
  id: pick(["full", "short", "road", "gp"]) + (i ? `-${i}` : ""),
  name: pick(["Test Ring", "Hill Road", "Lago"]),
  layout: pick(["Full Course", "Oval", "Street circuit", "Junior"]),
  country: pick(["Italy", "Japan", "Rwanda", "LibreCorsa", "Germany"]),
  city: pick(["Monza (MI)", "Somewhere", "Proving Ground"]),
  lengthM: Math.round(within(300, 20000)),
  turns: Math.floor(within(0, 30)),
  direction: pick(["clockwise", "anticlockwise"]),
  ...(chance(0.4) ? { type: pick(["permanent", "street", "oval", "hillclimb"]) } : {}),
  data: `t${i}/track_data.json`,
  ...(chance(0.2) ? { defaultTimeOfDay: pick(["dawn", "noon", "night", "golden_hour"]) } : {}),
  ...(chance(0.2) ? { credit: credit() } : {}),
});
const skin = (i: number) => ({
  id: `s${i}`,
  name: pick(["Red", "Blue", "LibreCorsa.org"]),
  swatch: chance(0.5) ? ["#ff0000", "#800000"] : ["#ff0000", "#800000", "#ffffff"],
  ...(chance(0.3) ? { files: ["carpaint.jpg", "rim.png"] } : {}),
  ...(chance(0.15) ? { dir: `skins/own-${i}` } : {}),
  ...(chance(0.1) ? { variant: "wide" } : {}),
});
const gameSkin = (i: number) => {
  const s: Record<string, unknown> = { ...skin(i), car: pick([...known.cars, "nope"]) };
  if (chance(0.3)) {
    delete s.files;
    s.atlas = pick(["atlas.png", "atlas.webp", "atlas.gif"]);
    if (chance(0.5)) s.layout = pick(["views", "unfolded"]);
    if (chance(0.3)) s.finish = pick(["gloss", "chrome", "shiny"]);
  }
  return s;
};
const car = (i: number) => {
  const c = structuredClone(bonneville.cars[0]) as Record<string, unknown>;
  c.id = `car${i}`;
  if (chance(0.3)) c.physics = pick([...known.vehicles, "nope"]);
  if (chance(0.2)) c.sound = { car: pick([...known.cars, "nope"]) };
  return c;
};

/** A package to start from: the test Bonneville's, or one of circuits, liveries and cars */
function base(): Record<string, unknown> {
  if (chance(0.3)) return structuredClone(bonneville);
  const m: Record<string, unknown> = { format: 1, id: pick(PACKAGE_IDS.slice(0, 3)), name: "A package", version: "1.0.0", credit: credit() };
  if (chance(0.4)) m.description = "Made up for the test.";
  if (chance(0.6)) m.tracks = Array.from({ length: Math.floor(within(1, 4)) }, (_, i) => track(i));
  if (chance(0.4)) m.skins = Array.from({ length: Math.floor(within(1, 4)) }, (_, i) => gameSkin(i));
  if (chance(0.4)) m.cars = Array.from({ length: Math.floor(within(1, 3)) }, (_, i) => car(i));
  return m;
}

/** The value a field is changed to: mostly of its kind, near its limits */
function valueFor(key: string): unknown {
  switch (key) {
    case "id":
      return KINDS([...IDS, ...PACKAGE_IDS]);
    case "format":
      return KINDS([1, 2, 0, 1.5]);
    case "data": case "model": case "file": case "dir": case "atlas":
      return KINDS(PATHS);
    case "files":
      return KINDS([PATHS.slice(0, 4), [pick(PATHS), pick(PATHS)], Array(65).fill("a.png"), []]);
    case "url": case "authorUrl": case "licenseUrl":
      return KINDS(URLS);
    case "swatch":
      return KINDS([[pick(COLOURS), pick(COLOURS)], [pick(COLOURS)], [pick(COLOURS), pick(COLOURS), pick(COLOURS), pick(COLOURS)]]);
    case "lengthM": case "turns": case "year": case "limiterRpm":
      return KINDS(NUMBERS);
    case "direction":
      return KINDS(["clockwise", "anticlockwise", "counterclockwise"]);
    case "type":
      return KINDS(["permanent", "street", "oval", "hillclimb", "rally"]);
    case "classId":
      return KINDS(["f1", "gt3", "hypercar", "proto", "stock", "classic", "road", "fs", "truck"]);
    case "finish":
      return KINDS(["gloss", "satin", "matte", "metallic", "chrome", "shiny"]);
    case "layout":
      return KINDS(["views", "unfolded", ...STRINGS.slice(6, 9)]);
    case "defaultTimeOfDay":
      return KINDS(["dawn", "noon", "golden_hour", "teatime"]);
    case "car":
      return KINDS([...known.cars, "nope"]);
    case "physics":
      return KINDS([pick(known.vehicles as unknown as string[]), "nope", { base: pick([...known.vehicles, "lc26", "nope"]), file: pick(PATHS) }, { file: "a.json" }]);
    case "base":
      return KINDS([...known.vehicles, "nope"]);
    case "sound":
      return KINDS([{ dir: pick(PATHS), limiterRpm: pick(NUMBERS) }, { car: pick([...known.cars, "nope"]) }, { dir: "a" }, { limiterRpm: 5000 }]);
    case "bodyPlan":
      return KINDS([[[0, 1], [1, 1], [1, 0]], [[0, 1], [1, 1]], Array(65).fill([0, 1]), [[0, 1], [1, 10], [1, 0]], [[0, 1, 2], [1, 1], [1, 0]], [[0, "1"], [1, 1], [1, 0]]]);
    case "tracks":
      return KINDS([[], Array.from({ length: 33 }, (_, i) => track(i)), [track(0), track(0)], [1, track(1)]]);
    case "cars":
      return KINDS([[], Array.from({ length: 17 }, (_, i) => car(i)), [car(0), car(0)], ["x"]]);
    case "skins":
      return KINDS([[], [skin(0), skin(0)], Array.from({ length: 3 }, (_, i) => gameSkin(i)), [3]]);
    case "credit":
      return KINDS([credit(), {}, { author: "a" }, { license: "x" }]);
    default:
      return KINDS(STRINGS);
  }
}

/** Every place in the document: [parent, key] */
function places(doc: unknown, out: [Record<string, unknown> | unknown[], string | number][] = []) {
  if (Array.isArray(doc)) doc.forEach((v, i) => { out.push([doc, i]); places(v, out); });
  else if (doc && typeof doc === "object") for (const [k, v] of Object.entries(doc)) { out.push([doc as Record<string, unknown>, k]); places(v, out); }
  return out;
}

function mutate(doc: Record<string, unknown>): void {
  const all = places(doc);
  const changes = chance(0.15) ? 0 : chance(0.1) ? 60 : Math.floor(within(1, 4));
  for (let n = 0; n < changes; n++) {
    const [parent, key] = pick(all);
    if (chance(0.15)) {
      if (Array.isArray(parent)) parent.splice(key as number, 1);
      else delete parent[key as string];
    } else if (!Array.isArray(parent)) {
      parent[key as string] = valueFor(key as string);
    } else if (chance(0.5)) {
      parent[key as number] = pick([null, 3, "x", {}]);
    }
  }
  // A field it hasn't yet, now and then
  if (chance(0.2)) {
    const [parent] = pick(all.filter(([p]) => !Array.isArray(p)) as [Record<string, unknown>, string][]);
    const key = pick(["url", "note", "type", "defaultTimeOfDay", "variant", "dir", "atlas", "layout", "finish", "bodyPlan", "files", "description"]);
    parent[key] = valueFor(key);
  }
}

/** Strings at and past a limit of `most` characters as JavaScript counts them (astral characters count two) */
const edgeStrings = (most: number): string[] => [
  "x".repeat(most), "x".repeat(most + 1), "é".repeat(most), "é".repeat(most + 1), ASTRAL.repeat(most / 2),
  ASTRAL.repeat(Math.floor(most / 2)) + "xx", "x".repeat(most - 1) + ASTRAL, "\u205f\u2028\u00a0", "\u200a", "\u2000", "\u200b", "\u0085", "\u180e", " x ",
];
const edgePaths = (end: string): string[] => [
  "a".repeat(240 - end.length) + end, "a".repeat(241 - end.length) + end, ASTRAL.repeat((240 - end.length) / 2) + end,
  "é".repeat(240 - end.length) + end, `a/${ASTRAL}${end}`, `a\u0085${end}`, `a\u001f${end}`, `a${end}.bak`, `a${end.toUpperCase()}`,
  ...PATHS,
];
const EDGE_URLS = [
  ...URLS, "https://1.2.3.4.", "https://1.2.3.256.", "https://4294967296.", "https://a.1.", "https://1.2.3.4.0", "https://1.2.3.4..", "https://x.y/" + "p".repeat(489), "https://ex\u0085.com",
  "https://a\u205fb.com", "https://a.b\u2028", "https://0xff.0xff.0xff.0xff", "https://0xg.1", "https://0x.1", "https://00.1.1.1",
  "https://09.1", "https://4294967295.", "https://1.16777216", "https://1.16777215", "https://1.1.65536", "https://a.0x1",
  "https://[1:2::3]:443/x", "https://[::1", "https://a%2Fb.com", "https://a%20b.com", "https://%41.com", "https://a:00080",
  "https://a:0", "https://a:-1", "https://u:p@a.com:80@b", "https://a\\b", "https://a?b", "https://a#b", "https://é.com",
  "https://a" + "x".repeat(480), `https://${ASTRAL}.com`, "https://a.b/\u0080",
];
/** Every field of a valid package, each set in turn to the values at its edges */
function focused(): string[] {
  const docs: unknown[] = [];
  const circuits = { format: 1, id: "test.pack", name: "A package", version: "1.0.0", description: "d",
    credit: { author: "Me", license: "CC0 1.0", url: "https://example.com", authorUrl: "https://example.com", licenseUrl: "https://example.com", note: "n" },
    tracks: [{ ...track(0), type: "oval", defaultTimeOfDay: "noon", credit: credit() }],
    skins: [{ id: "s0", name: "Red", swatch: ["#ff0000", "#800000"], files: ["a.png"], dir: "d", variant: "v", car: "amg-gt3" },
      { id: "s1", name: "Atlas", swatch: ["#ff0000", "#800000"], atlas: "a.png", layout: "unfolded", finish: "matte", car: "lc26" }],
  };
  const withCar = structuredClone(bonneville);
  withCar.cars[0].bodyPlan = [[0, 1], [1, 1], [1, 0]];
  withCar.cars[0].credit = credit();
  for (const start of [circuits, withCar]) {
    for (const [parent, key] of places(start)) {
      if (Array.isArray(parent)) continue;
      const k = key as string;
      const limits: Record<string, number> = { name: 80, version: 32, description: 1000, author: 80, license: 120, note: 500,
        layout: 80, country: 60, city: 60, title: 80, sub: 120, badge: 16, variant: 64 };
      const ends: Record<string, string> = { data: ".json", file: ".json", model: ".glb", atlas: ".png", dir: "" };
      let values: unknown[];
      if (k in limits && typeof parent[k] === "string") values = edgeStrings(limits[k]);
      else if (k in ends) values = edgePaths(ends[k] || "/x");
      else if (k === "files") values = [edgePaths(".png").slice(0, 3), [edgePaths(".webp")[1]], Array(64).fill("a.png"), Array(65).fill("a.png")];
      else if (["url", "authorUrl", "licenseUrl"].includes(k)) values = EDGE_URLS;
      else if (k === "id") values = parent === start ? [...PACKAGE_IDS, "a".repeat(16) + "." + "b".repeat(24)] : IDS;
      else values = [valueFor(k), valueFor(k), valueFor(k), undefined];
      for (const value of values) {
        const saved = parent[k];
        if (value === undefined) delete parent[k];
        else parent[k] = value;
        docs.push(structuredClone(start));
        parent[k] = saved;
      }
    }
  }
  // More than 50 problems, lists at and past their most
  docs.push({ ...circuits, tracks: [{}, {}, {}, {}, {}, {}, {}] });
  docs.push({ ...circuits, tracks: Array.from({ length: 32 }, (_, i) => track(i)) });
  docs.push({ ...circuits, tracks: Array.from({ length: 33 }, (_, i) => track(i)) });
  docs.push({ ...circuits, skins: Array.from({ length: 256 }, (_, i) => ({ ...circuits.skins[0], id: `s${i}` })) });
  docs.push({ ...circuits, skins: Array.from({ length: 257 }, (_, i) => ({ ...circuits.skins[0], id: `s${i}` })) });
  docs.push({ ...withCar, cars: Array.from({ length: 16 }, (_, i) => ({ ...withCar.cars[0], id: `c${i}` })) });
  docs.push({ ...withCar, cars: Array.from({ length: 17 }, (_, i) => ({ ...withCar.cars[0], id: `c${i}` })) });
  docs.push({ ...withCar, cars: [{ ...withCar.cars[0], skins: Array.from({ length: 128 }, (_, i) => ({ ...circuits.skins[0], car: undefined, id: `s${i}` })) }] });
  docs.push({ ...withCar, cars: [{ ...withCar.cars[0], skins: Array.from({ length: 129 }, (_, i) => ({ ...circuits.skins[0], car: undefined, id: `s${i}` })) }] });
  docs.push({ ...withCar, cars: [{ ...withCar.cars[0], bodyPlan: Array(64).fill([9.99, -9.99]) }] });
  docs.push({ format: 1, id: "a.b", name: "n", version: "1", credit: { author: "a", license: "l" } });
  docs.push({ format: 1, id: "a.b", name: "n", version: "1", credit: { author: "a", license: "l" }, tracks: [], cars: [], skins: [] });
  return docs.map((d) => JSON.stringify(d));
}

const cases: { text: string; answer: unknown }[] = [];
const texts: string[] = focused();
for (let i = 0; i < COUNT; i++) {
  let text: string;
  if (chance(0.02)) {
    text = JSON.stringify(pick([null, 3, "mod", [], [{ format: 1 }]]));
  } else {
    const doc = base();
    mutate(doc);
    text = JSON.stringify(doc, null, chance(0.1) ? 1 : undefined);
  }
  texts.push(text);
}
for (let text of texts) {
  text = text.split(String(TOO_BIG)).join("1e999").split(String(-TOO_BIG)).join("-1e999");
  const result = validateModManifest(JSON.parse(text), known);
  cases.push({ text, answer: result.ok ? { manifest: JSON.parse(JSON.stringify(result.manifest)) } : { errors: result.errors } });
}
const ok = cases.filter((c) => "manifest" in (c.answer as object)).length;
process.stderr.write(`${cases.length} manifests, ${ok} taken\n`);
process.stdout.write(JSON.stringify({ known: Object.fromEntries(Object.entries(known).map(([k, v]) => [k, [...v]])), cases }) + "\n");
