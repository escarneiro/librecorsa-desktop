/**
 * What the web version makes of two circuits, for `tests/track_test.cpp` to compare the native port with: the Test
 * Pad, which is flat, and a made-up one with hills, banking and everything optional in the format, written here to
 * `tests/hilly_track.json`. From the repository's root:
 *
 *   npx tsx native/tools/track-reference.ts > native/tests/track_reference.inc
 *
 * Every number is hashed (FNV-1a over its 64 bits), field by field, so one wrong bit changes a fingerprint and the test
 * can say which field it is in.
 */
import { readFileSync, writeFileSync } from "node:fs";
import { evaluateSampleLateralHeightM, getActiveTrackData, RWANDA_DRS_ZONES, setActiveTrack, type RawTrackJson } from "../../src/lib/track-data";
import type { TrackSamplePoint } from "../../src/types/f1";

const HILLY = "native/tests/hilly_track.json";

class Fnv {
  private hash = 0xcbf29ce484222325n;
  private readonly view = new DataView(new ArrayBuffer(8));
  add(value: number): void {
    this.view.setFloat64(0, value, true);
    for (let i = 0; i < 8; i++) this.byte(this.view.getUint8(i));
  }
  text(value: string): void {
    for (const b of new TextEncoder().encode(value)) this.byte(b);
    this.byte(0);
  }
  private byte(b: number): void {
    this.hash = BigInt.asUintN(64, (this.hash ^ BigInt(b)) * 0x100000001b3n);
  }
  toString(): string {
    return `0x${this.hash.toString(16)}ULL`;
  }
}

/** Random numbers that `track_test.cpp` draws too (mulberry32) */
function randomFrom(seed: number): () => number {
  let state = seed;
  return () => {
    state = (state + 0x6d2b79f5) | 0;
    let t = Math.imul(state ^ (state >>> 15), 1 | state);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 2 ** 32;
  };
}

/** Over 6 km, so it gets more than the usual 1200 samples; its straight isn't straight, and DRS goes over the line */
function hillyTrack(): unknown {
  const count = 420;
  const round = (x: number, digits = 4) => Number(x.toFixed(digits));
  const points = Array.from({ length: count }, (_, i) => {
    const a = (2 * Math.PI * i) / count;
    const r = 900 + 170 * Math.sin(3 * a) + 60 * Math.cos(7 * a);
    return [round(r * Math.cos(a)), round(24 * Math.sin(2 * a) + 5 * Math.sin(11 * a)), round(r * Math.sin(a))];
  });
  const s: number[] = [0];
  for (let i = 1; i <= count; i++) {
    const [p, q] = [points[i - 1], points[i % count]];
    s.push(s[i - 1] + Math.hypot(q[0] - p[0], q[2] - p[2]));
  }
  const samples = points.map((p, i) => {
    const a = (2 * Math.PI * i) / count;
    const banking = round(0.16 * Math.sin(3 * a + 0.4));
    const offsets = [-12, -8, -5, -2.5, 0, 2.5, 5, 8, 12];
    return {
      s: round(s[i], 3),
      p,
      ...(i % 60 === 7 ? {} : { yProf: offsets.map((x, k) => round(p[1] - Math.sin(banking) * x + 0.3 * Math.sin(i * 0.7 + k) * (Math.abs(x) > 6 ? 1 : 0.05))) }),
      ro: round(4 * Math.sin(5 * a)),
      ...(i % 9 === 0 ? {} : { roGt3: round(3.5 * Math.sin(5 * a + 0.2)) }),
      ...(i % 4 === 0 ? { roRoad: round(3 * Math.sin(5 * a - 0.2)) } : {}),
      w: round(13 + 8 * Math.sin(4 * a), 2),
      b: banking,
      ...(i % 5 === 0 ? {} : { g: round(0.95 + 0.05 * Math.cos(6 * a)) }),
      sec: 1 + Math.floor((3 * i) / count),
      turn: i % 40 < 15 ? 1 + Math.floor(i / 40) : 0,
      zone: ["main_straight", "runoff", "hills_yellow_green"][Math.floor(i / 25) % 3],
      kL: i % 40 < 8 ? 1 : 0,
      kR: i % 40 > 12 && i % 40 < 20 ? 1 : 0,
      rL: round(2 + Math.sin(a)), rR: round(3 + Math.cos(a)),
      gL: round(5 + 5 * Math.sin(9 * a)), gR: round(5 + 5 * Math.cos(9 * a)),
      wL: round(20 + 4 * Math.sin(2 * a)), wR: round(22 + 4 * Math.cos(2 * a)),
    };
  });
  return {
    metadata: { name: "Hilly test track", lengthMeters: round(s[count], 3), baseAltitudeM: 312.5 },
    drsZones: [
      { id: "ZONE_0", detection: 0.9, start: 0.95, end: 0.04 },
      { id: "ZONE_1", detection: 0.3, start: 0.35, end: 0.42 },
    ],
    cameras: [],
    // Not all of its corners have a name
    turns: [1, 2, 3, 5, 6].map((n) => ({
      number: n, name: `Corner ${n}`, direction: n % 2 ? "left" : "right", sApprox: round(s[(n - 1) * 40 + 7], 0), apexSpeedKmh: 120 + n,
    })),
    spawnGrid: [],
    samples,
  };
}

