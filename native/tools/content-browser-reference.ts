/**
 * What the web version lists of mod packages and shows in its car and circuit browsers, for
 * `tests/content_browser_test.cpp` to compare `content/game_content` and `content/content_browser` with.
 *
 * Made-up packages (circuits, cars, liveries, broken ones, some nested, two folders and a built-in one with the Test
 * Pad) are written out as files, and read as the web's loader reads them: its `validateModManifest`, the package id
 * check and `modCarProfile` of mod-loader.ts's `readAll`, then `modTrackInfos`, `registerModTracks` and
 * `registerModContent`, so the registries' own `CARS` and `CIRCUIT_VENUES` are the answer. Then many browser states
 * (searches, picks, sorts, favourites, recents, the loaded circuit) are run through the browsers' own code, cut out
 * of ContentBrowser.tsx, CarBrowser.tsx and CircuitBrowser.tsx and run here, so a change there changes the answers.
 *
 * Two answers aren't the web's words: a file that isn't there ("not found", the web's "HTTP 404") and a file that
 * isn't JSON (the parser's own message, which differs: only that there is a problem is compared).
 *
 * From the repository's root:
 *
 *   npx tsx native/tools/content-browser-reference.ts > native/tests/content_browser_reference.json
 */
import { readFileSync } from "node:fs";
import { transformSync } from "esbuild";
import { modCarProfile, modDefinitions, registerModContent } from "../../src/lib/mods/mod-content";
import { modTrackInfos } from "../../src/lib/mods/mod-loader";
import { isModPackageId, validateModManifest, type ModManifest } from "../../src/lib/mods/mod-manifest";
import {
  CIRCUIT_QUALITY_META,
  CIRCUIT_REGIONS,
  CIRCUIT_TYPE_LABELS,
  CIRCUIT_TYPES,
  CIRCUIT_VENUES,
  LIBRECORSA_MODDER,
  LISTED_TRACKS,
  circuitModder,
  circuitQualityMeta,
  circuitRegion,
  circuitRegionLabel,
  circuitType,
  registerModTracks,
  type CircuitVenue,
  type ModOrigin,
  type TrackInfo,
} from "../../src/lib/track-registry";
import {
  CAR_QUALITY_META,
  CARS,
  carClass,
  carClassesInUse,
  carQualityMeta,
  compareCarsByClassAndYear,
  type CarDefinition,
} from "../../src/lib/cars/car-registry";
import { F1_MOD_PHYSICS_OPTIONS } from "../../src/lib/cars/f1-mod-physics";
import type { CarSimProfile } from "../../src/lib/sim/f12026-car/F12026CarSim";

const root = new URL("../../", import.meta.url);
const read = (path: string) => readFileSync(new URL(path, root), "utf8");

/** mulberry32 from a fixed seed: the cases are written out with their answers, so any repeatable chance will do */
let seed = 0xb20e5e;
function within(lo: number, hi: number): number {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = seed;
  t = Math.imul(t ^ (t >>> 15), t | 1);
  t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
  return lo + (((t ^ (t >>> 14)) >>> 0) / 4294967296) * (hi - lo);
}
const chance = (share: number) => within(0, 1) < share;
const pick = <T>(list: readonly T[]): T => list[Math.floor(within(0, list.length))];
const some = <T>(list: readonly T[], share: number): T[] => list.filter(() => chance(share));

// --- The web's code, cut out of its files ---

/** A `const name = ...;` of a file (the first), to its closing semicolon */
function cutConst(source: string, name: string): string {
  const found = new RegExp(`\\bconst ${name}\\s*[:=]`).exec(source);
  if (!found) throw new Error(`const ${name} isn't in the file any more`);
  const start = found.index;
  let depth = 0;
  for (let i = start; i < source.length; i++) {
    const c = source[i];
    if ("([{".includes(c)) depth++;
    else if (")]}".includes(c)) depth--;
    else if (c === ";" && depth === 0) return source.slice(start, i + 1);
  }
  throw new Error(`const ${name} has no end`);
}

/** The text between two markers, which must each be there once */
function cutBetween(source: string, from: string, to: string): string {
  const start = source.indexOf(from);
  const end = source.indexOf(to, start + from.length);
  if (start < 0 || end < 0 || source.indexOf(from, start + 1) >= 0) throw new Error(`can't find "${from}" … "${to}" once`);
  return source.slice(start, end);
}

/** A JSX prop's arrow function: `name={(x) => ...}` up to the next prop */
function cutProp(source: string, name: string, next: string): string {
  const text = cutBetween(source, `${name}={`, `${next}=`).slice(name.length + 2).trimEnd();
  if (!text.endsWith("}")) throw new Error(`${name}'s prop doesn't end in }`);
  return text.slice(0, -1);
}

