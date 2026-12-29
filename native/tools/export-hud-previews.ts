/**
 * The pictures of the HUD's layouts for the Settings screen, `app/hud/ID.png`: the web version's own drawings
 * (`components/settings/hud-preview.tsx`), 480 x 270, with its colours put in. From the repository's root:
 *
 *   npx tsx native/tools/export-hud-previews.ts blade trackside bare
 */
import "./css-stub";
import { existsSync, mkdirSync, readFileSync } from "node:fs";
import path from "node:path";
import React from "react";
import { renderToStaticMarkup } from "react-dom/server";
import sharp from "sharp";
import { HudPreview } from "../../src/components/settings/hud-preview";
import type { HudPreset } from "../../src/lib/settings/hud-layouts";

const ROOT = path.resolve(__dirname, "../..");
const css = ["globals.css", "palette.css"].map((name) => readFileSync(path.join(ROOT, "src/app", name), "utf8")).join("\n");
// The first of each: later ones are the other palettes'
const coloursIn = (text: string): [string, string][] =>
  [...text.matchAll(/--([\w-]+):\s*([^;]+);/g)].reverse().map((m) => [m[1], m[2].trim()]);
const shared = coloursIn(css);

/** Grand Prix's picture is of its face round an open car's halo, which the port doesn't have: the other one, drawn here */
const plate = (x: number, y: number, w: number, h: number) =>
  `<rect x="${x}" y="${y}" width="${w}" height="${h}" rx="1" fill="#0b0e14" stroke="#ffffff" stroke-opacity="0.2" stroke-width="0.4"/>`;
const bar = (x: number, y: number, w: number, h = 1.1, fill = "#c5cbd8") => `<rect x="${x}" y="${y}" width="${w}" height="${h}" rx="0.5" fill="${fill}"/>`;
const ring = (cx: number, share: number, colour: string) =>
  `<circle cx="${cx}" cy="79" r="6.4" fill="#0a0c10" stroke="#ffffff" stroke-opacity="0.2" stroke-width="0.4"/>` +
  `<circle cx="${cx}" cy="79" r="5" fill="none" stroke="${colour}" stroke-width="0.9" stroke-dasharray="${share * 31.4} 40" transform="rotate(140 ${cx} 79)"/>`;
const GRAND_PRIX = [
  plate(3, 3, 25, 22),
  bar(5, 5, 4, 1.3, "#e10600"), bar(18, 5, 8, 1.3),
  ...[0, 1, 2, 3, 4].map((i) => bar(5, 9.4 + i * 3, 10) + bar(20, 9.4 + i * 3, 6)),
  plate(138, 3, 19, 14),
  `<path d="M141.5 11 L146 6 L149 8.5 L154 8 L152 13 L147 12 Z" fill="none" stroke="#00e5ff" stroke-width="0.9" stroke-linejoin="round"/>`,
  plate(3, 77, 28, 10),
  bar(4.2, 78.2, 8, 1.2, "#b14cff"), bar(13, 78.2, 8, 1.2, "#00e676"), bar(21.8, 78.2, 8, 1.2, "#38bdf8"),
  bar(5, 81.6, 5), bar(17, 81.4, 12, 1.6), bar(3.4, 84.4, 11, 2.2, "#00e676"),
  `<path d="M70 76 L90 76 L90 82 L86 85 L74 85 L70 82 Z" fill="#0a0c10"/>`,
  ring(67, 0.4, "#fbbf24"), ring(93, 0.6, "#ffffff"),
  bar(78.6, 77.6, 2.8, 4.8, "#f5f7fa"), bar(80, 83.4, 4, 0.5, "#a3e635"),
  plate(137, 76, 20, 11),
  ...[[141, 79], [153, 79], [141, 84], [153, 84]].map(([x, y]) => `<circle cx="${x}" cy="${y}" r="1.6" fill="none" stroke="#22c55e" stroke-width="0.6"/>`),
  `<rect x="145" y="78" width="4" height="7" rx="1" fill="#ffffff" fill-opacity="0.15"/>`,
].join("");

const out = path.join(ROOT, "native/app/hud");
mkdirSync(out, { recursive: true });
(async () => {
  for (const preset of process.argv.slice(2)) {
    // The layouts after other projects' have colours of their own
    const own = path.join(ROOT, "src/components/hud/styles", `${preset}.module.css`);
    const colours = new Map([...shared, ...(existsSync(own) ? coloursIn(readFileSync(own, "utf8")) : [])]);
    const colourOf = (name: string): string => {
      const found = colours.get(name);
      if (!found) throw new Error(`No colour ${name}`);
      return found.replace(/var\(--([\w-]+)\)/g, (_, other: string) => colourOf(other));
    };
    let svg = renderToStaticMarkup(React.createElement(HudPreview, { preset: preset as HudPreset }))
      .replace("<svg ", '<svg xmlns="http://www.w3.org/2000/svg" width="480" height="270" ')
      .replace(/var\(--([\w-]+)\)/g, (_, name: string) => colourOf(name));
    if (preset === "grand-prix") {
      const road = 'stroke-width="0.8"></path>';
      svg = `${svg.slice(0, svg.indexOf(road) + road.length)}${GRAND_PRIX}</svg>`;
    }
    await sharp(Buffer.from(svg)).png({ palette: true }).toFile(path.join(out, `${preset}.png`));
  }
})();
