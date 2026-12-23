/**
 * What the web version makes of KTX2 pictures on a desktop: its own loader (src/lib/render/ktx2.ts, with Three.js's
 * KTX2Loader and the transcoder in public/basis) run in Node, for `tests/ktx2_test.cpp`.
 *
 *   npx tsx native/tools/ktx2-reference.ts > native/tests/ktx2_reference.json
 *
 * The pictures are `tests/ktx2/*.ktx2`, or those of the folder FOLDER= names. With BASISU= (Basis Universal's `basisu`,
 * 1.50 made ours) they are made first, from made-up pictures; MANY=200 makes that many by chance, into FOLDER only.
 */
import { execFileSync } from "node:child_process";
import { copyFileSync, mkdirSync, mkdtempSync, readdirSync, readFileSync, rmSync } from "node:fs";
import { tmpdir } from "node:os";
import path from "node:path";
import sharp from "sharp";
import type * as THREE from "three";

const root = path.resolve(__dirname, "../..");
const folder = process.env.FOLDER ?? path.join(root, "native/tests/ktx2");

// ---------- the pictures

let state = 0x9e3779b9;
const chance = (): number => {
  state ^= state << 13;
  state ^= state >>> 17;
  state ^= state << 5;
  return (state >>> 0) / 4294967296;
};

interface Picture {
  name: string;
  size: [number, number];
  alpha?: boolean;
  args: string[];
}

const ETC1S = ["-q", "200"];
const UASTC = ["-uastc", "-uastc_level", "1"];
const PLAIN = ["-ktx2_no_zstandard"];
const MIPS = ["-mipmap"];
const LINEAR = ["-linear"];

const PICTURES: Picture[] = [
  { name: "etc1s", size: [64, 32], args: [...ETC1S, ...MIPS] },
  { name: "etc1s-alpha", size: [32, 64], alpha: true, args: [...ETC1S, ...MIPS] },
  { name: "etc1s-single", size: [36, 20], args: [...ETC1S, ...LINEAR] },
  { name: "etc1s-odd", size: [30, 22], alpha: true, args: [...ETC1S, ...MIPS] },
  // Whole blocks itself, but not the copy of 10 x 10
  { name: "etc1s-copies-odd", size: [20, 20], args: [...ETC1S, ...MIPS] },
  { name: "etc1s-wide-odd", size: [30, 32], args: [...ETC1S] },
  { name: "etc1s-high-odd", size: [32, 30], alpha: true, args: [...ETC1S] },
  { name: "uastc", size: [32, 32], args: [...UASTC, ...MIPS] },
  { name: "uastc-alpha", size: [64, 16], alpha: true, args: [...UASTC, ...MIPS] },
  { name: "uastc-unpacked", size: [16, 32], alpha: true, args: [...UASTC, ...PLAIN, ...MIPS, ...LINEAR] },
  { name: "uastc-odd", size: [13, 9], args: [...UASTC] },
  { name: "uastc-small", size: [2, 1], args: [...UASTC, ...MIPS] },
];

/** Not for the web's loader as one picture: a cube and a pile of pictures */
const REFUSED = [
  { name: "refused-cube", type: "cubemap", count: 6 },
  { name: "refused-pile", type: "2darray", count: 2 },
];

/** Slopes, edges and noise, so that blocks of every kind are in it */
async function draw(file: string, [width, height]: [number, number], alpha: boolean): Promise<void> {
  const pixels = Buffer.alloc(width * height * 4);
  const [a, b, c, noise] = [chance(), chance(), chance(), chance() * 60];
  for (let y = 0; y < height; y++)
    for (let x = 0; x < width; x++) {
      const stripe = Math.floor(x / 5 + y / 7) % 3 === 0;
      const to = (y * width + x) * 4;
      const near = (v: number) => Math.max(0, Math.min(255, Math.round(v + (chance() - 0.5) * noise)));
      pixels[to] = near(stripe ? 230 * a : (255 * x) / width);
      pixels[to + 1] = near(stripe ? 230 * b : (255 * y) / height);
      pixels[to + 2] = near(stripe ? 230 * c : 128);
      pixels[to + 3] = alpha ? (stripe ? 255 : near((255 * (x + y)) / (width + height))) : 255;
    }
  await sharp(pixels, { raw: { width, height, channels: 4 } }).png().toFile(file);
}

