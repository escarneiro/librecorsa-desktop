/**
 * What the web version's HUD map makes of some circuits, for `tests/hud_map_test.cpp` to compare `hud/hud_map` with:
 * the outline (`buildHudMap`) of the Test Pad, the hilly made-up circuit (`tests/hilly_track.json`), that circuit
 * turned, mirrored and as a point-to-point course; places and headings on it (`mapPoint`, `mapHeading`); and the
 * Blade's map itself (`BladeMap`), rendered to HTML with React as in the browser, whole and zoomed round the car, its
 * SVG read back out. The circuits' files go in the output, for the test to load as the program does. From the
 * repository's root:
 *
 *   npx tsx native/tools/hud-map-reference.ts > native/tests/hud_map_reference.json
 */
import "./css-stub";
import { readFileSync } from "node:fs";
import React from "react";
import { renderToStaticMarkup } from "react-dom/server";
import { HotHudProvider } from "../../src/components/hud/hot-hud";
import { BladeMap } from "../../src/components/hud/styles/BladeOrder";
import { buildHudMap, mapHeading, mapPoint } from "../../src/components/hud/styles/hud-style-parts";
import { getActiveTrackData, setActiveTrack, type RawTrackJson } from "../../src/lib/track-data";

// mulberry32
let seed = 20261221;
const random = () => {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const pick = <T,>(list: readonly T[]) => list[Math.floor(random() * list.length)];

const read = (file: string) => readFileSync(file, "utf8");
const hilly = read("native/tests/hilly_track.json");

/** The hilly circuit's points moved: turned by `deg` about the origin (the lap's length stays), and mirrored */
function moved(deg: number, mirror: boolean): string {
  const raw = JSON.parse(hilly);
  const a = (deg * Math.PI) / 180;
  for (const s of raw.samples) {
    const [x, y, z] = s.p as number[];
    const zz = mirror ? -z : z;
    s.p = [Number((x * Math.cos(a) - zz * Math.sin(a)).toFixed(4)), y, Number((x * Math.sin(a) + zz * Math.cos(a)).toFixed(4))];
  }
  return JSON.stringify(raw);
}

/** The hilly circuit as a hill climb: its start a little way round, its finish and the road's end before it */
function pointToPoint(): string {
  const raw = JSON.parse(hilly);
  const L = raw.metadata.lengthMeters;
  raw.metadata.pointToPoint = { startS: Number((0.18 * L).toFixed(3)), finishS: Number((0.93 * L).toFixed(3)), endS: Number((0.97 * L).toFixed(3)) };
  return JSON.stringify(raw);
}

const CIRCUITS: [string, string][] = [
  ["test_pad", read("test-content/tracks/test_pad/track_data.json")],
  ["hilly", hilly],
  ["hilly_turned", moved(30, false)],
  ["hilly_upright", moved(90, false)],
  ["hilly_mirrored", moved(-115, true)],
  ["hilly_climb", pointToPoint()],
];

const one = (html: string, re: RegExp, what: string) => {
  const m = re.exec(html);
  if (!m) throw new Error(`no ${what} in ${html.slice(0, 600)}`);
  return m;
};

/** The Blade map's SVG as numbers' texts, as React wrote them */
function shownMap(html: string) {
  const svg = one(html, /<svg[^>]*viewBox="([^"]*)" width="([^"]*)" height="([^"]*)"/, "svg");
  const strokes = [...html.matchAll(/<path d="[^"]*"[^>]*stroke-width="([^"]*)"/g)].map((m) => m[1]);
  const lines = [...html.matchAll(/<line x1="([^"]*)" y1="([^"]*)" x2="([^"]*)" y2="([^"]*)"[^>]*stroke-width="([^"]*)"/g)];
  const circles = [...html.matchAll(/<circle cx="([^"]*)" cy="([^"]*)" r="([^"]*)"([^>]*)>/g)];
  const car = circles[circles.length - 1];
  const ring = circles.find((c) => / stroke-opacity="0.16"/.test(c[4]));
  return {
    viewBox: svg[1],
    width: svg[2],
    height: svg[3],
    rotation: /transform="rotate\(([^ ]*) /.exec(html)?.[1] ?? null,
    strokes,
    startLine: lines.map((l) => l.slice(1, 6)),
    clip: /<clipPath[^>]*><circle cx="([^"]*)" cy="([^"]*)" r="([^"]*)"/.exec(html)?.slice(1, 4) ?? null,
    ring: ring ? [ring[1], ring[2], ring[3], one(ring[4], /stroke-width="([^"]*)"/, "ring width")[1]] : null,
    car: [car[1], car[2], car[3], one(car[4], /stroke-width="([^"]*)"/, "car edge")[1]],
  };
}

const progressOf = () =>
  random() < 0.1 ? pick([0, 1, -0, 0.5, 0.999999, 1e-9, -0.25, 1.75, -3.2, 2, 1e-300]) : random() < 0.1 ? -2 + 5 * random() : random();

const replacer = (_: string, v: unknown) => (Object.is(v, -0) ? { number: "-0" } : v);
const out = CIRCUITS.map(([id, text]) => {
  setActiveTrack(id, JSON.parse(text) as RawTrackJson);
  const track = getActiveTrackData(1200);
  const map = buildHudMap(track);
  const places = Array.from({ length: 600 }, () => {
    const progress = progressOf();
    return { progress, point: mapPoint(map, progress), heading: mapHeading(map, progress) };
  });
  const views = Array.from({ length: 300 }, (_, i) => {
    const progress = progressOf();
    const local = i % 2 === 1;
    const t = { trackProgress: progress, bestLapTimeMs: null, lastLapTimeMs: null };
    // As its layout draws it with no writer: the values come from the render
    const layer = { writer: null, ctx: { t: t as never, deltaS: null, lapInvalid: false, ersState: "neutral" as const } };
    const drawn = React.createElement(BladeMap, { map, t: t as never, local, label: "Map" });
    const html = renderToStaticMarkup(React.createElement(HotHudProvider, { value: layer }, drawn)).replace(/<!-- -->/g, "");
    if (!html.includes(`d="${map.path}"`)) throw new Error("the map's path isn't drawn as built");
    return { progress, local, shown: shownMap(html) };
  });
  return {
    id,
    track: text,
    map: { w: map.w, h: map.h, path: map.path, lengthM: map.lengthM, unitsPerM: map.unitsPerM, points: map.points },
    places,
    views,
  };
});
process.stdout.write(`${JSON.stringify(out, replacer)}\n`);
