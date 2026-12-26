/**
 * What the web's plainer geometry for other cars keeps of a mesh (`car-lod-worker.ts` with the numbers of
 * `car-lod.ts`), for tests/car_levels_test.cpp. The meshes are made up by one rule here and there: sheets of small
 * squares, some bent into a tube whose sides meet in a seam.
 *
 * In a checkout of upstream's main with this folder and `native/tests` copied into it, from the repository's root:
 *   npx tsx native/tools/car-levels-reference.ts > native/tests/car_levels_reference.json
 */
import { MeshoptSimplifier } from "meshoptimizer/simplifier";

let seed = 0;
const random = () => {
  // mulberry32
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};

/** As `madeSheet` of the test */
function madeSheet(across: number, along: number, rough: number, of: number) {
  seed = of;
  const positions = new Float32Array((across + 1) * (along + 1) * 3);
  for (let j = 0, at = 0; j <= along; j++)
    for (let i = 0; i <= across; i++) {
      const u = i / across;
      positions[at++] = 4 * u * (1 - u);
      positions[at++] = (u < 0.5 ? 1 : -1) * u * (1 - u) * (1 - 2 * u) * 8 + rough * random();
      positions[at++] = (4 * j) / along;
    }
  const indices = new Uint32Array(across * along * 6);
  for (let j = 0, at = 0; j < along; j++)
    for (let i = 0; i < across; i++) {
      const a = j * (across + 1) + i;
      for (const v of [a, a + 1, a + across + 1, a + 1, a + across + 2, a + across + 1]) indices[at++] = v;
    }
  return { positions, indices };
}

/** FNV-1a, of whole numbers */
const hashOf = (values: Uint32Array) => {
  let hash = 2166136261;
  for (const v of values) hash = Math.imul(hash ^ v, 16777619) >>> 0;
  return hash;
};

async function main() {
  await MeshoptSimplifier.ready;
  const sheets = [];
  for (const [across, along, rough, of] of [[40, 40, 0, 1], [40, 40, 0.004, 2], [80, 30, 0.05, 3], [20, 20, 0.3, 4], [19, 21, 0.01, 5], [120, 100, 0.001, 6], [25, 16, 2, 7]])
    for (const ratio of [0.22, 0.3, 0.8, 0.9]) {
      const { positions, indices } = madeSheet(across, along, rough, of);
      const triangles = indices.length / 3;
      let kept: Uint32Array | null = null;
      if (triangles >= 800) {
        const target = Math.min(Math.max(90, Math.floor(triangles * ratio)) * 3, indices.length);
        const [left] = MeshoptSimplifier.simplify(indices, positions, 3, target, 0.035, []);
        if (left.length > 0 && left.length < indices.length * (1 - 0.15)) kept = left;
      }
      sheets.push({ across, along, rough, of, ratio, triangles: kept ? kept.length / 3 : 0, kept: kept ? hashOf(kept) : 0 });
    }
  console.log(JSON.stringify({ sheets }));
}
void main();
