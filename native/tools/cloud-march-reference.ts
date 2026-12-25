/**
 * The clouds' noise, and what the web version's volumetric clouds (@takram/three-clouds, with the looks of
 * src/lib/render/cloud-recipes.ts) show of a few skies, for render/clouds.bin and tests/cloud_march_test.cpp.
 *
 * The library is run as it is in Chromium. It makes its noise on the graphics card at every start; here that is done
 * once. Its two shaders, which look through the clouds from the eye and from the sun, then draw small pictures in full
 * precision, with one jitter for all pixels, and without what earlier frames would add.
 *
 * Its camera has depth run from near to far, which the web version's WebGL renderer doesn't: the maps from the sun only
 * lie right with that (see clouds-reference.ts). The picture from the eye is drawn without them, as that renderer
 * shows it.
 *
 * Needs /usr/bin/chromium (or CHROMIUM) and a graphics card. From the repository's root:
 *   npx tsx native/tools/cloud-march-reference.ts > native/tests/cloud_march_reference.json
 * Writes render/clouds.bin beside it, a byte for each number: the shapes (128 x 128 x 128), their detail
 * (32 x 32 x 32), then the pattern of cells (512 x 512, four numbers to a texel).
 */

import { writeFileSync } from "node:fs";
import path from "node:path";
import { build } from "esbuild";
import { chromium } from "playwright-core";

const root = process.cwd();

