/**
 * The web's menu cursor search (`nearest` in src/components/menu/useFocusNav.ts) over made-up screens of boxes, as a
 * fingerprint for tests/menu_nav_test.cpp. `nearest` isn't exported, so its source and boxOf's are cut out of the file
 * and run as they are, on stand-in elements that only have a box.
 *
 *   npx tsx native/tools/menu-nav-reference.ts > native/tests/menu_nav_reference.inc
 */
import { readFileSync } from "node:fs";
import { transformSync } from "esbuild";
import { around, printFingerprints, within } from "./fingerprint";

const COUNT = 100000;
const source = readFileSync(new URL("../../src/components/menu/useFocusNav.ts", import.meta.url), "utf8");

/** One top-level function of the file, by name, as JavaScript */
function cut(name: string): string {
  const start = source.indexOf(`function ${name}(`);
  if (start < 0) throw new Error(`no function ${name} in useFocusNav.ts`);
  const open = source.indexOf("{", source.indexOf(")", start));
  let depth = 0;
  for (let i = open; i < source.length; i++) {
    if (source[i] === "{") depth++;
    else if (source[i] === "}" && --depth === 0) {
      return transformSync(source.slice(start, i + 1), { loader: "ts" }).code;
    }
  }
  throw new Error(`function ${name} doesn't end`);
}

type Box = { left: number; top: number; width: number; height: number; right: number; bottom: number };
type Element = { box: Box; closest: () => null; getBoundingClientRect: () => Box };
// boxOf asks for a setting row and a label around the element: the stand-ins are in neither
const nearest = new Function("FOCUSABLE", "landable", `${cut("boxOf")}\n${cut("nearest")}\nreturn nearest;`)("", () => true) as (
  from: Element,
  items: Element[],
  dir: string,
) => Element | null;

const element = (left: number, top: number, width: number, height: number): Element => {
  const box = { left, top, width, height, right: left + width, bottom: top + height };
  return { box, closest: () => null, getBoundingClientRect: () => box };
};

/** A part's box: on a 40 px grid, often lined up with others (the ties), or anywhere */
function box(): Element {
  if (within(0, 1) < 0.5) {
    const size = () => (1 + Math.floor(within(0, 4))) * 40 - (within(0, 1) < 0.3 ? 0 : 8);
    return element(Math.floor(within(0, 10)) * 40, Math.floor(within(0, 10)) * 40, size(), size());
  }
  return element(around(-50, 1400), around(-50, 900), within(0, 400), within(0, 200));
}

const DIRS = ["up", "down", "left", "right"];

printFingerprints("menu-nav-reference.ts", COUNT, {
  nearest: () => {
    const count = 1 + Math.floor(within(0, 12));
    const dir = DIRS[Math.floor(within(0, 4))];
    const from = box();
    const items: Element[] = [];
    for (let k = 0; k < count; k++) items.push(within(0, 1) < 0.05 ? element(from.box.left, from.box.top, from.box.width, from.box.height) : box());
    if (within(0, 1) < 0.3) items.push(from);
    const found = nearest(from, items, dir);
    return found === null ? -1 : items.indexOf(found);
  },
});
