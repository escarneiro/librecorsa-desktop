/**
 * The liveries that the web version paints while it runs, as pictures: each car's atlas, 2048 px square, which the game
 * lays on the body as the web does. Run by pack.py:
 *
 *   npx tsx native/packaging/content/bake-liveries.ts amg-gt3|bmw-m4-gt3|lc-lmdh FOLDER
 *
 * Writes FOLDER/ID.webp for each, and FOLDER/liveries.json with their finish and how much of their carbon shows. WEB is
 * the folder of the web version to take them from (this repository without it). Needs /usr/bin/chromium (or CHROMIUM).
 */
import { mkdirSync, writeFileSync } from "node:fs";
import path from "node:path";
import { build } from "esbuild";
import { chromium } from "playwright-core";
import sharp from "sharp";

const WEB = path.resolve(process.env.WEB ?? path.join(__dirname, "../../.."));
const PAINTERS: Record<string, string> = {
  "amg-gt3": `
    import { GT3_LIVERIES as all, renderGt3LiveryToContext as paint } from "@/lib/render/gt3-livery-painter";
    export { paint }; export const liveries = all.filter((l) => l.car === "amg-gt3");`,
  "bmw-m4-gt3": `
    import { GT3_LIVERIES as all, renderGt3LiveryToContext as paint } from "@/lib/render/gt3-livery-painter";
    export { paint }; export const liveries = all.filter((l) => l.car === "bmw-m4-gt3");`,
  "lc-lmdh": `
    import { LMDH_LIVERIES as all, renderLmdhLiveryToContext as paint } from "@/lib/render/lmdh-livery-painter";
    export { paint }; export const liveries = all;`,
};

(async () => {
  const [car, folder] = process.argv.slice(2);
  if (!PAINTERS[car] || !folder) throw new Error("Usage: bake-liveries.ts amg-gt3|bmw-m4-gt3|lc-lmdh FOLDER");
  mkdirSync(folder, { recursive: true });
  const bundle = await build({
    stdin: { contents: PAINTERS[car], resolveDir: WEB, loader: "ts" },
    alias: { "@": path.join(WEB, "src") },
    bundle: true, write: false, format: "iife", globalName: "painter", platform: "browser",
    define: { "process.env.NODE_ENV": '"production"', "process.env": "{}" },
  });
  const browser = await chromium.launch({ executablePath: process.env.CHROMIUM ?? "/usr/bin/chromium" });
  try {
    const page = await browser.newPage();
    await page.addScriptTag({ content: bundle.outputFiles[0].text });
    const liveries = await page.evaluate("painter.liveries.map((l) => ({ id: l.id, finish: l.finish, carbon: l.carbonExposure }))") as
      { id: string; finish: string; carbon: number }[];
    for (const { id } of liveries) {
      const url = await page.evaluate(`(() => {
        const canvas = document.createElement("canvas");
        canvas.width = canvas.height = 2048;
        painter.paint(canvas.getContext("2d"), painter.liveries.find((l) => l.id === ${JSON.stringify(id)}), 2048);
        return canvas.toDataURL("image/png");
      })()`) as string;
      await sharp(Buffer.from(url.slice(url.indexOf(",") + 1), "base64")).flatten().webp({ quality: 92 }).toFile(path.join(folder, `${id}.webp`));
    }
    writeFileSync(path.join(folder, "liveries.json"), JSON.stringify(liveries));
    console.log(`${liveries.length} liveries of the ${car}`);
  } finally {
    await browser.close();
  }
})();