/** In the page */
const page = `
import * as THREE from "three";
import { CloudsEffect, CloudShape, CloudShapeDetail, LocalWeather } from "@takram/three-clouds";
import { PrecomputedTexturesGenerator } from "@takram/three-atmosphere";
import { cloudSkyFor, pickCloudRecipe } from "@/lib/render/cloud-recipes";
import { sceneToECEFMatrix } from "@/lib/render/physical-sky-look";

const renderer = new THREE.WebGLRenderer();
const gl = renderer.getContext() as WebGL2RenderingContext;
const worldToECEF = sceneToECEFMatrix();
const shape = new CloudShape(), detail = new CloudShapeDetail(), pattern = new LocalWeather();
const generator = new PrecomputedTexturesGenerator(renderer);

/** Some of a texture's channels as they are on the card */
function bytes(texture: THREE.Texture, size: number, depth: number, channels: number): number[] {
  const handle = (renderer.properties.get(texture) as { __webglTexture: WebGLTexture }).__webglTexture;
  const frame = gl.createFramebuffer();
  const out: number[] = [];
  const layer = new Uint8Array(size * size * 4);
  gl.bindFramebuffer(gl.FRAMEBUFFER, frame);
  for (let z = 0; z < depth; z++) {
    if (depth === 1) gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, handle, 0);
    else gl.framebufferTextureLayer(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, handle, 0, z);
    gl.readPixels(0, 0, size, size, gl.RGBA, gl.UNSIGNED_BYTE, layer);
    for (let i = 0; i < size * size; i++) for (let c = 0; c < channels; c++) out.push(layer[i * 4 + c]);
  }
  gl.bindFramebuffer(gl.FRAMEBUFFER, null);
  gl.deleteFramebuffer(frame);
  renderer.resetState();
  return out;
}

export async function noise() {
  await generator.update();
  for (const n of [shape, detail, pattern]) n.render(renderer);
  return { shape: bytes(shape.texture, 128, 128, 1), detail: bytes(detail.texture, 32, 32, 1), pattern: bytes(pattern.texture, 512, 1, 4) };
}

const single = (value: number) => {
  const t = new THREE.DataTexture(new Float32Array([value]), 1, 1, THREE.RedFormat, THREE.FloatType);
  t.needsUpdate = true;
  return t;
};
function drawn(material: THREE.ShaderMaterial, width: number, height: number, count: number): number[][] {
  const to = new THREE.WebGLRenderTarget(width, height, { type: THREE.FloatType, depthBuffer: false, count });
  const mesh = new THREE.Mesh(new THREE.PlaneGeometry(2, 2), material);
  mesh.frustumCulled = false;
  renderer.setRenderTarget(to);
  renderer.render(new THREE.Scene().add(mesh), new THREE.Camera());
  const all = Array.from({ length: count }, (_, i) => {
    const out = new Float32Array(width * height * 4);
    renderer.readRenderTargetPixels(to, 0, 0, width, height, out, undefined, i);
    return Array.from(out);
  });
  renderer.setRenderTarget(null);
  to.dispose();
  return all;
}

export interface Case {
  seed: number; cloud: number; rain: number; elevation: number; azimuth: number;
  /** How far the pattern has drifted */
  drift: [number, number];
  place: [number, number, number]; yaw: number; pitch: number; fov: number;
  quality: "low" | "medium"; jitter: number;
  /** How deep a wall stands before the camera (m); 0 for none */
  wall: number;
}

export function clouds(c: Case, width: number, height: number, pixels: [number, number][]) {
  const camera = new THREE.PerspectiveCamera(c.fov, width / height, 0.12, 5500);
  camera.position.set(...c.place);
  camera.rotation.set(THREE.MathUtils.degToRad(c.pitch), THREE.MathUtils.degToRad(c.yaw), 0, "YXZ");
  camera.updateMatrixWorld();
  const effect = new CloudsEffect(camera) as any;
  effect.worldToECEFMatrix.copy(worldToECEF);
  effect.localWeatherTexture = pattern; effect.shapeTexture = shape; effect.shapeDetailTexture = detail;
  effect.turbulenceTexture = single(0);
  effect.qualityPreset = c.quality;
  effect.lightShafts = false; effect.turbulence = false;
  effect.resolutionScale = 1;
  Object.assign(effect, generator.textures);
  const jitter = new THREE.Data3DTexture(new Float32Array([c.jitter]), 1, 1, 1);
  jitter.format = THREE.RedFormat; jitter.type = THREE.FloatType; jitter.needsUpdate = true;
  effect.stbnTexture = jitter;
  const e = THREE.MathUtils.degToRad(c.elevation), a = THREE.MathUtils.degToRad(c.azimuth);
  const toSun = new THREE.Vector3(Math.cos(e) * Math.sin(a), Math.sin(e), Math.cos(e) * Math.cos(a));
  effect.sunDirection.copy(toSun).transformDirection(worldToECEF);
  const recipe = pickCloudRecipe(c.seed, c.cloud, c.rain);
  const sky = cloudSkyFor(recipe, c.cloud, c.rain);
  effect.coverage = sky.coverage;
  for (let i = 0; i < 4; i++) effect.cloudLayers[i].set(sky.layers[i]);
  effect.localWeatherRepeat.setScalar(recipe.repeat);
  effect.localWeatherOffset.set(recipe.offset[0] + c.drift[0], recipe.offset[1] + c.drift[1]);
  effect.shapeOffset.set(...recipe.shapeOffset);
  effect.shapeDetailOffset.set(recipe.shapeOffset[1], recipe.shapeOffset[2], recipe.shapeOffset[0]);
  const near = 0.12, far = 5500;
  effect.initialize(renderer, false, THREE.HalfFloatType);
  effect.setDepthTexture(single(c.wall > 0 ? (far - (near * far) / c.wall) / (far - near) : 1), THREE.BasicDepthPacking);
  effect.setSize(width, height);
  effect.update(renderer, null, 0);

  // From the sun
  const shadow = effect.shadowPass.currentMaterial;
  const count = effect.shadowMaps.cascadeCount;
  const maps = drawn(shadow, 256, 256, count * 2).slice(0, count);
  const inverse = new THREE.Matrix4();
  const fromSun = maps.flatMap((map, cascade) => pixels.map(([x, y]) => {
    const at = (y * 256 + x) * 4;
    inverse.copy(effect.shadowMaps.cascades[cascade].inverseMatrix);
    const on = new THREE.Vector3(((x + 0.5) / 256) * 2 - 1, ((y + 0.5) / 256) * 2 - 1, -1).applyMatrix4(inverse);
    return { cascade, through: on.toArray(), front: map[at], thick: map[at + 1], most: map[at + 2], tail: map[at + 3] };
  }));

  // From the eye
  const material = effect.cloudsPass.currentMaterial;
  const nothing = new THREE.DataArrayTexture(new Float32Array(4 * count), 1, 1, count);
  nothing.format = THREE.RGBAFormat; nothing.type = THREE.FloatType; nothing.needsUpdate = true;
  material.uniforms.shadowBuffer.value = nothing;
  // Its blur for a coarse picture seen from high up: hardly any at a screen's size, but a lot at this one's
  material.uniforms.mipLevelScale.value = 0;
  const w = Math.ceil(width / 4), h = Math.ceil(height / 4);
  const [colours, depths] = drawn(material, w, h, 2);
  const seen = [];
  for (let y = 0; y < h; y++)
    for (let x = 0; x < w; x++) {
      const way = new THREE.Vector3(((x + 0.5) / w) * 2 - 1, ((y + 0.5) / h) * 2 - 1, 0)
        .applyMatrix4(material.uniforms.inverseProjectionMatrix.value).transformDirection(camera.matrixWorld);
      const i = (y * w + x) * 4;
      seen.push({ way: way.toArray(), light: colours.slice(i, i + 4), front: depths[i] });
    }
  const ahead = camera.getWorldDirection(new THREE.Vector3()).toArray();
  // It reads the wall's depth in half floats
  return { ...c, wall: c.wall > 0 ? seen[0].front : 0, toSun: toSun.toArray(), ahead, offset: effect.localWeatherOffset.toArray(), fromSun, seen };
}
(window as any).clouds = { noise, clouds };
`;

