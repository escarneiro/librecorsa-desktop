/**
 * What the web makes of a circuit's see-through pictures (`alphaKind` in scan-materials.ts: drawn on a 128 × 128 canvas
 * and its alpha counted), run in Chromium as the game runs it, the pictures decoded as Three.js's GLTFLoader decodes them
 * (createImageBitmap, alpha not premultiplied, no colour conversion), for tests/circuit_model_test.cpp. The pictures are
 * made here: leaves, fences, cut-outs, gradients, noise, fine checks, values at the rule's limits, in sizes from 1 × 1 to
 * 1024 × 1024, as PNG and lossless WebP.
 *
 * Needs /usr/bin/chromium (or CHROMIUM). From the repository's root:
 *   npx tsx native/tools/alpha-kind-reference.ts > native/tests/alpha_kind_reference.json
 */
import { readFileSync } from "node:fs";
import { transformSync } from "esbuild";
import { chromium } from "playwright-core";
import sharp from "sharp";

const source = readFileSync("src/lib/render/scan-materials.ts", "utf8");

function cutDeclaration(text: string, head: string): string {
  const start = text.indexOf(head);
  if (start < 0 || text.indexOf(head, start + 1) >= 0) throw new Error(`"${head}" isn't in scan-materials.ts once`);
  let depth = 0;
  for (let i = start; i < text.length; i++) {
    const c = text[i];
    if ("([{".includes(c)) depth++;
    else if (")]}".includes(c)) {
      depth--;
      if (depth === 0 && c === "}" && head.startsWith("function")) return text.slice(start, i + 1);
    } else if (c === ";" && depth === 0) return text.slice(start, i + 1);
  }
  throw new Error(`"${head}" has no end`);
}

const webCode = transformSync(
  [
    "type AlphaKind = string;",
    ...["const SOFT_LO", "const SOFT_HI", "const MAX_SOFT_SHARE", "const MIN_KEPT_SHARE", "const SAMPLE_PX", "const alphaKinds", "function alphaKind"].map((h) =>
      cutDeclaration(source, h)
    ),
    "window.alphaKind = alphaKind;",
  ].join("\n"),
  { loader: "ts" }
).code;

