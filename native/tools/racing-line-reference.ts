/**
 * The web's braking guide as the player is shown it (`live-braking-guide.ts`, `track-occupancy.ts`'s urgency) and what
 * it draws of it on the road (`racing-line-visual.ts`, `track-edge-visual.ts`), for `tests/live_guide_test.cpp` and
 * `tests/racing_line_look_test.cpp`: on the Test Pad, with and without a pit lane, and on a made-up hill climb.
 *
 * Run on upstream's code, from the root of a checkout of its main with this file in its `native/tools/`:
 *
 *   npx tsx native/tools/racing-line-reference.ts > native/tests/racing_line_reference.json
 */
import { readFileSync } from "node:fs";
import { createRacingLineVisual } from "../../src/lib/render/racing-line-visual";
import {
  DEFAULT_RACING_LINE_STYLE, EDGE_LINE_COLOURS, RACING_LINE_COLOURS, RACING_LINE_LENGTHS, RACING_LINE_SHAPES, RACING_LINE_SHOWS,
  RACING_LINE_WARNINGS, type RacingLineStyle,
} from "../../src/lib/render/racing-line-style";
import { createTrackEdgeVisual } from "../../src/lib/render/track-edge-visual";
import { NISSAN_R33_SIM_PROFILE } from "../../src/lib/sim/classic/NissanR33Sim";
import type { GroundQuery } from "../../src/lib/sim/f12026-car/TrackColliderQuery";
import { LiveBrakingGuide, rescaleBrakingGuide } from "../../src/lib/sim/live-braking-guide";
import { VW_SCIROCCO_SIM_PROFILE } from "../../src/lib/sim/road/VwSciroccoSim";
import { type BrakingGuide, brakingGuideFor, circuitBrakingGuide, withPlanningGrip } from "../../src/lib/sim/speed-profile";
import { evaluateDynamicBrakingUrgency } from "../../src/lib/sim/track-occupancy";
import { type BuiltTrackData, getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";
import type { RacingLineId } from "../../src/types/f1";

let a = 20261225;
function random(): number {
  a = (a + 0x6d2b79f5) >>> 0;
  let t = a;
  t = Math.imul(t ^ (t >>> 15), t | 1);
  t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
}
const chance = (p: number) => random() < p;
const between = (lo: number, hi: number) => lo + (hi - lo) * random();
const oneOf = <T>(list: readonly T[]) => list[Math.floor(random() * list.length)];

/** As `Fingerprint` in tests/fingerprint.hpp */
class Hash {
  private a = 0x811c9dc5;
  private b = 0x1234567;
  private view = new DataView(new ArrayBuffer(8));
  add(y: number) {
    this.view.setFloat64(0, y);
    for (const word of Number.isNaN(y) ? [0x7ff80000, 0] : [this.view.getUint32(0), this.view.getUint32(4)]) {
      this.a = Math.imul(this.a ^ word, 0x01000193);
      this.a ^= this.a >>> 15;
      this.b = Math.imul(this.b ^ word, 0x5bd1e995);
      this.b ^= this.b >>> 13;
    }
  }
  get pair() { return [this.a >>> 0, this.b >>> 0]; }
}

const pits = JSON.parse(readFileSync("native/tests/pit_road_reference.json", "utf8")).circuits as { pitLane: unknown; pitboxes?: number }[];
const COURSES = {
  pad: {},
  "pad, pits 0": { pits: 0 },
  "pad, pits 1": { pits: 1 },
  "pad, pits 4": { pits: 4 },
  climb: { climb: { finishS: 2100, endS: 2500, startS: 6000 } },
} as Record<string, { pits?: number; climb?: { finishS: number; endS: number; startS: number } }>;
const built = new Map<string, BuiltTrackData>();
function courseOf(name: string): BuiltTrackData {
  const made = built.get(name);
  if (made) return made;
  const { pits: lane, climb } = COURSES[name];
  const raw = JSON.parse(readFileSync(climb ? "native/tests/hilly_track.json" : "test-content/tracks/test_pad/track_data.json", "utf8"));
  if (climb) raw.metadata.pointToPoint = climb;
  if (lane !== undefined) {
    raw.pitLane = pits[lane].pitLane;
    if (pits[lane].pitboxes) raw.metadata.pitboxes = pits[lane].pitboxes;
  }
  setActiveTrack(climb ? "hilly" : "test_pad", raw as RawTrackJson);
  const track = getActiveTrackData();
  // Read now: the next circuit takes its place
  void track.pitLane;
  built.set(name, track);
  return track;
}

const CARS = { "vw-scirocco-gtx": VW_SCIROCCO_SIM_PROFILE.speedProfile!, "nissan-r33-jgtc": NISSAN_R33_SIM_PROFILE.speedProfile!, f1: null };
type CarId = keyof typeof CARS;
/** A road car drives the GT3s' line where its own hasn't been checked (`racingLineFor`) */
const LINES = { "vw-scirocco-gtx": "gt3", "nissan-r33-jgtc": "gt3", f1: "f1" } as Record<CarId, RacingLineId>;
/** A car's own guide on tyres that hold `share` twentieths of its grip */
function guideOf(course: string, car: CarId, share: number): BrakingGuide {
  const { samples } = courseOf(course);
  const line = LINES[car];
  const first = CARS[car] ?? circuitBrakingGuide(samples, line).car!;
  return share === 20 && !CARS[car] ? circuitBrakingGuide(samples, line) : brakingGuideFor(samples, `${car}:g${share}`, withPlanningGrip(first, share / 20), line);
}
const hashOf = (guide: { speedMs: ArrayLike<number>; brakeEnvelopeMs: ArrayLike<number>; brakingZone: ArrayLike<number> }) => {
  const hash = new Hash();
  for (const values of [guide.speedMs, guide.brakeEnvelopeMs, guide.brakingZone]) for (let i = 0; i < values.length; i++) hash.add(values[i]);
  return hash.pair;
};
const emptyLike = (guide: BrakingGuide) => {
  const n = guide.speedMs.length;
  return { speedMs: new Float64Array(n), brakeEnvelopeMs: new Float64Array(n), brakingZone: new Float32Array(n) };
};

// Guides for other grips and masses
const rescaled = (["pad", "climb"] as const).flatMap((course) =>
  (Object.keys(CARS) as CarId[]).flatMap((car) =>
    [20, 13].flatMap((share) =>
      [[1, 1], [0.8, 1], [1.04, 1], [1, 1.1], [1, 0.93], [0.55, 1.3]].map(([grip, massRatio]) => {
        const base = guideOf(course, car, share);
        const out = emptyLike(base);
        rescaleBrakingGuide(base, grip, massRatio, out);
        return { course, car, share, grip, massRatio, hash: hashOf(out) };
      }),
    ),
  ),
);

// The guide as it follows a car
const followed = (["pad", "climb"] as const).map((course) => {
  const live = new LiveBrakingGuide();
  let share = 20;
  let follow = true;
  let car: CarId = "vw-scirocco-gtx";
  let grip = 0.93;
  let mass = 1180;
  const frames = [];
  for (let k = 0; k < 900; k++) {
    if (chance(0.006)) share = oneOf([20, 18, 13]);
    if (chance(0.01)) follow = !follow;
    if (chance(0.003)) car = oneOf(["vw-scirocco-gtx", "nissan-r33-jgtc"] as const);
    if (chance(0.02)) grip = between(0.3, 1.3);
    mass -= 0.05;
    const reading = { grip: chance(0.02) ? NaN : chance(0.4) ? 0.999 : grip + between(-0.03, 0.03), massKg: chance(0.02) ? 0 : mass };
    const dt = oneOf([1 / 60, 1 / 60, 1 / 144, 0.1]);
    const shown = live.update(guideOf(course, car, share), reading, dt, follow)!;
    // JSON has no NaN
    frames.push([share, Number(follow), car === "vw-scirocco-gtx" ? 0 : 1, Number.isNaN(reading.grip) ? null : reading.grip, reading.massKg, dt, live.solves, ...(k % 25 === 24 ? hashOf(shown) : [])]);
  }
  return { course, frames };
});

/** Somewhere on or near the lap, now and then just by the line */
const placeOn = (L: number) => (chance(0.15) ? oneOf([0, L - 0.5, 3, L - 40]) : between(0, L));

// How urgent braking is
const urgencies = (["pad", "climb"] as const).flatMap((course) =>
  (Object.keys(CARS) as CarId[]).map((car) => {
    const track = courseOf(course);
    const L = track.totalLengthM;
    const guide = guideOf(course, car, 20);
    return {
      course, car,
      asked: Array.from({ length: 700 }, () => {
        const s = placeOn(L);
        const speed = chance(0.1) ? between(-3, 12) : between(5, 95);
        const at = (s + (chance(0.8) ? between(-5, 200) : between(0, L)) + L) % L;
        const lead = oneOf([0.4, 0.65, 1]);
        return [s, speed, at, lead, evaluateDynamicBrakingUrgency(track, s, speed, at, guide, lead)];
      }),
    };
  }),
);

/** The ground of a made-up model: a little over the road or under it, and none in places */
const ground = {
  query(x: number, z: number, probeY: number, out: { height: number }) {
    if (Math.sin(x * 0.05 + z * 0.03) > 0.9) return false;
    out.height = probeY - 1.5 + 0.1 * Math.sin(x * 0.013 + z * 0.021);
    return true;
  },
} as unknown as GroundQuery;

interface Drawn {
  geometry: { getAttribute(name: string): { array: ArrayLike<number> }; getIndex(): { array: ArrayLike<number> } | null; drawRange: { start: number; count: number } };
}
/** What a mesh draws: its flat pieces, without those that can't be seen */
function piecesOf(mesh: Drawn) {
  const position = mesh.geometry.getAttribute("position").array;
  const colour = mesh.geometry.getAttribute("color").array;
  const index = mesh.geometry.getIndex()!.array;
  const { start, count } = mesh.geometry.drawRange;
  const hash = new Hash();
  let pieces = 0;
  let first: number[] | null = null;
  for (let t = start; t < start + count; t += 6) {
    const v = index[t];
    const alpha = colour[4 * v + 3];
    const spread = Math.abs(position[3 * v] - position[3 * v + 3]) + Math.abs(position[3 * v + 2] - position[3 * v + 5]);
    if (!(alpha > 0) || spread === 0) continue;
    const piece = [...Array.from({ length: 12 }, (_, k) => position[3 * v + k]), ...Array.from({ length: 4 }, (_, k) => colour[4 * v + k])];
    first ??= piece;
    for (const y of piece) hash.add(y);
    pieces++;
  }
  return { pieces, first, hash: hash.pair };
}

const COURSE_NAMES = Object.keys(COURSES);
const pictures = Array.from({ length: 140 }, (_, k) => {
  const course = COURSE_NAMES[k % COURSE_NAMES.length];
  const track = courseOf(course);
  const car = oneOf(Object.keys(CARS) as CarId[]);
  const grip = chance(0.5) ? 1 : between(0.6, 1.1);
  const base = guideOf(course, car, 20);
  const guide: BrakingGuide = { ...base, ...emptyLike(base) };
  rescaleBrakingGuide(base, grip, 1, guide);
  const style: RacingLineStyle = k < 5 ? { ...DEFAULT_RACING_LINE_STYLE } : {
    shows: oneOf(RACING_LINE_SHOWS), followsGrip: chance(0.5), length: oneOf(RACING_LINE_LENGTHS), opacity: 1, colour: oneOf(RACING_LINE_COLOURS),
    shape: oneOf(RACING_LINE_SHAPES), warning: oneOf(RACING_LINE_WARNINGS), edges: true, edgeColour: oneOf(EDGE_LINE_COLOURS),
  };
  const frame = { carS: placeOn(track.totalLengthM), carSpeedMs: between(0, 80), guide };
  const onGround = chance(0.7);
  const line = createRacingLineVisual(track);
  const edges = createTrackEdgeVisual(track);
  if (onGround) {
    line.seat(ground);
    edges.seat(ground);
  }
  line.setStyle(style);
  edges.setStyle({ length: style.length, warning: style.warning, colour: style.edgeColour });
  line.update(frame);
  edges.update(frame, true);
  return {
    course, car, grip, onGround, style, s: frame.carS, speed: frame.carSpeedMs,
    line: piecesOf(line.mesh as unknown as Drawn), edges: piecesOf(edges.mesh as unknown as Drawn),
    broken: edges.drawnAt.map((side) => side.reduce((sum, on) => sum + 1 - on, 0)),
  };
});
console.error(`${rescaled.length} guides, ${followed.map((f) => f.frames.at(-1)![6]).join(" and ")} solves, urgencies of ${new Set(urgencies.flatMap((u) => u.asked.map((x) => x[4]))).size} kinds`);
console.error(`${pictures.length} pictures, lines of ${pictures.map((p) => p.line.pieces).join(" ")}; edges broken at ${pictures.slice(0, 5).map((p) => p.broken.join("+")).join(", ")}`);
const cars = Object.fromEntries((Object.keys(CARS) as CarId[]).filter((id) => CARS[id]).map((id) => [id, { ...CARS[id], line: LINES[id] }]));
console.log(JSON.stringify({ cars, rescaled, followed, urgencies, pictures }));