async function make(basisu: string): Promise<void> {
  const work = mkdtempSync(path.join(tmpdir(), "ktx2-"));
  mkdirSync(folder, { recursive: true });
  const run = (inputs: string[], name: string, args: string[]) => {
    execFileSync(basisu, ["-ktx2", ...args, ...inputs.flatMap((i) => ["-file", i]), "-output_file", path.join(work, "out.ktx2")], { stdio: "pipe" });
    copyFileSync(path.join(work, "out.ktx2"), path.join(folder, `${name}.ktx2`));
  };
  const many = Number(process.env.MANY ?? 0);
  const side = () => (chance() < 0.4 ? 4 * 2 ** Math.floor(chance() * 6) : 1 + Math.floor(chance() * 90));
  const pictures = many
    ? Array.from({ length: many }, (_, i): Picture => ({
        name: `made-${i}`,
        size: [side(), side()],
        alpha: chance() < 0.5,
        args: [
          ...(chance() < 0.5 ? ["-q", String(1 + Math.floor(chance() * 255))] : ["-uastc", "-uastc_level", String(Math.floor(chance() * 4)), ...(chance() < 0.4 ? ["-uastc_rdo_l", "2"] : []), ...(chance() < 0.4 ? PLAIN : [])]),
          ...(chance() < 0.6 ? MIPS : []),
          ...(chance() < 0.3 ? LINEAR : []),
        ],
      }))
    : PICTURES;
  for (const p of pictures) {
    const png = path.join(work, "in.png");
    await draw(png, p.size, p.alpha ?? false);
    run([png], p.name, p.args);
  }
  if (!many)
    for (const r of REFUSED) {
      const inputs = Array.from({ length: r.count }, (_, i) => path.join(work, `${i}.png`));
      for (const f of inputs) await draw(f, [8, 8], false);
      run(inputs, r.name, [...ETC1S, "-tex_type", r.type]);
    }
  rmSync(work, { recursive: true });
}

// ---------- the browser the loader expects: a page, files under /basis/, and workers

const G = globalThis as unknown as Record<string, unknown>;
G.window = { location: { search: "" }, matchMedia: () => ({ matches: false }) };
G.ProgressEvent ??= class {};
G.Request = class {
  constructor(readonly url: string) {}
};
G.fetch = async (request: { url: string } | string) => {
  const url = typeof request === "string" ? request : request.url;
  return new Response(readFileSync(path.join(root, "public", url.replace(/^.*\/basis\//, "basis/"))), { status: 200 });
};
const sources = new Map<string, Blob>();
URL.createObjectURL = (blob) => {
  const url = `made:${sources.size}`;
  sources.set(url, blob as Blob);
  return url;
};
URL.revokeObjectURL = () => {};
/** The worker's program run here, its messages handed over in turn */
G.Worker = class {
  private readonly listeners: ((e: { data: unknown }) => void)[] = [];
  private readonly started: Promise<((e: { data: unknown }) => void)[]>;
  constructor(url: string) {
    this.started = sources.get(url)!.text().then((text) => {
      const inside: ((e: { data: unknown }) => void)[] = [];
      const self = {
        addEventListener: (_: string, f: (e: { data: unknown }) => void) => inside.push(f),
        postMessage: (data: unknown) => this.listeners.forEach((f) => f({ data })),
        location: { href: "" },
      };
      // As in a worker of a browser: nothing of Node's for the transcoder to find. `__name` is tsx's.
      new Function("__name", "self", "process", "require", "module", "exports", "WorkerGlobalScope", "importScripts", text)((f: unknown) => f, self, undefined, undefined, undefined, undefined, class {}, () => {});
      return inside;
    });
  }
  addEventListener(_: string, f: (e: { data: unknown }) => void): void {
    this.listeners.push(f);
  }
  postMessage(data: unknown): void {
    void this.started.then((inside) => inside.forEach((f) => f({ data })));
  }
  terminate(): void {}
};

// ---------- the answers

/** FNV-1a over the bytes */
const hash = (bytes: Uint8Array): string => {
  let h = 0x811c9dc5;
  for (const b of bytes) h = Math.imul(h ^ b, 0x01000193);
  return (h >>> 0).toString(16).padStart(8, "0");
};

async function main(): Promise<void> {
  if (process.env.BASISU) await make(process.env.BASISU);
  console.warn = () => {};
  const three = await import("three");
  const { acquireKtx2Loader, setKtx2Renderer } = await import("../../src/lib/render/ktx2");
  const PACKING = new Map<number, string>([
    [three.RGBAFormat, "rgba"],
    [three.RGBA_S3TC_DXT1_Format, "bc1"],
    [three.RGBA_S3TC_DXT5_Format, "bc3"],
    [three.RGBA_BPTC_Format, "bc7"],
  ]);
  // A desktop's card on Linux or Windows: the BC formats, neither ETC2 nor ASTC
  const has = (name: string) => /s3tc|bptc/.test(name);
  setKtx2Renderer({ extensions: { has, get: () => null } } as unknown as THREE.WebGLRenderer);
  const loader = acquireKtx2Loader()!;

  const answers = [];
  for (const file of readdirSync(folder).filter((f) => f.endsWith(".ktx2") && !f.startsWith("refused-")).sort()) {
    const bytes = readFileSync(path.join(folder, file));
    const texture = await new Promise<THREE.CompressedTexture>((resolve, reject) =>
      loader.parse(new Uint8Array(bytes).buffer, resolve as never, reject)
    );
    const image = texture.image as { width: number; height: number };
    answers.push({
      file,
      width: image.width,
      height: image.height,
      packing: PACKING.get(texture.format) ?? `format ${texture.format}`,
      srgb: texture.colorSpace === three.SRGBColorSpace,
      levels: texture.mipmaps.map((m) => ({ bytes: m.data.length, hash: hash(m.data as Uint8Array) })),
    });
  }
  console.log(JSON.stringify(answers, null, 1).replace(/\n\s+("bytes"|"hash")/g, " $1").replace(/"\n\s+}/g, '" }'));
  process.exit(0);
}
void main();