const ts = (code: string) => transformSync(code, { loader: "ts" }).code;

const browserSource = read("src/components/menu/ContentBrowser.tsx");
const carSource = read("src/components/menu/CarBrowser.tsx");
const circuitSource = read("src/components/menu/CircuitBrowser.tsx");

const menu = JSON.parse(read("src/i18n/messages/en/menu.json")) as Record<string, Record<string, string>>;
/** The English of a browser's message: only plain ones are reached (no popular ranks offline) */
const txOf = (group: string) => (key: string) => {
  const text = menu[group][key];
  if (typeof text !== "string" || /[{<]/.test(text)) throw new Error(`menu.${group}.${key} isn't a plain message`);
  return text;
};

const useMemo = <T>(make: () => T): T => make();

interface Filter<T> { id: string; label: string; test: (item: T) => boolean }
interface Group<T> { id: string; label: string; anyLabel?: string; filters: Filter<T>[] }
interface Sort<T> {
  id: string;
  label: string;
  groupBy?: (item: T) => string;
  groupOrder?: readonly string[];
  subGroupBy?: (item: T) => string;
  compare: (a: T, b: T) => number;
  heading?: string;
}
interface View<T> {
  visible: T[];
  groups: { key: string; label: string; items: T[]; runs: { key: string; items: T[] }[] }[];
  selected: T | undefined;
  countOf: (g: Group<T>, f: Filter<T>) => number;
  pickOf: (g: Group<T>) => Filter<T> | undefined;
  narrowLabels: string[];
  filtered: boolean;
  sort: Sort<T>;
}

/** ContentBrowser's lists for a state: its own lines, from the search's words to the counts */
const browserView = new Function(
  "useMemo",
  "items",
  "idOf",
  "searchText",
  "filterGroups",
  "sorts",
  "query",
  "picks",
  "sortId",
  "selectedId",
  ts(`
    ${cutConst(browserSource, "ALL")}
    ${cutConst(browserSource, "ANY")}
    ${cutConst(browserSource, "fold")}
    ${cutConst(browserSource, "matches")}
    ${cutBetween(browserSource, "  const words = useMemo(", "  const selectedKey")}
    ${cutBetween(browserSource, "  const countOf = ", "  const shownOf")}
    return { visible, groups, selected, countOf, pickOf, narrowLabels, filtered, sort };
  `),
) as <T>(...args: unknown[]) => View<T>;

/** Where a browser starts, from how it was left and the one in use: its own lines */
const browserStart = new Function(
  "useState",
  "left",
  "props",
  "items",
  "idOf",
  "searchText",
  "filterGroups",
  "sorts",
  ts(`
    ${cutConst(browserSource, "ALL")}
    ${cutConst(browserSource, "fold")}
    ${cutConst(browserSource, "matches")}
    ${cutBetween(browserSource, "  /** The one in use changed elsewhere since it was left", "  // The wall's first arrival")}
    return { query, picks, sortId, selectedId: selectedId ?? null, scrolled: left !== null && !moved };
  `),
) as (...args: unknown[]) => { query: string; picks: Record<string, string>; sortId: string; selectedId: string | null; scrolled: boolean };
/** React's, for one render */
const useStateOnce = (init: unknown) => [typeof init === "function" ? init() : init, () => {}];
const useRefOnce = (init: unknown) => ({ current: init });

/** The browsers' own `pick`: "all" lets every group's pick go, "any" this group's */
const pickRule = new Function("setPicks", "ALL", "ANY", `${ts(cutConst(browserSource, "pick"))}; return pick;`);
function picked(picks: Record<string, string>, groupId: string, id: string): Record<string, string> {
  let out = picks;
  pickRule((f: (p: Record<string, string>) => Record<string, string>) => (out = f(out)), "all", "any")({ id: groupId }, id);
  return out;
}

interface CarBrowserParts {
  filterGroups: Group<CarDefinition>[];
  sorts: Sort<CarDefinition>[];
  searchText: (c: CarDefinition) => string;
  cardFacts: (c: CarDefinition) => string;
  detailFacts: (c: CarDefinition) => string;
}

/** CarBrowser's groups, sorts and search text for a library: its own lines */
const carBrowser = new Function(
  "library",
  "useState",
  "useRef",
  "carId",
  "usePopularRanks",
  "popularRank",
  "tx",
  "carClassesInUse",
  "carClass",
  "carQualityMeta",
  "CAR_QUALITY_META",
  "CARS",
  "compareCarsByClassAndYear",
  "F1_MOD_PHYSICS_OPTIONS",
  ts(`
    // What a race and a room say about the car: none here
    const lockedReason = null, lobbyRestriction = null, onLeaveWithCar = undefined;
    ${cutConst(carSource, "QUALITIES")}
    ${cutConst(carSource, "byName")}
    ${cutConst(carSource, "SUB_SEP")}
    ${cutConst(carSource, "saysYear")}
    ${cutConst(carSource, "cardFacts")}
    ${cutConst(carSource, "detailFacts")}
    ${cutBetween(carSource, "  const classes = carClassesInUse();", "  return (")}
    const searchText = ${cutProp(carSource, "searchText", "searchPlaceholder")};
    return { filterGroups, sorts, searchText, cardFacts, detailFacts };
  `),
) as (...args: unknown[]) => CarBrowserParts;

interface CircuitBrowserParts {
  filterGroups: Group<CircuitVenue>[];
  sorts: Sort<CircuitVenue>[];
  searchText: (v: CircuitVenue) => string;
  isFavorite: (v: CircuitVenue) => boolean;
}

/** CircuitBrowser's groups, sorts and search text: its own lines */
const circuitBrowser = new Function(
  "library",
  "venues",
  "trackId",
  "layoutOf",
  "useMemo",
  "usePopularRanks",
  "popularRank",
  "tx",
  "CIRCUIT_QUALITY_META",
  "CIRCUIT_REGIONS",
  "circuitRegionLabel",
  "CIRCUIT_TYPE_LABELS",
  "CIRCUIT_TYPES",
  "LIBRECORSA_MODDER",
  "circuitModder",
  "circuitQualityMeta",
  "circuitType",
  ts(`
    ${cutConst(circuitSource, "hasQuality")}
    ${cutConst(circuitSource, "isOriginal")}
    ${cutConst(circuitSource, "byModder")}
    ${cutBetween(circuitSource, "  const shownLayout = ", "  const activeVenue")}
    const searchText = ${cutProp(circuitSource, "searchText", "searchPlaceholder")};
    return { filterGroups, sorts, searchText, isFavorite };
  `),
) as (...args: unknown[]) => CircuitBrowserParts;

// --- Made-up packages ---

const BONNEVILLE = "test-content/cars/pontiac-bonneville-1958";
const bonnevilleManifest = JSON.parse(read(`${BONNEVILLE}/mod.json`));
const bonnevillePhysics = read(`${BONNEVILLE}/cars/bonneville-58/physics.json`);

const NAMES = ["Lago Verde", "Osnabrück Ring", "Ålesund Street Circuit", "Daytona", "Kyalami", "Hill Road", "Test Ring",
  "Zandvoort", "Circuito Ñandú", "Oval Park", "Mount Panorama", "Streets of Ipoh", "Ring", "åre", "क Ring", "Ⓐ\u20dd Park"];
const LAYOUTS = ["Full Course", "Oval", "Street circuit", "Junior", "GP", "Short", "Club", "Ovalia", "Road course",
  "Grand Prix (2004)", "Night street", "Reverse"];
const COUNTRIES = ["Italy", "Germany", "Japan", "Rwanda", "United States", "Brazil", "Australia", "Qatar", "Norway",
  "Atlantis", "LibreCorsa", "South Africa", "Österreich", "Malaysia"];
const AUTHORS = ["Me", "LibreCorsa", "Studio Nove", "aya lund", "Ålbert", "zed", "Street Corsa Mods", "ümlaut",
  "librecorsa"];
const TITLES = ["Pontiac Bonneville 1958", "Bonneville", "VW Scirocco GTX", "Scirocco 16V", "Ford Escort RS 1600",
  "1966 Chaparral", "Porsche 911 2.7", "Mazda 787B", "Alfa Romeo 155", "Lancia 037", "Ēlan", "zonda", "Zonda R",
  "Model 19580"];
const SUBS = ["1958 · 310 hp · rear-wheel drive", "Road car", "· 2.0 L ·", "1988 GTX · 139 hp", "four-wheel drive",
  "19580 · prototype", "1966", "élan · 2001"];

const credit = () => {
  const c: Record<string, unknown> = { author: pick(AUTHORS), license: pick(["CC0 1.0", "CC BY 4.0", "unknown"]) };
  if (chance(0.5)) c.url = "https://example.com/mod";
  if (chance(0.4)) c.authorUrl = "https://example.com/author";
  if (chance(0.4)) c.licenseUrl = "https://creativecommons.org/licenses/by/4.0/";
  if (chance(0.3)) c.note = "Made up for the test";
  return c;
};

/** Package files by their path under the test's folder */
const files: Record<string, string> = {};
/** Packages in the order the loader meets them: [package id, its folder] */
const entries: [string, string][] = [];

function trackOf(i: number, name: string, country: string) {
  return {
    id: `t${i}`,
    name,
    layout: pick(LAYOUTS),
    country,
    city: chance(0.2) ? country : pick(["Somewhere", "Monza (MI)", "Bathurst", "Kigali", "São Paulo"]),
    lengthM: chance(0.2) ? 5000 : Math.round(within(300, 20000)),
    turns: Math.floor(within(0, 30)),
    direction: pick(["clockwise", "anticlockwise"]),
    ...(chance(0.3) ? { type: pick(["permanent", "street", "oval", "hillclimb"]) } : {}),
    data: `t${i}/track_data.json`,
    ...(chance(0.15) ? { defaultTimeOfDay: pick(["night", "noon"]) } : {}),
    ...(chance(0.3) ? { credit: credit() } : {}),
  };
}

function carOf(i: number, folder: string) {
  const year = chance(0.8) ? Math.floor(within(1950, 2026)) : pick([1958, 1966, 1988, 2001]);
  const c: Record<string, unknown> = {
    id: `c${i}`,
    title: pick(TITLES),
    sub: chance(0.03) ? "" : pick(SUBS),
    badge: pick(["Pontiac", "VW", "Ford", "Ēlan", "GT"]),
    classId: pick(["road", "road", "classic", "gt3", "proto", "f1", "hypercar", "stock", "fs"]),
    year,
    model: `cars/c${i}/c${i}.glb`,
    sound: chance(0.5) ? { dir: `cars/c${i}/audio`, limiterRpm: 7000 } : { car: "vw-scirocco-gtx" },
    ...(chance(0.3) ? { credit: credit() } : {}),
  };
  const way = within(0, 1);
  if (way < 0.25) c.physics = pick(["vw-scirocco-gtx", "amg-gt3", "ka100"]);
  else {
    const file = `cars/c${i}/physics.json`;
    // Only on the Scirocco: the program can't check a file against another model's physics, which it hasn't
    c.physics = { base: "vw-scirocco-gtx", file };
    const kind = within(0, 1);
    if (kind < 0.65) files[`${folder}/${file}`] = bonnevillePhysics;
    else if (kind < 0.8) files[`${folder}/${file}`] = JSON.stringify({ ...JSON.parse(bonnevillePhysics), nonsense: 1 });
    else if (kind < 0.9) files[`${folder}/${file}`] = "{ not json";
    // else: missing
  }
  if (chance(0.3)) c.skins = [{ id: "red", name: "Red", swatch: ["#ff0000", "#800000"] }];
  return c;
}

/** A package of circuits, cars, or both, in a folder; its venues share names now and then */
function packageAt(folder: string, id: string): Record<string, unknown> {
  const m: Record<string, unknown> = { format: 1, id, name: pick(["A package", "Ümlaut pack", "Zed's", "Circuits"]),
    version: pick(["1.0.0", "2", "0.3-beta"]), credit: credit() };
  const way = within(0, 1);
  if (way < 0.6) {
    const name = pick(NAMES);
    const country = pick(COUNTRIES);
    m.tracks = Array.from({ length: Math.floor(within(1, 5)) }, (_, i) =>
      chance(0.6) ? trackOf(i, name, country) : trackOf(i, pick(NAMES), pick(COUNTRIES)));
  }
  if (way > 0.4) m.cars = Array.from({ length: Math.floor(within(1, 4)) }, (_, i) => carOf(i, folder));
  if (!m.tracks && !m.cars) m.cars = [carOf(0, folder)];
  if (chance(0.15)) m.skins = [{ id: "s", name: "Livery", swatch: ["#ff0000", "#800000"], car: "vw-scirocco-gtx" }];
  return m;
}

const ids = new Set<string>();
const newId = () => {
  for (;;) {
    const id = `${pick(["zed", "me", "nove", "a1", "ümlaut".normalize("NFD").replace(/\p{M}/gu, "")])}.${pick(["pack", "ring", "cars", "set", "mix"])}-${Math.floor(within(0, 99))}`;
    if (!ids.has(id)) {
      ids.add(id);
      return id;
    }
  }
};

// Folder "a": listed by its _index.json, with one listed twice, one missing, one whose mod.json names another
const indexed: string[] = [];
for (let i = 0; i < 18; i++) {
  const id = newId();
  indexed.push(id);
  // Always one not there, one whose mod.json names another package and one broken, the rest by chance
  const way = i === 6 ? 0.01 : i === 4 ? 0.07 : i === 8 ? 0.11 : within(0, 1);
  if (way < 0.05) continue; // listed, not there
  const m = packageAt(`a/${id}`, way < 0.1 ? newId() : id);
  if (way > 0.95) delete m.version;
  files[`a/${id}/mod.json`] = way > 0.1 && way < 0.13 ? "{ broken" : JSON.stringify(m, null, chance(0.5) ? 2 : undefined);
}
const indexList = [...indexed, indexed[2], "Not An Id", indexed[5]];
files["a/_index.json"] = JSON.stringify({ format: 1, packages: [...indexList.map((id) => ({ id })), 3, null, { id: 7 }] });
for (const id of indexList) if (isModPackageId(id)) entries.push([id, `a/${id}`]);

/** The dev server's `discoverPackages`: up to three folders down, each id once (the first by folder name), by id */
function discovered(folders: [string, string][]): [string, string][] {
  const found = new Map<string, string>();
  const byFolder = [...folders].sort(([, a], [, b]) => (a < b ? -1 : a > b ? 1 : 0));
  for (const [id, folder] of byFolder) if (!found.has(id)) found.set(id, folder);
  return [...found].sort(([a], [b]) => (a < b ? -1 : a > b ? 1 : 0));
}

// Folder "b": no index; packages found in it, some deeper, one too deep, one inside another, one also in "a"
const inB: [string, string][] = [];
for (let i = 0; i < 14; i++) {
  const id = i === 0 ? indexed[0] : newId();
  const depth = i === 1 ? 4 : i === 2 ? 3 : Math.floor(within(1, 3));
  const folder = `b/${Array.from({ length: depth }, (_, d) => `f${i}-${d}`).join("/")}`;
  files[`${folder}/mod.json`] = JSON.stringify(packageAt(folder, id));
  if (depth <= 3) inB.push([id, folder]);
  if (i === 3) files[`${folder}/inner/mod.json`] = JSON.stringify(packageAt(`${folder}/inner`, newId()));
}
// The same id twice in the folder: the first found, by folder name
const twice = newId();
for (const name of ["dup-a", "dup-b"]) {
  files[`b/${name}/mod.json`] = JSON.stringify(packageAt(`b/${name}`, twice));
  inB.push([twice, `b/${name}`]);
}
// A folder whose mod.json is broken or has no id is passed by
files["b/broken/mod.json"] = "{";
files["b/noid/mod.json"] = JSON.stringify({ format: 1, name: "no id" });
entries.push(...discovered(inB));

// The built-in content: the test Bonneville three folders down, and the Test Pad
files["builtin/cars/pontiac/mod.json"] = JSON.stringify(bonnevilleManifest, null, 2);
files["builtin/cars/pontiac/cars/bonneville-58/physics.json"] = bonnevillePhysics;
files["builtin/tracks/test_pad/track_data.json"] = "{}";
entries.push(...discovered([[bonnevilleManifest.id, "builtin/cars/pontiac"]]));

// --- The web's loader over them (mod-loader.ts `readAll` and `load`) ---

const known = modDefinitions();
const NOT_JSON = "(not JSON)";
const readJson = (path: string): unknown => {
  if (!(path in files)) throw new Error("not found");
  try {
    return JSON.parse(files[path]);
  } catch {
    throw new Error(NOT_JSON);
  }
};

interface Loaded {
  id: string;
  name: string;
  version: string;
  folder: string;
  manifest?: ModManifest;
  errors?: string[];
  profiles: Map<string, CarSimProfile>;
}
const packages: Loaded[] = [];
const seen = new Set<string>();
for (const [id, folder] of entries) {
  if (seen.has(id)) continue;
  seen.add(id);
  const pkg: Loaded = { id, name: id, version: "", folder, profiles: new Map() };
  try {
    const checked = validateModManifest(readJson(`${folder}/mod.json`), known);
    if (!checked.ok) pkg.errors = checked.errors;
    else if (checked.manifest.id !== id) pkg.errors = [`mod.json names the package "${checked.manifest.id}", but it is installed as "${id}"`];
    else {
      pkg.manifest = checked.manifest;
      pkg.name = checked.manifest.name;
      pkg.version = checked.manifest.version;
    }
  } catch (err) {
    pkg.errors = [`mod.json: ${(err as Error).message}`];
  }
  for (const c of pkg.manifest?.cars ?? []) {
    if (typeof c.physics === "string") continue;
    let file: unknown;
    try {
      file = readJson(`${folder}/${c.physics.file}`);
    } catch (err) {
      pkg.errors = [...(pkg.errors ?? []), `${c.physics.file}: ${(err as Error).message}`];
      continue;
    }
    const result = modCarProfile(pkg.manifest!, c, file, undefined);
    if (result.ok) pkg.profiles.set(c.id, result.profile);
    else pkg.errors = [...(pkg.errors ?? []), ...result.errors];
  }
  packages.push(pkg);
}
const tracks: TrackInfo[] = [];
const content = [];
for (const p of packages) {
  if (!p.manifest) continue;
  const origin: ModOrigin = { packageId: p.id, packageName: p.name, version: p.version };
  tracks.push(...modTrackInfos(p.manifest, origin));
  content.push({ manifest: p.manifest, origin, profiles: p.profiles });
}
registerModTracks(tracks);
registerModContent(content);
if (CARS.some((c) => !c.mod)) throw new Error("a game car is listed: the answers would hold cars the program hasn't");

const folderOf = new Map(packages.map((p) => [p.id, p.folder]));
/** A package file's URL as a path under the test's folder */
const local = (url: string | undefined, packageId: string | undefined) =>
  url && packageId ? `${folderOf.get(packageId)}/${decodeURIComponent(url.slice(`/mods/${packageId}/`.length))}` : url;

const carsOut = CARS.map((c) => ({
  id: c.id,
  classId: c.classId,
  title: c.title,
  sub: c.sub,
  badge: c.badge,
  quality: c.quality,
  credit: c.credit,
  physics: c.physics,
  year: c.year,
  model: local(c.modelUrl, c.mod?.packageId),
  mod: { packageId: c.mod?.packageId, packageName: c.mod?.packageName, version: c.mod?.version },
}));
const tracksOut = LISTED_TRACKS.map((t) => ({
  id: t.id,
  name: t.name,
  layout: t.layout,
  country: t.country,
  city: t.city,
  lengthM: t.lengthM,
  turns: t.turns,
  direction: t.direction,
  type: t.type,
  quality: t.quality,
  defaultTimeOfDay: t.defaultTimeOfDay,
  credit: t.credit,
  data: t.mod ? local(t.dataUrl, t.mod.packageId) : "builtin/tracks/test_pad/track_data.json",
  mod: t.mod ? { packageId: t.mod.packageId, packageName: t.mod.packageName, version: t.mod.version } : undefined,
}));
const venuesOut = CIRCUIT_VENUES.map((v) => ({ id: v.id, name: v.name, country: v.country, city: v.city, region: v.region, layouts: v.layouts.map((l) => l.id) }));
const packagesOut = packages.map((p) => ({
  id: p.id,
  name: p.name,
  version: p.version,
  folder: p.folder,
  ok: !!p.manifest,
  // A file that isn't JSON: "<file>: (not JSON)", as the parsers' words differ
  errors: p.errors ?? [],
}));

// --- Browser states ---

const carIds = CARS.map((c) => c.id);
const trackIds = CIRCUIT_VENUES.flatMap((v) => v.layouts.map((l) => l.id));
const venueIds = CIRCUIT_VENUES.map((v) => v.id);

const QUERY_WORDS = ["osnabruck", "Osnabrück", "OSNABRÜCK", "ring", "street", "oval", "road", "1958", "19", "pontiac",
  "mod", "installed", "italy", "europe", "other", "librecorsa", "alesund", "ålesund", "nandu", "elan", "ēlan", "zed",
  "gt3", "classic", "cars", "permanent", "hill", "climb", "drive", "·", "rwd", "e\u0301lan", "\u0301", "x", "sim",
  "orig", "nove", "me", "umlaut", "कि", "ⓐ\u20dd", "a\u0903"];
const queryOf = (): string => {
  if (chance(0.4)) return "";
  const words = Array.from({ length: chance(0.7) ? 1 : Math.floor(within(2, 4)) }, () => pick(QUERY_WORDS));
  const sep = () => pick([" ", "  ", "\t", "\u00a0", "\u3000"]);
  return (chance(0.2) ? sep() : "") + words.join(sep()) + (chance(0.2) ? sep() : "");
};

interface Library { favorites: { cars: string[]; circuits: string[] }; recent: { cars: string[]; circuits: string[] } }
const libraryOf = (): Library => ({
  favorites: { cars: some([...carIds, "lc26"], 0.25), circuits: some([...trackIds, "nowhere"], 0.25) },
  recent: {
    cars: some([...carIds, "lc26"], 0.3).sort(() => within(-1, 1)).slice(0, 12),
    circuits: some([...trackIds, "nowhere"], 0.3).sort(() => within(-1, 1)).slice(0, 12),
  },
});

/** A list as the test reads it: the items' ids */
function viewOut<T>(view: View<T>, groups: Group<T>[], idOf: (t: T) => string) {
  return {
    visible: view.visible.map(idOf),
    groups: view.groups.map((g) => ({ key: g.key, label: g.label, items: g.items.map(idOf), runs: g.runs.map((r) => ({ key: r.key, items: r.items.map(idOf) })) })),
    counts: groups.map((g) => g.filters.map((f) => view.countOf(g, f))),
    picked: groups.map((g) => view.pickOf(g)?.id ?? null),
    selected: view.selected ? idOf(view.selected) : null,
    narrowLabels: view.narrowLabels,
    filtered: view.filtered,
    sort: view.sort.id,
  };
}

/** Some picks, made one after another by the browsers' own rule */
function picksOf<T>(groups: Group<T>[]): { steps: [string, string][]; picks: Record<string, string> } {
  let picks: Record<string, string> = {};
  const steps: [string, string][] = [];
  for (let n = Math.floor(pick([0, 0, 1, 1, 2, 3, 5])); n > 0; n--) {
    const g = pick(groups);
    const id = chance(0.85) && g.filters.length ? pick(g.filters).id : pick(["all", "any", "gone"]);
    steps.push([g.id, id]);
    picks = picked(picks, g.id, id);
  }
  return { steps, picks };
}

const groupsOut = <T>(groups: Group<T>[]) => groups.map((g) => ({ id: g.id, label: g.label, anyLabel: g.anyLabel ?? null, filters: g.filters.map((f) => ({ id: f.id, label: f.label })) }));
const sortsOut = <T>(sorts: Sort<T>[]) => sorts.map((s) => ({ id: s.id, label: s.label, heading: s.heading ?? null, groupOrder: s.groupOrder ?? [] }));

const carCases = [];
for (let i = 0; i < 300; i++) {
  const library = libraryOf();
  const parts = carBrowser({ library }, () => [null, () => {}], useRefOnce, "", () => null, () => Infinity, txOf("carBrowser"), carClassesInUse,
    carClass, carQualityMeta, CAR_QUALITY_META, CARS, compareCarsByClassAndYear, F1_MOD_PHYSICS_OPTIONS);
  const { steps, picks } = picksOf(parts.filterGroups);
  const query = queryOf();
  const sortId = chance(0.9) ? pick(parts.sorts).id : "gone";
  const selectedId = chance(0.8) ? pick([...carIds, "gone"]) : undefined;
  const view = browserView<CarDefinition>(useMemo, CARS, (c: CarDefinition) => c.id, parts.searchText, parts.filterGroups, parts.sorts, query, picks, sortId, selectedId);
  carCases.push({
    library, query, steps, sortId, selectedId: selectedId ?? null,
    groups: i === 0 ? groupsOut(parts.filterGroups) : undefined,
    sorts: i === 0 ? sortsOut(parts.sorts) : undefined,
    view: viewOut(view, parts.filterGroups, (c) => c.id),
  });
}

/** Left somehow, and opened again with the same car in use or another */
const startCases = [];
for (let i = 0; i < 1500; i++) {
  const library = libraryOf();
  const parts = carBrowser({ library }, () => [null, () => {}], useRefOnce, "", () => null, () => Infinity, txOf("carBrowser"), carClassesInUse,
    carClass, carQualityMeta, CAR_QUALITY_META, CARS, compareCarsByClassAndYear, F1_MOD_PHYSICS_OPTIONS);
  const inUse = chance(0.95) ? pick(carIds) : "gone";
  const { steps, picks } = picksOf(parts.filterGroups);
  const left = chance(0.05) ? null : { query: queryOf(), picks, sortId: chance(0.9) ? pick(parts.sorts).id : "gone",
    selectedId: chance(0.9) ? pick([...carIds, "gone"]) : undefined, from: chance(0.4) ? inUse : pick([...carIds, "gone"]), scrollTop: 0, at: 0 };
  const start = browserStart(useStateOnce, left, { initialSelectedId: inUse }, CARS, (c: CarDefinition) => c.id, parts.searchText, parts.filterGroups, parts.sorts);
  startCases.push({ library, inUse, left: left && { query: left.query, steps, sortId: left.sortId, selectedId: left.selectedId ?? null, from: left.from }, start });
}

const circuitCases = [];
for (let i = 0; i < 300; i++) {
  const library = libraryOf();
  const trackId = chance(0.8) ? pick([...trackIds, "gone"]) : "";
  const layoutOf: Record<string, string> = {};
  for (const v of CIRCUIT_VENUES) if (v.layouts.length > 1 && chance(0.3)) layoutOf[v.id] = chance(0.9) ? pick(v.layouts).id : "gone";
  const parts = circuitBrowser({ library }, CIRCUIT_VENUES, trackId, layoutOf, useMemo, () => null, () => Infinity,
    txOf("circuitBrowser"), CIRCUIT_QUALITY_META, CIRCUIT_REGIONS, circuitRegionLabel, CIRCUIT_TYPE_LABELS, CIRCUIT_TYPES,
    LIBRECORSA_MODDER, circuitModder, circuitQualityMeta, circuitType);
  const { steps, picks } = picksOf(parts.filterGroups);
  const query = queryOf();
  const sortId = chance(0.9) ? pick(parts.sorts).id : "gone";
  const selectedId = chance(0.8) ? pick([...venueIds, "gone"]) : undefined;
  const view = browserView<CircuitVenue>(useMemo, CIRCUIT_VENUES, (v: CircuitVenue) => v.id, parts.searchText, parts.filterGroups, parts.sorts, query, picks, sortId, selectedId);
  circuitCases.push({
    library, trackId, layoutOf, query, steps, sortId, selectedId: selectedId ?? null,
    groups: i === 0 ? groupsOut(parts.filterGroups) : undefined,
    sorts: i === 0 ? sortsOut(parts.sorts) : undefined,
    favorites: CIRCUIT_VENUES.filter(parts.isFavorite).map((v) => v.id),
    view: viewOut(view, parts.filterGroups, (v) => v.id),
  });
}

const empty: Library = { favorites: { cars: [], circuits: [] }, recent: { cars: [], circuits: [] } };
const carParts = carBrowser({ library: empty }, () => [null, () => {}], useRefOnce, "", () => null, () => Infinity, txOf("carBrowser"), carClassesInUse,
  carClass, carQualityMeta, CAR_QUALITY_META, CARS, compareCarsByClassAndYear, F1_MOD_PHYSICS_OPTIONS);
const circuitParts = circuitBrowser({ library: empty }, CIRCUIT_VENUES, "", {}, useMemo, () => null, () => Infinity,
  txOf("circuitBrowser"), CIRCUIT_QUALITY_META, CIRCUIT_REGIONS, circuitRegionLabel, CIRCUIT_TYPE_LABELS, CIRCUIT_TYPES,
  LIBRECORSA_MODDER, circuitModder, circuitQualityMeta, circuitType);

/** The facts lines and search texts of made-up cars beyond the packages' (years said or not, subs of every shape) */
const factCars = Array.from({ length: 400 }, (_, i) => {
  const year = pick([1958, 1966, 2001, 19, 2026]);
  const parts = Array.from({ length: Math.floor(within(0, 4)) }, () => pick([`${year}`, `${year} GTX`, "x", "", `1${year}`, "élan", "ßpeed", `${year}5`, "4.0 L", "\u{1D538}lpha", "ŉo"]));
  return { id: `f${i}`, classId: pick(["road", "gt3", "f1", "classic", "proto", "hypercar", "stock", "fs"]), title: pick([...TITLES, `${year} Car`, `Car ${year}`, `Car${year}`]),
    sub: parts.join(pick([" · ", " ·", "·", " · "])), badge: "B", quality: "mod", year, credit: { author: pick(AUTHORS) } } as unknown as CarDefinition;
});
const facts = factCars.map((c) => ({ title: c.title, sub: c.sub, classId: c.classId, year: c.year, card: carParts.cardFacts(c), detail: carParts.detailFacts(c), search: carParts.searchText(c) }));

/** The web's region of each country in its table, cut out of track-registry.ts, and of some that aren't */
const registrySource = read("src/lib/track-registry.ts");
const regionTable = cutBetween(registrySource, "const COUNTRY_REGION", "};");
const countries = [...regionTable.matchAll(/^\s*(?:"([^"]+)"|(\w+)):/gm)].map((m) => m[1] ?? m[2]);
if (countries.length < 30) throw new Error("COUNTRY_REGION's countries weren't found");
const regions = [...countries, "Atlantis", "LibreCorsa", "italy", "Italy ", ""].map((country) => [country, circuitRegion({ country })]);

const out = {
  regions,
  files,
  places: { modFolders: ["a", "b"], builtIn: "builtin" },
  packages: packagesOut,
  cars: carsOut,
  tracks: tracksOut,
  venues: venuesOut,
  carSearch: CARS.map(carParts.searchText),
  circuitSearch: CIRCUIT_VENUES.map(circuitParts.searchText),
  carCases,
  startCases,
  circuitCases,
  facts,
};
process.stderr.write(`${packages.length} packages (${packages.filter((p) => p.manifest).length} taken), ${CARS.length} cars, ${trackIds.length} circuits in ${CIRCUIT_VENUES.length} venues\n`);
process.stdout.write(JSON.stringify(out) + "\n");
