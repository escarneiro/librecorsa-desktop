/**
 * The lucide icons the interface uses, as the web version draws them (lucide-react), for `app/qml/ui/icons.js`: each
 * one's shapes as SVG paths on a 24 by 24 grid, stroked 2 wide. From the repository's root, after changing the list:
 *
 *   npx tsx native/tools/export-icons.ts
 */
import { readFileSync, writeFileSync } from "node:fs";
import path from "node:path";
import { pathToFileURL } from "node:url";

/** By the web's names (kebab case), in the order they are written */
const ICONS = ["inbox", "play", "plus", "rotate-ccw", "search", "settings", "trash-2"];

type Node = [string, Record<string, string>];
const lucide = path.dirname(require.resolve("lucide-react/package.json"));

async function nodesOf(name: string): Promise<Node[]> {
  const file = path.join(lucide, "dist/esm/icons", `${name}.mjs`);
  const icon = (await import(pathToFileURL(file).href)) as { __iconData?: { node: Node[] }; default: unknown };
  // An alias holds only the icon it stands for
  if (icon.__iconData) return icon.__iconData.node;
  const alias = /export \{ default \} from '\.\/([a-z0-9-]+)\.mjs'/.exec(readFileSync(file, "utf8"));
  if (!alias) throw new Error(`${name}: no shapes in ${file}`);
  return nodesOf(alias[1]);
}

const n = (v: string | undefined, what: string): number => {
  const x = Number(v ?? "0");
  if (!Number.isFinite(x)) throw new Error(`${what} is ${v}`);
  return x;
};

/** One shape as a path */
function pathOf([kind, a]: Node, where: string): string {
  switch (kind) {
    case "path":
      return a.d;
    case "line":
      return `M${a.x1} ${a.y1}L${a.x2} ${a.y2}`;
    case "polyline":
    case "polygon": {
      const p = a.points.trim().split(/[\s,]+/);
      let d = `M${p[0]} ${p[1]}`;
      for (let i = 2; i < p.length; i += 2) d += `L${p[i]} ${p[i + 1]}`;
      return kind === "polygon" ? `${d}Z` : d;
    }
    case "circle": {
      const [cx, cy, r] = [n(a.cx, where), n(a.cy, where), n(a.r, where)];
      return `M${cx - r} ${cy}a${r} ${r} 0 1 0 ${2 * r} 0a${r} ${r} 0 1 0 ${-2 * r} 0Z`;
    }
    case "ellipse": {
      const [cx, cy, rx, ry] = [n(a.cx, where), n(a.cy, where), n(a.rx, where), n(a.ry, where)];
      return `M${cx - rx} ${cy}a${rx} ${ry} 0 1 0 ${2 * rx} 0a${rx} ${ry} 0 1 0 ${-2 * rx} 0Z`;
    }
    case "rect": {
      const [x, y, w, h] = [n(a.x, where), n(a.y, where), n(a.width, where), n(a.height, where)];
      const r = Math.min(n(a.rx ?? a.ry, where), w / 2, h / 2);
      if (r === 0) return `M${x} ${y}h${w}v${h}h${-w}Z`;
      return (
        `M${x + r} ${y}h${w - 2 * r}a${r} ${r} 0 0 1 ${r} ${r}v${h - 2 * r}a${r} ${r} 0 0 1 ${-r} ${r}` +
        `h${-(w - 2 * r)}a${r} ${r} 0 0 1 ${-r} ${-r}v${-(h - 2 * r)}a${r} ${r} 0 0 1 ${r} ${-r}Z`
      );
    }
    default:
      throw new Error(`${where}: no way to draw a ${kind}`);
  }
}

async function main(): Promise<void> {
  const version = JSON.parse(readFileSync(path.join(lucide, "package.json"), "utf8")).version as string;
  const lines: string[] = [];
  for (const name of ICONS) {
    const paths = (await nodesOf(name)).map((node, i) => pathOf(node, `${name}[${i}]`));
    lines.push(`    ${JSON.stringify(name)}: ${JSON.stringify(paths)}`);
  }
  const out = path.join(__dirname, "../app/qml/ui/icons.js");
  writeFileSync(
    out,
    `// Made by native/tools/export-icons.ts from lucide-react ${version}: don't change it by hand.\n` +
      "// Lucide (ISC License), some icons from Feather (MIT License): third_party/lucide/LICENSE.\n" +
      ".pragma library\n\n" +
      "/// Each icon's shapes as SVG paths on a 24 by 24 grid, drawn with round 2-wide strokes and no fill\n" +
      `var shapes = {\n${lines.join(",\n")}\n};\n`,
  );
  console.log(`${ICONS.length} icons written to ${path.relative(process.cwd(), out)}`);
}

void main();
