/**
 * Where the web starts a flying lap (`hotLapStartPoint`, `startPose`), how fast (`own-pace.ts`) and the cars put down
 * there (`resetToStartGrid`), for tests/flying_start_test.cpp. The circuits are the two made-up ones begun elsewhere on
 * their laps and made larger or smaller, which the port makes again from the same numbers.
 *
 * In a checkout of upstream's main with this folder and `native/tests` copied into it, from the repository's root:
 *   npx tsx native/tools/flying-start-reference.ts > native/tests/flying_start_reference.json
 */
import { readFileSync } from "node:fs";
import { NISSAN_R32_SIM_PROFILE } from "../../src/lib/sim/classic/NissanR32Sim";
import { NISSAN_R33_SIM_PROFILE } from "../../src/lib/sim/classic/NissanR33Sim";
import { F12026CarSim } from "../../src/lib/sim/f12026-car/F12026CarSim";
import { ownPaceFor, ownSpeedAt } from "../../src/lib/sim/own-pace";
import { VW_SCIROCCO_SIM_PROFILE } from "../../src/lib/sim/road/VwSciroccoSim";
import { flyingStartPoint, hotLapStartPoint, rollingStartSlots, rollingStartSpeedMs, startHandsOffRunM, startPose } from "../../src/lib/sim/simulator-car";
import { getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";

let seed = 4207;
const random = () => {
  // mulberry32
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const within = (lo: number, hi: number) => lo + (hi - lo) * random();
const cars = { "vw-scirocco-gtx": VW_SCIROCCO_SIM_PROFILE, "nissan-r33-jgtc": NISSAN_R33_SIM_PROFILE, "nissan-r32-jtcc": NISSAN_R32_SIM_PROFILE };
type Sample = { s: number; p: number[] };

/** As `madeTrack` of the test */
function madeTrack(base: string, first: number, scale: number): RawTrackJson {
  const raw = JSON.parse(readFileSync(base === "pad" ? "test-content/tracks/test_pad/track_data.json" : "native/tests/hilly_track.json", "utf8"));
  for (const key of ["pitLane", "sectors", "checkpoints", "boundaries"]) delete raw[key];
  for (const key of ["turns", "drsZones", "cameras", "spawnGrid"]) raw[key] = [];
  const length: number = raw.metadata.lengthMeters;
  const old: Sample[] = raw.samples;
  const from = old[first].s;
  raw.samples = old.map((_, i) => {
    const sample = old[(first + i) % old.length];
    return { ...sample, s: (sample.s - from + (sample.s < from ? length : 0)) * scale, p: sample.p.map((x) => x * scale) };
  });
  raw.metadata.lengthMeters = length * scale;
  return raw as RawTrackJson;
}

const circuits = Array.from({ length: 48 }, (_, k) => {
  const base = k % 2 ? "hilly" : "pad";
  const first = k < 2 ? 0 : Math.floor(random() * 360);
  const scale = k < 2 ? 1 : [1, within(0.6, 1.4), within(0.3, 0.6), within(0.145, 0.2)][k % 4 === 0 ? 0 : (k >> 1) % 4];
  setActiveTrack(`made_${k}`, madeTrack(base, first, scale));
  const track = getActiveTrackData();
  const L = track.totalLengthM;
  const start = hotLapStartPoint(track);
  const put = Object.entries(cars).map(([id, profile]) => {
    const sim = new F12026CarSim(track, null, profile);
    sim.resetToStartGrid(true);
    const pace = ownPaceFor(track, sim.vehicleId, sim.racingLineId);
    if (!pace) throw new Error("no pace");
    const v = sim as unknown as { vehicle: { posX: number; posZ: number; yaw: number } };
    return { car: id, at: [sim.sMeters, sim.lateralOffsetM, sim.vxMs], pace: Array.from({ length: 12 }, (_u, i) => ownSpeedAt(pace, (i * L) / 11.7)), t: Object.keys(v.vehicle).length > 0 };
  });
  const nobody = ownPaceFor(track, "nobody" as never, "gt3");
  if (!nobody) throw new Error("no pace");
  // Things in the way of the first second
  const poses = Array.from({ length: 14 }, (_u, i) => {
    const s = i % 3 ? start.s : within(0, L);
    const speed = i % 2 ? within(5, 30) : within(20, 70);
    const run = startHandsOffRunM(speed);
    const line = [within(-3.5, 3.5), within(-3.5, 3.5)];
    const near = (ahead: number, side: number) => {
      const p = track.getSampleAtDistance(s + ahead);
      return [p.position.x + p.binormal.x * side, p.position.z + p.binormal.z * side];
    };
    const spots = Array.from({ length: Math.floor(random() * 4) }, () => [...near(within(-3, run), within(-7, 7)), within(0.4, 2.5), Math.floor(random() * 3)]);
    const walls = Array.from({ length: Math.floor(random() * 3) }, () => {
      const side = within(-6, 6);
      const d = within(-3, run);
      return [...near(d, side), ...near(d + within(2, 30), side + within(-1, 1)), ...(random() < 0.8 ? [-1, 1] : [within(2, 5), 6])].map((x) => Math.fround(x));
    }).map((w) => (w[0] === w[2] && w[1] === w[3] ? [w[0], w[1], w[2] + 1, w[3], w[4], w[5]] : w));
    const model = i % 7 !== 0;
    const segments = new Float32Array(walls.flat());
    const y0 = track.getSampleAtDistance(s).position.y;
    for (let w = 0; w < walls.length; w++) for (const e of [4, 5]) segments[w * 6 + e] = walls[w][e] = Math.fround(walls[w][e] + y0);
    const barriers = {
      segments,
      near: (x: number, z: number, radius: number, out: Int32Array) => {
        let n = 0;
        for (let w = 0; w < walls.length; w++) {
          const [ax, az, bx, bz] = segments.subarray(w * 6, w * 6 + 4);
          const t = Math.max(0, Math.min(1, ((x - ax) * (bx - ax) + (z - az) * (bz - az)) / ((bx - ax) ** 2 + (bz - az) ** 2)));
          if (Math.hypot(ax + t * (bx - ax) - x, az + t * (bz - az) - z) <= radius) out[n++] = w;
        }
        return n;
      },
    };
    const ground = {
      query: (x: number, z: number, _from: number, hit: { surface: string }) => {
        const spot = spots.find((o) => (x - o[0]) * (x - o[0]) + (z - o[1]) * (z - o[1]) < o[2] * o[2]);
        if (spot?.[3] === 2) return false;
        hit.surface = !spot ? "road" : spot[3] === 1 ? "kerb" : "grass";
        return true;
      },
    };
    const footprint = { halfWidthM: within(0.8, 1.1), frontM: within(1, 1.6), rearM: within(1, 1.6) };
    const [lo, hi] = [-within(2, 6), within(2, 6)];
    const at = startPose(track, model ? (ground as never) : null, s, line[0], (d) => (d === s ? line[0] : line[1]), lo, hi, footprint, run, walls.length ? (barriers as never) : null);
    return { s, speed, line, low: lo, high: hi, footprint: Object.values(footprint), model, spots, walls, at: [at.x, at.z, at.yawRad], moved: at.lateral !== line[0] };
  });
  return { base, first, scale, start: [start.s, start.maxSpeedMs ?? -1], nobody: Array.from({ length: 12 }, (_u, i) => ownSpeedAt(nobody, (i * L) / 11.7)), put: put.map(({ t: _t, ...p }) => p), poses };
});
// Many more circuits for the place alone: each of its numbers has to matter on some
const starts = Array.from({ length: 300 }, (_, k) => {
  const base = k % 2 ? "hilly" : "pad";
  const first = Math.floor(random() * 360);
  const scale = within(0.145, k % 3 ? 0.6 : 1.4);
  setActiveTrack(`start_${k}`, madeTrack(base, first, scale));
  const track = getActiveTrackData();
  const start = hotLapStartPoint(track);
  // A race's rolling start there, of a car with a made-up speed of its own
  const from = flyingStartPoint(track);
  const own = (s: number) => 12 + 30 * Math.abs(Math.sin(s / 90 + k));
  const reserved = (s: number, kmh: number) => Math.min(75, 0.9 * Math.min(own(s), kmh / 3.6));
  const spot = (s: number) => {
    const at = track.getSampleAtDistance(s);
    return reserved(s, at.brakeLimitKmh ?? at.optimalSpeedKmh);
  };
  const exit = from.cornerS === null ? 0 : reserved(from.cornerS, track.getSampleAtDistance(from.cornerS).optimalSpeedKmh);
  const speeds = [1, 3, 12].map((n) => rollingStartSpeedMs(track, from, n, spot, exit));
  return { base, first, scale, start: [start.s, start.maxSpeedMs ?? -1], rolling: { corner: from.cornerS ?? -1, places: rollingStartSlots(track, from, 12), speeds } };
});
const poses = circuits.flatMap((c) => c.poses);
console.error(`${circuits.filter((c) => c.start[1] > 0).length} at a crawl, ${poses.filter((p) => p.moved).length} of ${poses.length} moved`);
console.error(circuits.map((c) => `${c.base} ${c.scale.toFixed(2)}: ${c.put.map((p) => p.at[2].toFixed(1)).join(" ")}`).join("\n"));
process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/flying-start-reference.ts", circuits, starts })}\n`);
