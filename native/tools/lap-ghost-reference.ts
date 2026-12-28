/**
 * Where the web version's ghosts are: made-up laps moved onto another version of a circuit (`alignGhostToTrack`) and
 * played at any time (`GhostPlayer`), and how much is seen of one near the player's car, as fingerprints for
 * `tests/lap_ghost_test.cpp`. From the repository's root:
 *
 *   npx tsx native/tools/lap-ghost-reference.ts > native/tests/lap_ghost_reference.inc
 */
import { readFileSync } from "node:fs";
import { getActiveTrackData, setActiveTrack, type BuiltTrackData } from "../../src/lib/track-data";
import { alignGhostToTrack, applyGroundTransform, fitGroundTransform, ghostFade, offRoadShare, trackGeometryKey } from "../../src/lib/sim/ghost-align";
import { GhostPlayer, steadyGhostData } from "../../src/lib/sim/lap-recorder";
import type { LapRecording } from "../../src/lib/sim/lap-types";
import { around, printFingerprints, within } from "./fingerprint";

const chance = (share: number) => within(0, 1) < share;
const pick = (n: number) => Math.floor(within(0, n));

const circuit = (id: string, file: string): BuiltTrackData => {
  setActiveTrack(id, JSON.parse(readFileSync(file, "utf8")));
  return getActiveTrackData();
};
const TRACKS = [circuit("test_pad", "test-content/tracks/test_pad/track_data.json"), circuit("hilly", "native/tests/hilly_track.json")];

/** A lap beside the middle of the road, the circuit turned, stretched and moved */
function made(track: BuiltTrackData): LapRecording {
  const n = chance(0.05) ? pick(4) : chance(0.1) ? 30 + pick(30) : 100 + pick(500);
  const L = track.totalLengthM;
  const own = chance(0.3);
  const small = chance(0.3) ? 0.01 : 1;
  const T = {
    theta: own ? 0 : within(-3, 3) * small, scale: own ? 1 : 1 + within(-0.3, 0.3) * small,
    ax: within(-50, 50), az: within(-50, 50), bx: 0, bz: 0,
  };
  T.bx = T.ax + (own ? 0 : within(-300, 300) * small * small);
  T.bz = T.az + (own ? 0 : within(-300, 300) * small * small);
  const seconds = within(20, 60);
  const wander = within(0, chance(0.2) ? 40 : 5);
  const late = chance(0.5) ? 0.05 : 0;
  const first = chance(0.1) ? within(0.2, 3) : 0.02;
  const data: number[] = [];
  for (let i = 0; i < n; i++) {
    const t = first + ((seconds - first) * i) / Math.max(1, n - 1);
    const seen = t + within(0, late);
    const s = Math.min(L, (seen / seconds) * L);
    const at = track.getSampleAtDistance(s);
    const aside = wander * Math.sin(i / 9);
    const p = applyGroundTransform(T, at.position.x + at.binormal.x * aside, at.position.z + at.binormal.z * aside);
    const speed = chance(0.02) ? within(0, 400) : (L / seconds) * 3.6 * T.scale;
    data.push(t, s * T.scale, p.x, at.position.y, p.z, within(-1, 1), within(-1, 1), within(-1, 1), within(-1, 1), speed, within(0, 1), within(0, 1), within(-1, 1), pick(8));
  }
  // Now and then two that are the same, or none at all
  if (n > 9 && chance(0.2)) for (let k = 5; k < 9; k++) data[14 * 8 + k] = data[14 * 7 + k];
  if (n > 9 && chance(0.2)) for (let k = 5; k < 9; k++) data[14 * 5 + k] = 0;
  const lap = { version: 1, trackId: "made_up", vehicle: "vw-scirocco-gtx", driverName: "Driver", driverCode: "DRV", lapTimeMs: seconds * 1000, sectorTimesMs: [1, 1, 1], recordedAt: 0, sampleHz: Math.max(1, n / seconds), data } as unknown as LapRecording;
  const version = pick(3);
  if (version === 1) lap.trackGeometry = trackGeometryKey(track);
  if (version === 2) lap.trackGeometry = "0123abcd";
  if (chance(0.5)) lap.trackLengthM = L * T.scale;
  return lap;
}
const keyed = (key: string | undefined) => (key === undefined ? [] : [...Buffer.from(key)]);

function moved(i: number): number[] {
  const track = TRACKS[i % 2];
  const lap = made(track);
  const { recording, aligned } = alignGhostToTrack(lap, track);
  return [Number(aligned), recording.trackLengthM ?? -1, ...keyed(recording.trackGeometry), offRoadShare(lap, track), ...recording.data];
}

function played(i: number): number[] {
  const lap = made(TRACKS[i % 2]);
  const player = new GhostPlayer(lap);
  const out = steadyGhostData(lap);
  for (let k = 0; k < 40; k++) {
    const g = player.sampleAt(k === 0 ? NaN : around(-1, 70));
    if (g) out.push(g.t, g.s, g.x, g.y, g.z, g.qx, g.qy, g.qz, g.qw, g.speedKmh, g.throttle, g.brake, g.steer, g.gear);
    else out.push(-1e9);
  }
  return out;
}

function fitted(): number[] {
  const n = 1 + pick(9);
  const points = () => Array.from({ length: n }, () => ({ x: around(-500, 500), z: around(-500, 500) }));
  const T = fitGroundTransform(points(), points());
  const p = applyGroundTransform(T, within(-500, 500), within(-500, 500));
  return [T.theta, T.scale, T.ax, T.az, T.bx, T.bz, p.x, p.z];
}

printFingerprints("lap-ghost-reference.ts", 200, { moved, played, fitted, fade: () => ghostFade(around(-2, 20)) });
