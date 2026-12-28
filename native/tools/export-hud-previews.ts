/**
 * The pictures of the HUD's layouts for the Settings screen, `app/hud/ID.png`: the web version's own drawings
 * (`components/settings/hud-preview.tsx`), 480 x 270, with its colours put in. From the repository's root:
 *
 *   npx tsx native/tools/export-hud-previews.ts blade trackside bare
 */
import "./css-stub";
import { mkdirSync, readFileSync } from "node:fs";
import path from "node:path";
import React from "react";
import { renderToStaticMarkup } from "react-dom/server";
import sharp from "sharp";
import { HudPreview } from "../../src/components/settings/hud-preview";
import type { HudPreset } from "../../src/lib/settings/hud-layouts";

const ROOT = path.resolve(__dirname, "../..");
const css = ["globals.css", "palette.css"].map((name) => readFileSync(path.join(ROOT, "src/app", name), "utf8")).join("\n");
// The first of each: later ones are the other palettes'
const colours = new Map([...css.matchAll(/--([\w-]+):\s*([^;]+);/g)].reverse().map((m) => [m[1], m[2].trim()]));
const colourOf = (name: string): string => {
  const found = colours.get(name);
  if (!found) throw new Error(`No colour ${name}`);
  return found.replace(/var\(--([\w-]+)\)/g, (_, other: string) => colourOf(other));
};

const out = path.join(ROOT, "native/app/hud");
mkdirSync(out, { recursive: true });
(async () => {
  for (const preset of process.argv.slice(2)) {
    const svg = renderToStaticMarkup(React.createElement(HudPreview, { preset: preset as HudPreset }))
      .replace("<svg ", '<svg xmlns="http://www.w3.org/2000/svg" width="480" height="270" ')
      .replace(/var\(--([\w-]+)\)/g, (_, name: string) => colourOf(name));
    await sharp(Buffer.from(svg)).png({ palette: true }).toFile(path.join(out, `${preset}.png`));
  }
})();
