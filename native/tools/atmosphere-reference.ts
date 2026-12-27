/**
 * The atmosphere's tables and what the web version's physical sky (src/lib/render/physical-sky.ts, on
 * @takram/three-atmosphere, after Eric Bruneton's "Precomputed Atmospheric Scattering") shows with them, for
 * render/atmosphere.bin and tests/atmosphere_test.cpp.
 *
 * The web's own code is bundled as it is and run in Chromium: its generator makes the tables on the graphics card,
 * its sky material draws small pictures, and the haze is its patched `applyTransmittanceInscatter`, one point a pixel.
 *
 * The web makes the tables at every start. Here they are made once, and of the scattering only the lowest LAYERS of
 * its 32 heights are kept: they reach 9,020 m over the ground, and nothing seen from a circuit is higher than that over
 * its start, with the highest clouds at 8,600 m.
 *
 * Needs /usr/bin/chromium (or CHROMIUM) and a graphics card. From the repository's root:
 *   npx tsx native/tools/atmosphere-reference.ts > native/tests/atmosphere_reference.json
 * Writes render/atmosphere.bin beside it: little-endian half floats, four to a texel; the transmittance (256 x 64),
 * the irradiance (64 x 16), then the scattering (256 x 128 x LAYERS).
 */

import { readFileSync, writeFileSync } from "node:fs";
import path from "node:path";
import { build } from "esbuild";
import { chromium } from "playwright-core";

const LAYERS = 13;
const root = process.cwd();

