/**
 * How the web version's own code (src/lib/render/lamp-island-mask.ts) joins a lamp's triangles into the pieces its
 * picture is unwrapped in, and which of those light up, for `tests/car_look_test.cpp` to compare the native one with.
 *
 * Run on upstream's code, from the root of a checkout of its main with this file in its `native/tools/`:
 *
 *   npx tsx native/tools/lamp-islands-reference.ts > native/tests/lamp_islands_reference.json
 */
import { islandGlowPerTriangle, type LampIsland } from "../../src/lib/render/lamp-island-mask";

let seed = 20261231;
const random = () => {
  // mulberry32
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};

const cases = [];
for (let n = 0; n < 60; n++) {
  // Strips of triangles here and there in the picture, some of them in another of its copies, some without an area
  const places: number[][] = [];
  const middles: number[][] = [];
  for (let strip = 0; strip < 1 + Math.floor(random() * 7); strip++) {
    const tile = [0, 0, 0, 1, -2][Math.floor(random() * 5)];
    let at = [random() * 0.9 + tile, random() * 0.9];
    let last = [at[0] + random() * 0.08, at[1]];
    for (let t = 0; t < 1 + Math.floor(random() * 6); t++) {
      const next = random() < 0.1 ? at.slice() : [at[0] + (random() - 0.3) * 0.1, at[1] + random() * 0.1];
      // A corner that two share may be a little off
      const near = (p: number[]) => p.map((x) => x + (random() < 0.3 ? (random() - 0.5) * 2e-4 : 0));
      const three = [near(at), near(last), next].map((p) => p.map(Math.fround));
      places.push(...three);
      middles.push([0, 1].map((k) => (three[0][k] + three[1][k] + three[2][k]) / 3));
      at = last;
      last = next;
    }
  }
  const islands: LampIsland[] = [];
  for (let i = 0; i < Math.floor(random() * 5); i++) {
    const [u, v] = random() < 0.8 ? middles[Math.floor(random() * middles.length)] : [random(), random()];
    const inside = [u - Math.floor(u), v - Math.floor(v)] as const;
    islands.push(random() < 0.5 ? inside : [...inside, Math.round(random() * 100) / 100]);
  }
  const glow = islandGlowPerTriangle(places.map((p) => p[0]), places.map((p) => p[1]), islands);
  cases.push({ places, islands, glow: [...glow] });
}
console.log(JSON.stringify({ cases }));
