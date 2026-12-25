/**
 * Where the web version stands puddles on made-up roads, for `tests/puddles_test.cpp`: `puddleReliefGrid` and
 * `standingWaterLevel` of `render/asphalt-sheen.ts`. From the repository's root:
 *
 *   npx tsx native/tools/puddles-reference.ts > native/tests/puddles_reference.json
 */
import { puddleReliefGrid, standingWaterLevel } from "../../src/lib/render/asphalt-sheen";
import type { TrackSamplePoint } from "../../src/lib/track-data";

/** mulberry32 from a fixed seed */
let seed = 0x51f15ead;
function between(lo: number, hi: number): number {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = seed;
  t = Math.imul(t ^ (t >>> 15), t | 1);
  t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
  return lo + (((t ^ (t >>> 14)) >>> 0) / 4294967296) * (hi - lo);
}
const round = (x: number, digits: number) => Number(x.toFixed(digits));

/** Samples round a ring, or along a straight with two ends */
function makeRoad(count: number, spacing: number, open: boolean, rough: number) {
  const width = between(5, 22);
  const waves = Array.from({ length: 4 }, () => [between(0.03, 0.6), between(0, 6), between(0, 0.06) * rough]);
  const radius = (count * spacing) / (2 * Math.PI);
  let s = between(0, 3000);
  return Array.from({ length: count }, (_, i) => {
    s += between(0.6, 1.4) * spacing;
    const angle = (i / count) * 2 * Math.PI;
    const y = waves.reduce((sum, [per, from, high]) => sum + high * Math.sin(i * spacing * per + from), 0);
    const camber = between(-0.08, 0.08) * (i % 3);
    const heights = Array.from({ length: 9 }, (_, k) => round(y + camber * (k - 4) + between(-0.03, 0.03) * rough, 4));
    return {
      s: round(s, 3),
      x: round(open ? i * spacing : radius * Math.cos(angle), 3),
      z: round(open ? 0 : radius * Math.sin(angle), 3),
      width: round(width + between(-0.5, 0.5), 2),
      banking: round(between(-0.12, 0.12), 4),
      slope: round(i % 2 ? between(-0.03, 0.03) : between(-0.14, 0.14), 4),
      heights,
    };
  });
}

const roads = ([
  [60, 4.4, false, 1], [70, 4.4, true, 1], [90, 1.1, false, 0.4], [80, 2.1, true, 0.4], [40, 9, false, 2], [30, 4, false, 0], [5, 5, false, 1], [3, 4, false, 1], [2, 4, false, 1], [1, 4, false, 1],
] as const).map(([count, spacing, open, rough]) => {
  const samples = makeRoad(count, spacing, open, rough);
  const grid = puddleReliefGrid(samples.map((p) => ({ s: p.s, position: { x: p.x, y: p.heights[4], z: p.z }, width: p.width, bankingRad: p.banking, slopeSin: p.slope, yProf: p.heights })) as unknown as TrackSamplePoint[]);
  return {
    samples: samples.map((p) => [p.s, p.x, p.z, p.width, p.banking, p.slope, ...p.heights]),
    picked: grid.samples.map((p) => samples.findIndex((q) => q.s === p.s)),
    halfWidths: [...grid.halfWidthM],
    strips: [...grid.values],
    closed: grid.closed,
  };
});
const levels = [-1, 0, 0.35, 0.3500001, 0.7, 0.9, 2.39, 2.4, 2.5, 9, ...Array.from({ length: 30 }, () => between(0, 3))].map((mm) => [mm, standingWaterLevel(mm)]);
process.stdout.write(JSON.stringify({ roads, levels }));