/** In the page */
const page = `
import * as THREE from "three";
import { AerialPerspectiveEffect, PrecomputedTexturesGenerator, getAltitudeCorrectionOffset } from "@takram/three-atmosphere";
import { common, definitions, runtime } from "@takram/three-atmosphere/shaders/bruneton";
import { Ellipsoid } from "@takram/three-geospatial";
import { AERIAL_PERSPECTIVE_PATCHES, createSkyMaterial } from "@/lib/render/physical-sky";
import { SKY_RADIANCE_SCALE, sceneToECEFMatrix, skyLookFor } from "@/lib/render/physical-sky-look";
import { patchShader } from "@/lib/render/shader-patch";

const renderer = new THREE.WebGLRenderer();
const gl = renderer.getContext() as WebGL2RenderingContext;
const worldToECEF = sceneToECEFMatrix();
const generator = new PrecomputedTexturesGenerator(renderer);

/** One layer of a texture as it is on the card */
function pixels(texture: THREE.Texture, width: number, height: number, layer: number | null): number[] {
  const handle = (renderer.properties.get(texture) as { __webglTexture: WebGLTexture }).__webglTexture;
  const frame = gl.createFramebuffer();
  gl.bindFramebuffer(gl.FRAMEBUFFER, frame);
  if (layer === null) gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, handle, 0);
  else gl.framebufferTextureLayer(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, handle, 0, layer);
  const out = new Float32Array(width * height * 4);
  gl.readPixels(0, 0, width, height, gl.RGBA, gl.FLOAT, out);
  gl.bindFramebuffer(gl.FRAMEBUFFER, null);
  gl.deleteFramebuffer(frame);
  renderer.resetState();
  return Array.from(out);
}

export async function tables(layers: number) {
  await generator.update();
  const t = generator.textures;
  const type = t.scatteringTexture.type === THREE.FloatType ? "float" : "half";
  return {
    type,
    transmittance: pixels(t.transmittanceTexture, 256, 64, null),
    irradiance: pixels(t.irradianceTexture, 64, 16, null),
    scattering: Array.from({ length: layers }, (_, i) => pixels(t.scatteringTexture, 256, 128, i)),
  };
}

const sunAt = (elevation: number, azimuth: number) => {
  const e = THREE.MathUtils.degToRad(elevation);
  const a = THREE.MathUtils.degToRad(azimuth);
  return new THREE.Vector3(Math.cos(e) * Math.sin(a), Math.sin(e), Math.cos(e) * Math.cos(a));
};
const target = (width: number, height: number) =>
  new THREE.WebGLRenderTarget(width, height, { type: THREE.FloatType, depthBuffer: false });
function read(from: THREE.WebGLRenderTarget): number[] {
  const out = new Float32Array(from.width * from.height * 4);
  renderer.readRenderTargetPixels(from, 0, 0, from.width, from.height, out);
  return Array.from(out);
}

export interface SkyCase {
  elevation: number;
  azimuth: number;
  cloud: number;
  rain: number;
  place: [number, number, number];
  /** Where the camera looks (degrees) */
  yaw: number;
  pitch: number;
  /** The picture that surfaces reflect, not the one the eye sees */
  bake: boolean;
}

export function sky(c: SkyCase, width: number, height: number, fov: number) {
  const material = createSkyMaterial(!c.bake, false);
  Object.assign(material, generator.textures);
  material.worldToECEFMatrix.copy(worldToECEF);
  const toSun = sunAt(c.elevation, c.azimuth);
  material.sunDirection.copy(toSun).transformDirection(worldToECEF);
  const look = skyLookFor({ cloud: c.cloud, rain: c.rain, sunElevationSin: toSun.y, volumetric: false, aerialActive: true, jitterReady: false });
  const u = material.uniforms;
  // As applyLook; the bake keeps the scale that it was made with. Neither stars nor the sun itself: how large they
  // are depends on the pixels
  u.skyRadianceScale.value = c.bake ? SKY_RADIANCE_SCALE : look.skyRadianceScale;
  u.overcast.value = c.bake ? look.bakeOvercast : look.skyOvercast;
  u.rainDeck.value = look.rainDeck;
  u.rainDeckScale.value = look.rainDeckScale;
  u.nightSky.value = look.nightSky;
  u.nightStars.value = 0;
  u.showSunDisc.value = 0;
  const mesh = new THREE.Mesh(new THREE.PlaneGeometry(2, 2), material);
  mesh.frustumCulled = false;
  const camera = new THREE.PerspectiveCamera(fov, width / height, 0.1, 1000);
  camera.position.set(...c.place);
  camera.rotation.set(THREE.MathUtils.degToRad(c.pitch), THREE.MathUtils.degToRad(c.yaw), 0, "YXZ");
  const scene = new THREE.Scene().add(mesh);
  const to = target(width, height);
  renderer.setRenderTarget(to);
  renderer.render(scene, camera);
  const colours = read(to);
  camera.updateMatrixWorld();
  const seen = [];
  for (let y = 0; y < height; y++)
    for (let x = 0; x < width; x++) {
      const direction = new THREE.Vector3(((x + 0.5) / width) * 2 - 1, ((y + 0.5) / height) * 2 - 1, 0.5)
        .unproject(camera).sub(camera.position).normalize();
      const at = (y * width + x) * 4;
      seen.push({ direction: direction.toArray(), light: colours.slice(at, at + 3) });
    }
  renderer.setRenderTarget(null);
  return { ...c, toSun: toSun.toArray(), look, seen };
}

export interface HazeCase {
  elevation: number;
  azimuth: number;
  cloud: number;
  rain: number;
  place: [number, number, number];
}

export function haze(c: HazeCase, points: number[][], light: number[]) {
  const effect = patchShader(
    new AerialPerspectiveEffect(undefined, { transmittance: true, inscatter: true }).getFragmentShader(),
    AERIAL_PERSPECTIVE_PATCHES,
    "aerial perspective"
  );
  const from = effect.indexOf("void applyTransmittanceInscatter");
  const until = effect.indexOf("#endif // defined(TRANSMITTANCE) || defined(INSCATTER)", from);
  const guarded = runtime.replace("sqrt(discriminant);\\n  return vec2(-b - Q", "sqrt(max(discriminant, 0.0));\\n  return vec2(-b - Q");
  if (from < 0 || until < 0 || guarded === runtime) throw new Error("the web's shader has changed");
  const base = createSkyMaterial(false, false);
  const toSun = sunAt(c.elevation, c.azimuth);
  const look = skyLookFor({ cloud: c.cloud, rain: c.rain, sunElevationSin: toSun.y, volumetric: false, aerialActive: true, jitterReady: false });
  const place = new THREE.Vector3(...c.place).applyMatrix4(worldToECEF);
  const lift = getAltitudeCorrectionOffset(place, 6360000, Ellipsoid.WGS84, new THREE.Vector3());
  const onEarth = (v: THREE.Vector3) => v.clone().add(lift).multiplyScalar(0.001);
  const material = new THREE.RawShaderMaterial({
    glslVersion: THREE.GLSL3,
    defines: { ...base.defines, TRANSMITTANCE: "1", INSCATTER: "1" },
    uniforms: {
      ...base.uniforms,
      transmittance_texture: { value: generator.textures.transmittanceTexture },
      scattering_texture: { value: generator.textures.scatteringTexture },
      irradiance_texture: { value: generator.textures.irradianceTexture },
      sunDirection: { value: toSun.clone().transformDirection(worldToECEF) },
      vCameraPosition: { value: onEarth(place) },
      points: { value: points.map((p) => onEarth(new THREE.Vector3(...p).applyMatrix4(worldToECEF))) },
      light: { value: new THREE.Vector3(...light) },
      aerialRadianceScale: { value: look.aerialRadianceScale },
      aerialStrength: { value: look.aerialStrength },
      aerialGrey: { value: look.aerialGrey },
      aerialGreyTint: { value: base.uniforms.overcastTint.value },
    },
    vertexShader: "in vec3 position; void main() { gl_Position = vec4(position.xy, 0.0, 1.0); }",
    fragmentShader: [
      "precision highp float; precision highp sampler3D;",
      definitions,
      "uniform AtmosphereParameters ATMOSPHERE; uniform vec3 SUN_SPECTRAL_RADIANCE_TO_LUMINANCE; uniform vec3 SKY_SPECTRAL_RADIANCE_TO_LUMINANCE;",
      "uniform sampler2D transmittance_texture; uniform sampler3D scattering_texture; uniform sampler2D irradiance_texture; uniform sampler3D single_mie_scattering_texture;",
      common,
      guarded,
      "uniform vec3 sunDirection; uniform vec3 vCameraPosition; uniform float aerialRadianceScale; uniform float aerialStrength; uniform float aerialGrey; uniform vec3 aerialGreyTint;",
      "uniform vec3 points[" + points.length + "]; uniform vec3 light; out vec4 colour;",
      effect.slice(from, until),
      "void main() { vec3 radiance = light; applyTransmittanceInscatter(points[int(gl_FragCoord.x)], 0.0, radiance); colour = vec4(radiance, 1.0); }",
    ].join("\\n"),
  });
  // Without the table of the higher orders, which only matters in shadow
  delete material.defines.HAS_HIGHER_ORDER_SCATTERING_TEXTURE;
  material.defines.COMBINED_SCATTERING_TEXTURES = "1";
  const mesh = new THREE.Mesh(new THREE.PlaneGeometry(2, 2), material);
  mesh.frustumCulled = false;
  const to = target(points.length, 1);
  renderer.setRenderTarget(to);
  renderer.render(new THREE.Scene().add(mesh), new THREE.Camera());
  const colours = read(to);
  renderer.setRenderTarget(null);
  return { ...c, toSun: toSun.toArray(), look, seen: points.map((point, i) => ({ point, light: colours.slice(i * 4, i * 4 + 3) })) };
}
/** What every weather makes of it, for the program's own numbers */
export const looks = () =>
  [30, 5, -4, -8, -20].flatMap((elevation) =>
    [0, 0.3, 0.65, 0.85, 0.95, 1].flatMap((cloud) =>
      [0, 0.1, 0.25, 0.4, 1].map((rain) => ({
        elevation, cloud, rain,
        look: skyLookFor({ cloud, rain, sunElevationSin: sunAt(elevation, 0).y, volumetric: false, aerialActive: true, jitterReady: false }),
      }))));
(window as any).atmosphere = { tables, sky, haze, looks };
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

const toHalf = (v: number): number => {
  if (!(v >= 0)) throw new Error(`${v} in a table`);
  // As the nearest half float; 2^-24 is the smallest
  if (v < 2 ** -14) return Math.round(v * 2 ** 24);
  const e = Math.floor(Math.log2(v));
  const h = ((e + 15) << 10) + Math.round((v / 2 ** e - 1) * 1024);
  if (h >= 0x7c00) throw new Error(`${v} is too large for a half float`);
  return h;
};
const halves = (v: number[]) => Uint16Array.from(v, toHalf);
const short = (v: number) => Number(v.toPrecision(7));
const shorter = (_: string, v: unknown) => (typeof v === "number" ? short(v) : v);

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
    await tab.setContent("<!doctype html><title>atmosphere</title>");
    await tab.addScriptTag({ content: code });
    const t = (await tab.evaluate((layers) => (window as any).atmosphere.tables(layers), LAYERS)) as {
      type: string;
      transmittance: number[];
      irradiance: number[];
      scattering: number[][];
    };
    if (t.type !== "float") throw new Error("this card makes the tables of half floats: too coarse");
    // The library ships tables of its own making: a check on this card's
    const theirs = readFileSync(path.join(root, "node_modules/@takram/three-atmosphere/assets/scattering.bin"));
    const own = halves(t.scattering.flat());
    const shipped = new Uint16Array(theirs.buffer, theirs.byteOffset, own.length);
    let most = 0;
    own.forEach((h, i) => (most = Math.max(most, h > 0x1000 ? Math.abs(h - shipped[i]) : 0)));
    process.stderr.write(`at most ${most} steps of a half float from the library's own table\n`);
    writeFileSync(
      path.join(root, "native/render/atmosphere.bin"),
      Buffer.concat([halves(t.transmittance), halves(t.irradiance), own].map((a) => Buffer.from(a.buffer)))
    );

    const looks = await tab.evaluate(() => (window as any).atmosphere.looks());
    const skies = [];
    let i = 0;
    for (const elevation of [62, 35, 14, 6, 2, 0.3, -1.5, -5, -9, -16])
      for (const [cloud, rain] of [[0, 0], [0.6, 0], [1, 0.7]])
        for (const bake of [false, true]) {
          // Chosen so that every kind of view is met with every kind of sun
          const place = [[0, 1.2, 0], [820, 34, -1500], [-2400, 260, 900], [300, -14, 50]][i % 4];
          const c = { elevation, azimuth: 127 + 31 * i, cloud, rain, place, yaw: 47 * i, pitch: [4, 25, 70, -8][(i >> 1) % 4], bake };
          skies.push(await tab.evaluate((a) => (window as any).atmosphere.sky(a, 7, 5, 80), c));
          i++;
        }
    // From 5 m to 5 km away, up hills and down valleys
    const points = [5, 12, 25, 60, 200, 700, 1800, 5000].flatMap((d, n) =>
      [0, 1, 2, 3].map((k) => {
        const a = k * 1.7 + n;
        return [Math.sin(a) * d, [0, 0.03, 0.12, -0.02][k] * d, Math.cos(a) * d];
      })
    );
    const hazes = [];
    for (const elevation of [62, 35, 14, 6, 2, -1.5, -5])
      for (const [cloud, rain] of [[0, 0], [1, 0.7]])
        for (const place of [[0, 30, 0], [820, 160, -1500]]) {
          const c = { elevation, azimuth: 127 + elevation * 9, cloud, rain, place };
          const from = points.map((p) => p.map((v, k) => v + place[k]));
          hazes.push(await tab.evaluate(([a, b]) => (window as any).atmosphere.haze(a, b, [0.4, 0.35, 0.3]), [c, from] as const));
        }
    process.stdout.write(`${JSON.stringify({ layers: LAYERS, looks, skies, hazes }, shorter)}\n`);
  } finally {
    await browser.close();
  }
}
void main().catch((e) => {
  process.stderr.write(`${e.stack}\n`);
  process.exitCode = 1;
});
