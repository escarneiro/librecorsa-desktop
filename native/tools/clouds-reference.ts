/**
 * Which clouds the web version's sessions have (`cloud-recipes.ts`), what the weather makes of them, how they drift and
 * are lit (`physical-sky-look.ts`), between which heights its clouds library looks for them, and where that library's
 * shadow maps lie, for `tests/clouds_test.cpp`.
 *
 * The library finds its maps' corners as if depth ran from near to far, which it doesn't in the web version's WebGL
 * renderer. Here its camera has it so, which gives the maps that it means.
 *
 * Run on upstream's code, from the root of a checkout of its main with this file in its `native/tools/`:
 *
 *   npx tsx native/tools/clouds-reference.ts > native/tests/clouds_reference.json
 */
import { buildSync } from "esbuild";
import { createRequire } from "node:module";
import { resolve } from "node:path";
import type * as Three from "three";
import { cloudSkyFor, describeClouds, pickCloudRecipe } from "../../src/lib/render/cloud-recipes";
import { cloudBaseAltitude, sceneToECEFMatrix, sessionCloudDrift, skyLookFor } from "../../src/lib/render/physical-sky-look";

const require = createRequire(import.meta.url);
const THREE = require("three") as typeof Three;

/** The library keeps these to itself */
const library = (() => {
  const from = resolve("node_modules/@takram/three-clouds/src");
  const built = buildSync({
    stdin: {
      contents: `export { CascadedShadowMaps } from "./CascadedShadowMaps"; export { CloudLayers } from "./CloudLayers";
        export { createCloudLayerUniforms, updateCloudLayerUniforms } from "./uniforms";`,
      resolveDir: from,
      loader: "ts",
    },
    bundle: true, write: false, format: "cjs", platform: "node", external: ["three", "three/*"], logLevel: "error",
  });
  const module = { exports: {} as Record<string, any> };
  new Function("require", "module", "exports", built.outputFiles[0].text)(require, module, module.exports);
  return module.exports;
})();

let a = 20261225;
function random(): number {
  a = (a + 0x6d2b79f5) >>> 0;
  let t = a;
  t = Math.imul(t ^ (t >>> 15), t | 1);
  t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
}
const between = (lo: number, hi: number) => lo + (hi - lo) * random();
/** Often the ends, and what the curves turn at */
const weather = (): [number, number] => {
  const at = Math.floor(random() * 6);
  return [at === 0 ? 0 : at === 1 ? 1 : random(), random() < 0.6 ? 0 : random() < 0.2 ? 1 : random()];
};

const worldToECEF = sceneToECEFMatrix();
const layers = new library.CloudLayers();
layers[0].channel = "r"; layers[1].channel = "g"; layers[2].channel = "b"; layers[3].channel = "a";

const sessions = Array.from({ length: 150 }, (_, i) => {
  const seed = i < 60 ? i : Math.floor(random() * 2 ** 31);
  const start = weather();
  const recipe = pickCloudRecipe(seed, ...start);
  const skies = Array.from({ length: 6 }, (__, k) => {
    const [cloud, rain] = k === 0 ? start : weather();
    const sky = cloudSkyFor(recipe, cloud, rain);
    for (let n = 0; n < 4; n++) layers[n].set(sky.layers[n]);
    const u = library.createCloudLayerUniforms();
    library.updateCloudLayerUniforms(u, layers);
    return {
      cloud, rain, names: describeClouds(recipe, cloud, rain), coverage: sky.coverage,
      layers: sky.layers.map((l) => [l.altitude, l.height, l.densityScale, l.shapeAmount, l.shapeDetailAmount, l.weatherExponent, l.shapeAlteringBias, l.coverageFilterWidth, l.shadow ? 1 : 0]),
      heights: [u.minHeight.value, u.maxHeight.value, u.shadowBottomHeight.value, u.shadowTopHeight.value],
      base: cloudBaseAltitude(sky),
    };
  });
  const drifts = Array.from({ length: 3 }, (__, k) => {
    // Next to none, just enough to blow somewhere, and more
    const wind = k === 0 ? [between(-0.06, 0.06), between(-0.06, 0.06)] : k === 1 ? [between(0.1, 0.2), between(-0.2, 0.2)] : [between(-9, 9), between(-9, 9)];
    return { wind, drift: sessionCloudDrift(wind[0], wind[1], recipe.calmDriftRad, worldToECEF, recipe.repeat, new THREE.Vector2()).toArray() };
  });
  const { seed: kept, ...rest } = recipe;
  return { seed: kept, start, recipe: rest, skies, drifts };
});

const looks = [60, 20, 9, 3, 1.5, 0.5, -4, -8, -20].flatMap((elevation) =>
  [0, 0.4, 0.7, 0.75, 0.82, 0.9, 1].flatMap((cloud) =>
    [0, 0.2, 0.6, 1].map((rain) => {
      const { cloudsScale, cloudsGrey, cloudsNightGlow, cloudShadowStrength, skyOvercast } =
        skyLookFor({ cloud, rain, sunElevationSin: Math.sin(THREE.MathUtils.degToRad(elevation)), volumetric: true, aerialActive: true, jitterReady: true });
      return { elevation, cloud, rain, cloudsScale, cloudsGrey, cloudsNightGlow, cloudShadowStrength, skyOvercast };
    })));

const cascades = Array.from({ length: 40 }, (_, i) => {
  const count = i % 3 === 0 ? 2 : 3;
  const maps = new library.CascadedShadowMaps({ cascadeCount: count, mapSize: new THREE.Vector2(256, 256), splitLambda: 0.6 });
  const fov = between(20, 75), aspect = between(1.2, 3.2);
  const camera = new THREE.PerspectiveCamera(fov, aspect, 0.12, 5500);
  camera.position.set(between(-3000, 3000), between(-20, 250), between(-3000, 3000));
  const yaw = between(-Math.PI, Math.PI), pitch = between(-0.6, 0.9);
  camera.rotation.set(pitch, yaw, 0, "YXZ");
  camera.updateMatrixWorld();
  const elevation = between(-0.1, 1.4), azimuth = between(-Math.PI, Math.PI);
  const sun = new THREE.Vector3(Math.cos(elevation) * Math.sin(azimuth), Math.sin(elevation), Math.cos(elevation) * Math.cos(azimuth));
  maps.update(camera, sun, 1000);
  // Places all over what it sees
  const points = Array.from({ length: 6 }, (__, k) => {
    const far = 5500 * random() ** 2;
    return new THREE.Vector3(between(-1, 1) * far, between(-0.5, 1) * far, -far).applyMatrix4(camera.matrixWorld).toArray();
  });
  return {
    count, fov, aspect, place: camera.position.toArray(), matrix: camera.matrixWorld.elements, toSun: sun.toArray(), points,
    maps: maps.cascades.map((c: any) => ({
      interval: c.interval.toArray(),
      radius: 1 / c.projectionMatrix.elements[0],
      seen: points.map((p) => new THREE.Vector3(...p).applyMatrix4(c.matrix).toArray().slice(0, 2)),
    })),
  };
});
const e = worldToECEF.elements;
process.stdout.write(`${JSON.stringify({ toGlobe: [0, 1, 2].map((r) => [e[r], e[4 + r], e[8 + r]]), sessions, looks, cascades })}\n`);