/** One value or more for each field, under the names `track_test.cpp` uses */
const FIELDS: [string, (p: TrackSamplePoint) => (number | undefined)[]][] = [
  ["index", (p) => [p.index]],
  ["s", (p) => [p.s]],
  ["t", (p) => [p.t]],
  ["position", (p) => p.position.toArray()],
  ["racingLinePosition", (p) => p.racingLinePos!.toArray()],
  ["tangent", (p) => p.tangent.toArray()],
  ["normal", (p) => p.normal.toArray()],
  ["binormal", (p) => p.binormal.toArray()],
  ["heights", (p) => p.yProf!],
  ["banking", (p) => [p.bankingRad]],
  ["width", (p) => [p.width]],
  ["curvature", (p) => [p.curvature]],
  ["verticalCurvature", (p) => [p.verticalCurvature]],
  ["slopeSin", (p) => [p.slopeSin]],
  ["sector", (p) => [p.sector]],
  ["turn", (p) => [p.turnNumber]],
  ["kerb", (p) => [Number(p.kerbLeft), Number(p.kerbRight)]],
  ["runoff", (p) => [p.runoffLeftM, p.runoffRightM]],
  ["gravel", (p) => [p.gravelLeftM, p.gravelRightM]],
  ["wall", (p) => [p.wallLeftM, p.wallRightM]],
  ["drsZone", (p) => [Number(p.drsZone)]],
  ["racingLine", (p) => [p.racingLineOffset]],
  ["racingLineGt3", (p) => [p.racingLineOffsetGt3]],
  ["racingLineRoad", (p) => [p.racingLineOffsetRoad ?? -999]],
  ["plannedSpeed", (p) => [p.optimalSpeedKmh]],
  ["brakingLimit", (p) => [p.brakeLimitKmh]],
  ["brakingZone", (p) => [p.brakingZone]],
  ["grip", (p) => [p.gripMultiplier]],
];

function fieldHashes(points: readonly TrackSamplePoint[]): string {
  return FIELDS.map(([name, values]) => {
    const hash = new Fnv();
    for (const p of points)
      for (const v of values(p)) {
        if (v === undefined) throw new Error(`${name} is missing`);
        hash.add(v);
      }
    return `    {"${name}", ${hash}},`;
  }).join("\n");
}

function reference(name: string, id: string, file: string): string {
  setActiveTrack(id, JSON.parse(readFileSync(file, "utf8")) as RawTrackJson);
  const track = getActiveTrackData();
  const L = track.totalLengthM;
  const random = randomFrom(2026);

  const places = new Fnv();
  for (const p of track.samples) {
    places.text(p.turnName);
    places.text(p.runoffStyle);
  }

  // Up to two laps either way
  const between: TrackSamplePoint[] = [];
  const curvatures = new Fnv();
  const heights = new Fnv();
  for (let i = 0; i < 5000; i++) {
    const s = (random() - 0.5) * 4 * L;
    const p = track.getSampleAtDistance(s);
    between.push(p);
    curvatures.add(track.sampleCurvatureAtDistance!(s));
    heights.add(evaluateSampleLateralHeightM(p, (random() - 0.5) * 40));
  }

  // On the road, beside it, and anywhere; with a good hint, a wrong one and none
  const located = [new Fnv(), new Fnv(), new Fnv(), new Fnv()];
  const projected = [new Fnv(), new Fnv(), new Fnv()];
  const projectedSamples: TrackSamplePoint[] = [];
  for (let i = 0; i < 6000; i++) {
    const p = track.getSampleAtDistance(random() * L);
    const spread = [14, 120, 3000][i % 3];
    const x = p.position.x + (random() - 0.5) * spread;
    const z = p.position.z + (random() - 0.5) * spread;
    const guess = random();
    const hint = [undefined, p.s + (guess - 0.5) * 40, guess * L][Math.floor(i / 3) % 3];
    const at = track.locateWorldPoint(x, z, hint);
    [at.i0, at.t, at.s, at.lateralH].forEach((v, k) => located[k].add(v));
    const on = track.projectWorldToTrack(x, z, hint);
    [on.s, on.lateralOffset, on.distSq].forEach((v, k) => projected[k].add(v));
    projectedSamples.push(on.sample);
  }

  return `constexpr FieldReference k${name}Samples[] = {
${fieldHashes(track.samples)}
};
constexpr FieldReference k${name}Between[] = {
${fieldHashes(between)}
};
constexpr FieldReference k${name}Projected[] = {
${fieldHashes(projectedSamples)}
};
constexpr TrackReference k${name} = {
    ${track.samples.length}, ${places}, ${curvatures}, ${heights},
    {${located.join(", ")}},
    {${projected.join(", ")}}};
`;
}

/** The zones a circuit of this name and length ends up with */
function drsReference(name: string, id: string, lengthMeters: number, zone: string): string {
  const raw = JSON.parse(readFileSync(HILLY, "utf8")) as RawTrackJson;
  raw.metadata.lengthMeters = lengthMeters;
  raw.drsZones[0].id = zone;
  setActiveTrack(id, raw);
  return `constexpr double k${name}[] = {${RWANDA_DRS_ZONES[0].start}, ${RWANDA_DRS_ZONES[0].end}};`;
}

writeFileSync(HILLY, `${JSON.stringify(hillyTrack()).replace(/\{"s"/g, '\n{"s"')}\n`);
console.log(`// Made by tools/track-reference.ts. Don't edit.

${reference("TestPad", "test_pad", "test-content/tracks/test_pad/track_data.json")}
${reference("Hilly", "hilly", HILLY)}
${drsReference("SpielbergZone", "spielberg", 4314.25, "ZONE_2")}
${drsReference("NorisringZone", "norisring", 2157.33, "ZONE_0")}
${drsReference("OtherNorisringZone", "norisring", 2300, "ZONE_0")}`);
