/**
 * The interface's icons as the web version draws them, for `app/qml/ui/icons.js`: every concept of the web's icon
 * registry (`src/components/ui/icons/registry.ts`, lucide's icons and the project's own symbols), and a few lucide
 * icons by their own names for the kit. Each is rendered as React renders it and kept as SVG paths on its 24 by 24
 * grid: what is stroked (round, 2 wide) and what is filled. From the repository's root, after a change to the
 * registry or the list below:
 *
 *   npx tsx native/tools/export-icons.ts
 */
import { readFileSync, writeFileSync } from "node:fs";
import path from "node:path";
import React from "react";
import { renderToStaticMarkup } from "react-dom/server";
import * as lucide from "lucide-react";
import { FILLED_ICONS, ICONS, type IconName } from "../../src/components/ui/icons/registry";

/** Lucide icons the kit names directly, as the web's kit does (`icon20(Play)`), as "lucide/" and lucide's own name */
const LUCIDE_BY_NAME: Record<string, keyof typeof lucide> = {
  "gamepad-2": "Gamepad2",
  accessibility: "Accessibility",
  inbox: "Inbox",
  "key-round": "KeyRound",
  monitor: "Monitor",
  play: "Play",
  plus: "Plus",
  "rotate-ccw": "RotateCcw",
  search: "Search",
  settings: "Settings",
  "trash-2": "Trash2",
  "volume-2": "Volume2",
};

type Glyph = React.ComponentType<{ size?: number; strokeWidth?: number; fill?: string }>;

const num = (attrs: Record<string, string>, key: string, where: string): number => {
  const x = Number(attrs[key] ?? "0");
  if (!Number.isFinite(x)) throw new Error(`${where}: ${key} is ${attrs[key]}`);
  return x;
};

const NUMBER = String.raw`[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?`;

/**
 * A path whose first moveto is written "m" (absolute there, as nothing comes before it) with an absolute "M": joined
 * after another path it would be taken from that one's end. The pairs after it stay relative lines, so they get "l".
 */
function absoluteStart(d: string): string {
  const first = new RegExp(String.raw`^\s*m\s*(${NUMBER})[\s,]*(${NUMBER})`).exec(d);
  if (!first) return d.trim();
  const rest = d.slice(first[0].length).trim();
  const more = rest !== "" && !/^[a-zA-Z]/.test(rest);
  return `M${first[1]} ${first[2]}${more ? "l" : ""}${rest}`;
}

/** One SVG element as a path */
function pathOf(tag: string, a: Record<string, string>, where: string): string {
  switch (tag) {
    case "path":
      return absoluteStart(a.d);
    case "line":
      return `M${a.x1} ${a.y1}L${a.x2} ${a.y2}`;
    case "polyline":
    case "polygon": {
      const p = a.points.trim().split(/[\s,]+/);
      let d = `M${p[0]} ${p[1]}`;
      for (let i = 2; i < p.length; i += 2) d += `L${p[i]} ${p[i + 1]}`;
      return tag === "polygon" ? `${d}Z` : d;
    }
    case "circle":
    case "ellipse": {
      const cx = num(a, "cx", where);
      const cy = num(a, "cy", where);
      const rx = tag === "circle" ? num(a, "r", where) : num(a, "rx", where);
      const ry = tag === "circle" ? rx : num(a, "ry", where);
      return `M${cx - rx} ${cy}a${rx} ${ry} 0 1 0 ${2 * rx} 0a${rx} ${ry} 0 1 0 ${-2 * rx} 0Z`;
    }
    case "rect": {
      const [x, y, w, h] = [num(a, "x", where), num(a, "y", where), num(a, "width", where), num(a, "height", where)];
      const r = Math.min(num(a, a.rx !== undefined ? "rx" : "ry", where), w / 2, h / 2);
      if (r === 0) return `M${x} ${y}h${w}v${h}h${-w}Z`;
      return (
        `M${x + r} ${y}h${w - 2 * r}a${r} ${r} 0 0 1 ${r} ${r}v${h - 2 * r}a${r} ${r} 0 0 1 ${-r} ${r}` +
        `h${-(w - 2 * r)}a${r} ${r} 0 0 1 ${-r} ${-r}v${-(h - 2 * r)}a${r} ${r} 0 0 1 ${r} ${-r}Z`
      );
    }
    default:
      throw new Error(`${where}: no way to draw a <${tag}>`);
  }
}

