/**
 * How the web version's HUD editor moves and resizes a panel, and where it puts its bar, for `tests/hud_parts_test.cpp`:
 * fingerprints over made-up panels and windows. The editor doesn't export these, so their text is taken out of
 * `HudEditor.tsx` and run. From the repository's root:
 *
 *   npx tsx native/tools/hud-parts-reference.ts > native/tests/hud_parts_reference.inc
 */
import { readFileSync } from "node:fs";
import { transformSync } from "esbuild";
import * as parts from "../../src/lib/settings/hud-parts";
import { printFingerprints, within } from "./fingerprint";

const source = readFileSync("src/components/hud/HudEditor.tsx", "utf8");
/** The source from one text up to another, which must be there once in that order */
const cut = (from: string, to: string): string => {
  const start = source.indexOf(from);
  const end = source.indexOf(to, start);
  if (start < 0 || end < 0) throw new Error(`HudEditor.tsx changed: ${from}`);
  return source.slice(start, end);
};
const code = [
  cut("const HANDLE:", "/** A touch cluster grows"),
  cut("const clamp =", "/** The visible extent"),
  cut("const overlapArea", "const inside ="),
  cut("function handleBox", "/** A press that moves less"),
  cut("function barPlaceFor", "const isCoarse"),
  `function drag(d, dx, dy, width, height) {
     let out; const window = { innerHeight: height }; const uiViewportWidth = () => width; const uiFrame = () => null;
     const setHudPart = (id, part) => { out = part; };
     ${cut("const setScale = (target", "// Follow the panels")}
     (() => { ${cut("const part = d.part as HudPart;", "const target = latest.current.touchTarget;").replace(/return;\s*\}\s*$/, "return;")} })();
     return out; }`,
  "return { HANDLE, handleBox, barPlaceFor, drag };",
].join("\n");
const js = transformSync(`function editor() {${code}}`, { loader: "ts" }).code;
const web = new Function(...Object.keys(parts), `${js} return editor();`)(...Object.values(parts));

type Box = { left: number; top: number; width: number; height: number };
const chance = (share: number) => within(0, 1) < share;
const whole = (lo: number, hi: number) => Math.floor(within(lo, hi));
const windowOf = () => ({ width: whole(700, 3900), height: chance(0.2) ? whole(360, 560) : whole(560, 2200) });
const boxIn = (w: number, h: number): Box => {
  const width = whole(20, w * 0.4);
  const height = whole(16, h * 0.4);
  return { left: whole(0, w - width), top: whole(0, h - height), width, height };
};
const partOf = () => ({ x: within(-60, 60), y: within(-60, 60), scale: within(0.5, 2) });

const dragged = (): number[] => {
  const { width, height } = windowOf();
  const id = parts.HUD_PART_IDS[whole(0, 9)];
  const mode = chance(0.5) ? "move" : "scale";
  const d = { target: { kind: "hud", id }, mode, part: partOf(), box: boxIn(width, height) };
  const out = web.drag(d, whole(-width, width), whole(-height, height), width, height);
  const kept = parts.cleanHudPart(out, id) ?? parts.NO_HUD_PART;
  return [out.x, out.y, out.scale, kept.x, kept.y, kept.scale];
};

const handles = (): number[] => {
  const id = parts.HUD_PART_IDS[whole(0, 9)];
  const box = web.handleBox(boxIn(1920, 1080), web.HANDLE[id], false);
  return [box.left, box.top, box.width, box.height];
};

const bar = (): number[] => {
  const { width, height } = windowOf();
  const reach = Array.from({ length: whole(0, 9) }, () => ({ box: boxIn(width, height), weight: chance(0.2) ? 4 : 1 }));
  const at = web.barPlaceFor(reach, { width: chance(0.1) ? width : 560, height: whole(80, 200) }, width, height);
  return [at.x, at.y];
};

printFingerprints("hud-parts-reference.ts", 1000, { dragged, handles, bar });