function mulberry32(seed: number): () => number {
  let a = seed >>> 0;
  return () => {
    a = (a + 0x6d2b79f5) >>> 0;
    let t = a;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}
const random = mulberry32(42);

type Pattern = (x: number, y: number, w: number, h: number) => number;
const clamp255 = (v: number) => Math.max(0, Math.min(255, Math.round(v)));
const blob = (cx: number, cy: number, r: number, soft: number): Pattern => (x, y, w, h) => {
  const d = Math.hypot(x / w - cx, y / h - cy);
  return clamp255(((r - d) / soft) * 255);
};
const PATTERNS: Record<string, Pattern> = {
  opaque: () => 255,
  nearlyOpaque: () => 243,
  justTransparent: () => 242,
  halves: (x, _y, w) => (x < w / 2 ? 255 : 0),
  thirds: (x, _y, w) => (x < w / 3 ? 255 : 0),
  stripes4: (x) => (Math.floor(x / 4) % 2 ? 255 : 0),
  stripes1: (x) => (x % 2 ? 255 : 0),
  checker1: (x, y) => ((x + y) % 2 ? 255 : 0),
  checker3: (x, y) => ((Math.floor(x / 3) + Math.floor(y / 3)) % 2 ? 255 : 0),
  checker16: (x, y) => ((Math.floor(x / 16) + Math.floor(y / 16)) % 2 ? 255 : 0),
  gradient: (x, _y, w) => clamp255((x / Math.max(w - 1, 1)) * 255),
  steepGradient: (x, _y, w) => clamp255(((x / w - 0.45) / 0.1) * 255),
  leaf: blob(0.5, 0.5, 0.4, 0.05),
  softLeaf: blob(0.5, 0.5, 0.4, 0.3),
  smallLeaf: blob(0.3, 0.6, 0.12, 0.02),
  dots: (x, y) => (x % 9 === 0 && y % 7 === 0 ? 255 : 0),
  sparseDots: (x, y) => (x % 31 === 0 && y % 29 === 0 ? 255 : 0),
  fence: (x, y) => (x % 8 < 2 || y % 8 < 2 ? 255 : 0),
  fineFence: (x, y) => (x % 4 === 0 || y % 4 === 0 ? 255 : 0),
  noise: () => Math.floor(random() * 256),
  binaryNoise: () => (random() < 0.5 ? 255 : 0),
  sparseNoise: () => (random() < 0.1 ? 255 : 0),
  halfAlpha: () => 128,
  justBelowHalf: () => 127,
  lowSoft: () => 38,
  lowHard: () => 39,
  highSoft: () => 216,
  highHard: () => 217,
  faint: () => 5,
  ghost: () => 6,
  // Faint fringes at the limit of what counts as seen (0.02): 40 % kept, the rest 0.039 or 0.016
  fringe: (x, y) => ((x * 5 + y) % 10 < 4 ? 255 : 10),
  fainterFringe: (x, y) => ((x * 5 + y) % 10 < 4 ? 255 : 4),
  mixedSoftShare: (x, y) => ((x * 7 + y * 13) % 20 < 9 ? 128 : (x + y) % 2 ? 255 : 0),
};
const SIZES: [number, number][] = [
  [1, 1], [2, 3], [7, 5], [64, 64], [100, 37], [127, 129], [128, 128], [130, 127], [255, 256], [256, 256], [300, 200],
  [512, 1024], [1024, 32], [32, 1024], [1000, 1000], [1024, 1024],
];

async function main(): Promise<void> {
  const pictures: { name: string; file: Buffer; format: string }[] = [];
  for (const [patternName, pattern] of Object.entries(PATTERNS))
    for (const [w, h] of SIZES) {
      // Large pictures of the kinds that pack small; noise only up to 256 × 256, so the file stays small
      if (w * h > 300_000 && !["leaf", "fence", "checker1", "gradient", "halves"].includes(patternName)) continue;
      if (w * h > 70_000 && patternName.toLowerCase().includes("noise")) continue;
      const raw = Buffer.alloc(w * h * 4);
      for (let y = 0; y < h; y++)
        for (let x = 0; x < w; x++) raw.set([90, 140, 60, pattern(x, y, w, h)], (y * w + x) * 4);
      const image = sharp(raw, { raw: { width: w, height: h, channels: 4 } });
      const webp = (w * 7 + h) % 3 === 0;
      const file = webp ? await image.webp({ lossless: true }).toBuffer() : await image.png().toBuffer();
      pictures.push({ name: `${patternName} ${w}x${h}`, file, format: webp ? "webp" : "png" });
    }

  const browser = await chromium.launch({ executablePath: process.env.CHROMIUM ?? "/usr/bin/chromium" });
  const page = await browser.newPage();
  await page.setContent("<!doctype html><title>alpha kinds</title>");
  await page.addScriptTag({ content: webCode });
  const kinds: string[] = [];
  for (const p of pictures) {
    kinds.push(
      await page.evaluate(
        async ({ data, type }) => {
          const bytes = Uint8Array.from(atob(data), (c) => c.charCodeAt(0));
          const bitmap = await createImageBitmap(new Blob([bytes], { type }), { premultiplyAlpha: "none", colorSpaceConversion: "none" });
          return (window as unknown as { alphaKind: (t: object) => string }).alphaKind({ image: bitmap });
        },
        { data: p.file.toString("base64"), type: `image/${p.format}` }
      )
    );
  }
  const version = browser.version();
  await browser.close();
  const cases = pictures.map((p, i) => ({ name: p.name, file: p.file.toString("base64"), kind: kinds[i] }));
  process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/alpha-kind-reference.ts", chromium: version, cases })}\n`);
}

void main();