/** A rounded rect turned by `rotate(angle cx cy)`: its corners' arcs are round, so turning their ends turns them */
function rotatedRect(a: Record<string, string>, where: string): string {
  const turn = /^rotate\((-?[\d.]+)[ ,]+(-?[\d.]+)[ ,]+(-?[\d.]+)\)$/.exec(a.transform.trim());
  if (!turn) throw new Error(`${where}: transform ${a.transform}`);
  const [deg, cx, cy] = turn.slice(1).map(Number);
  const c = Math.cos((deg * Math.PI) / 180);
  const s = Math.sin((deg * Math.PI) / 180);
  const r2 = (n: number) => Math.round(n * 1000) / 1000;
  const p = (x: number, y: number) => `${r2(cx + (x - cx) * c - (y - cy) * s)} ${r2(cy + (x - cx) * s + (y - cy) * c)}`;
  const [x, y, w, h] = [num(a, "x", where), num(a, "y", where), num(a, "width", where), num(a, "height", where)];
  const r = Math.min(num(a, a.rx !== undefined ? "rx" : "ry", where), w / 2, h / 2);
  const arc = (x2: number, y2: number) => `A${r} ${r} 0 0 1 ${p(x2, y2)}`;
  return (
    `M${p(x + r, y)}L${p(x + w - r, y)}${arc(x + w, y + r)}L${p(x + w, y + h - r)}${arc(x + w - r, y + h)}` +
    `L${p(x + r, y + h)}${arc(x, y + h - r)}L${p(x, y + r)}${arc(x + r, y)}Z`
  );
}

const attributesOf = (text: string): Record<string, string> =>
  Object.fromEntries([...text.matchAll(/([a-zA-Z][a-zA-Z0-9-]*)="([^"]*)"/g)].map((m) => [m[1], m[2]]));

/** What is stroked and what is filled, each as one path; `both` is stroked and filled alike */
function shapesOf(Glyph: Glyph, filled: boolean, where: string): { stroke: string; fill: string; both: string } {
  const svg = renderToStaticMarkup(React.createElement(Glyph, { size: 24, strokeWidth: 2, fill: filled ? "currentColor" : "none" }));
  const root = attributesOf(/^<svg([^>]*)>/.exec(svg)![1]);
  if (root.viewBox !== "0 0 24 24") throw new Error(`${where}: viewBox ${root.viewBox}`);
  const out = { stroke: [] as string[], fill: [] as string[], both: [] as string[] };
  for (const m of svg.matchAll(/<(path|circle|ellipse|rect|line|polyline|polygon)\b([^>]*?)\/?>/g)) {
    const a = attributesOf(m[2]);
    if (a.transform) {
      if (m[1] !== "rect") throw new Error(`${where}: a transform on a <${m[1]}>`);
      const d = rotatedRect(a, where);
      if ((a.fill ?? root.fill) !== "none") throw new Error(`${where}: a filled rotated rect`);
      out.stroke.push(d);
      continue;
    }
    const fill = (a.fill ?? root.fill) !== "none";
    const stroke = (a.stroke ?? root.stroke) !== "none";
    const d = pathOf(m[1], a, where);
    if (fill && stroke) out.both.push(d);
    else if (fill) out.fill.push(d);
    else if (stroke) out.stroke.push(d);
  }
  if (out.stroke.length + out.fill.length + out.both.length === 0) throw new Error(`${where}: nothing drawn`);
  return { stroke: out.stroke.join(" "), fill: out.fill.join(" "), both: out.both.join(" ") };
}

const lines: string[] = [];
const named = new Set<string>();
const add = (name: string, Glyph: Glyph, filled: boolean) => {
  if (named.has(name)) throw new Error(`${name} twice`);
  named.add(name);
  const s = shapesOf(Glyph, filled, name);
  const parts = Object.entries(s)
    .filter(([, d]) => d !== "")
    .map(([k, d]) => `${k}: ${JSON.stringify(d)}`);
  lines.push(`    ${JSON.stringify(name)}: { ${parts.join(", ")} }`);
};
for (const name of Object.keys(ICONS).sort() as IconName[]) add(name, ICONS[name] as Glyph, FILLED_ICONS.has(name));
for (const [name, component] of Object.entries(LUCIDE_BY_NAME)) add(`lucide/${name}`, lucide[component] as Glyph, false);

const version = JSON.parse(readFileSync(path.join(__dirname, "../../node_modules/lucide-react/package.json"), "utf8"))
  .version as string;
const out = path.join(__dirname, "../app/qml/ui/icons.js");
writeFileSync(
  out,
  `// Made by native/tools/export-icons.ts from the web's icon registry and lucide-react ${version}: don't change it by\n` +
    "// hand. Lucide (ISC License), some icons from Feather (MIT License): third_party/lucide/LICENSE; the project's own\n" +
    "// symbols (src/components/ui/icons/custom) are the game's.\n" +
    ".pragma library\n\n" +
    "/// Each icon on a 24 by 24 grid: `stroke` drawn with round 2-wide lines, `fill` filled, `both` both\n" +
    `var shapes = {\n${lines.join(",\n")}\n};\n`,
);
console.log(`${lines.length} icons written to ${path.relative(process.cwd(), out)}`);