async function bundled(): Promise<string> {
  const result = await build({
    stdin: { contents: page, resolveDir: root, loader: "ts" },
    bundle: true,
    write: false,
    format: "iife",
    platform: "browser",
    tsconfig: path.join(root, "tsconfig.json"),
    banner: { js: "var process = { env: {} };" },
    logLevel: "error",
  });
  return result.outputFiles[0].text;
}

const shorter = (_: string, v: unknown) => (typeof v === "number" ? Number(v.toPrecision(7)) : v);

async function main() {
  const code = await bundled();
  const browser = await chromium.launch({
    executablePath: process.env.CHROMIUM ?? "/usr/bin/chromium",
    args: (process.env.GPU ?? "--use-gl=angle --use-angle=gl-egl --ignore-gpu-blocklist --disable-gpu-watchdog").split(" "),
  });
  try {
    const tab = await browser.newPage();
    tab.on("console", (m) => process.stderr.write(`${m.text()}\n`));
    tab.on("pageerror", (e) => process.stderr.write(`${e.stack}\n`));
    await tab.setContent("<!doctype html><title>clouds</title>");
    await tab.addScriptTag({ content: code });
    const n = (await tab.evaluate(() => (window as any).clouds.noise())) as Record<"shape" | "detail" | "pattern", number[]>;
    writeFileSync(path.join(root, "native/render/clouds.bin"), Buffer.from([...n.shape, ...n.detail, ...n.pattern]));

    const cases = [
      // Small cumulus; broken clouds; a closed deck; rain. By day, low sun, dusk
      { seed: 7, cloud: 0.1, rain: 0, elevation: 50, azimuth: 127 },
      { seed: 5, cloud: 0.45, rain: 0, elevation: 14, azimuth: 127 },
      { seed: 11, cloud: 0.55, rain: 0, elevation: 35, azimuth: -60 },
      { seed: 23, cloud: 0.7, rain: 0, elevation: 62, azimuth: 10 },
      { seed: 42, cloud: 0.95, rain: 0, elevation: 25, azimuth: 200 },
      { seed: 3, cloud: 1, rain: 0.8, elevation: 40, azimuth: 80 },
      { seed: 19, cloud: 0.3, rain: 0, elevation: 3, azimuth: 150 },
      { seed: 31, cloud: 0.5, rain: 0, elevation: -2, azimuth: 45 },
      { seed: 8, cloud: 0.6, rain: 0.15, elevation: 20, azimuth: 127 },
      { seed: 57, cloud: 0.4, rain: 0, elevation: 45, azimuth: 300 },
    ];
    const out = [];
    for (const [i, c] of cases.entries())
      out.push(await tab.evaluate(([a, pixels]) => (window as any).clouds.clouds(a, 64, 36, pixels), [
        {
          ...c,
          drift: i % 2 === 0 ? [0, 0] : [0.05 * i, -0.02 * i],
          // Near the world's origin: elsewhere the web's globe isn't quite round, and its clouds lie some metres off
          place: [[0, 1.2, 0], [12, 34, -9], [-20, 160, 5], [4, 2, 50]][i % 4],
          yaw: c.azimuth + 180 + 40 * (i % 3), pitch: [12, 30, 5, 50][(i >> 1) % 4], fov: [50, 35, 70][i % 3],
          quality: i % 3 === 2 ? "low" : "medium", jitter: [0.3, 0.7, 0.05, 0.95][i % 4],
          wall: i === 8 ? 2500 : 0,
        },
        [0, 1, 2, 3, 4, 5, 6, 7, 8, 9].map((k) => [(k * 97 + i * 31) % 256, (k * 61 + i * 53) % 256]),
      ] as const));
    process.stdout.write(`${JSON.stringify({ cases: out }, shorter)}\n`);
  } finally {
    await browser.close();
  }
}
void main().catch((e) => {
  process.stderr.write(`${e.stack}\n`);
  process.exitCode = 1;
});
