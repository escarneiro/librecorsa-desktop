/**
 * The web's show around a race, for tests/podium_test.cpp: the cameras of the start and of the result (`StartCameraPlan`,
 * `startOrbitPose`, `resultsOrbitPose`, `stepResultsMix`), the circuit from the air (`MenuAerial`), and the podium
 * (`PodiumFlow`, `podiumStretch`, `podiumSet`, `podiumCameraAt`, `liftOverGround`, `podiumBoard`) with the texts of its board.
 *
 * In a checkout of upstream's main with this folder and `native/tests` copied into it, from the repository's root:
 *   npx tsx native/tools/podium-reference.ts > native/tests/podium_reference.json
 */
import "./css-stub";
import { readFileSync } from "node:fs";
import React from "react";
import { renderToStaticMarkup } from "react-dom/server";
import * as THREE from "three";
import { PodiumBoard } from "../../src/components/hud/PodiumBoard";
import { I18nProvider } from "../../src/i18n/I18nProvider";
import { MenuAerial } from "../../src/lib/render/menu-aerial";
import { liftOverGround, podiumCameraAt, podiumDistance, PodiumFlow, podiumSet, podiumStretch } from "../../src/lib/render/podium-shot";
import { resultsOrbitPose } from "../../src/lib/render/results-orbit";
import { startOrbitPose } from "../../src/lib/render/start-orbit";
import { resultsMixGain, stepResultsMix } from "../../src/lib/show/results-backdrop";
import { StartCameraPlan } from "../../src/lib/show/start-camera";
import { podiumBoard } from "../../src/lib/show/podium-board";
import { seededRng } from "../../src/lib/sim/ai-tuning";
import type { GroundHit, GroundQuery } from "../../src/lib/sim/f12026-car/TrackColliderQuery";
import { getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";
import type { RaceResultEntry, RaceStatus } from "../../src/types/f1";

const rnd = seededRng(818);
const within = (a: number, b: number) => a + rnd() * (b - a);
const whole = (a: number, b: number) => Math.floor(within(a, b + 1));
const xyz = (v: THREE.Vector3) => [v.x, v.y, v.z];
const turned = (q: THREE.Quaternion) => [q.x, q.y, q.z, q.w];
const none = -1000;

// The start's camera: waits that are known, unknown, too short, or jump; lights, pauses, switched off
const PHASES = ["lights", "racing", "finished", undefined] as const;
const starts = Array.from({ length: 60 }, () => {
  const plan = new StartCameraPlan();
  const frames: number[][] = [];
  let to: number | null = rnd() < 0.15 ? null : within(1, 14);
  let on = rnd() > 0.1;
  let phase = 0;
  let lights = rnd() < 0.05 ? 1 : 0;
  for (let i = 0; i < 160; i++) {
    const dt = rnd() < 0.1 ? 0 : within(0.02, 0.2);
    if (to !== null) to -= dt;
    if (rnd() < 0.004) to = rnd() < 0.3 ? null : within(0.5, 9);
    if (rnd() < 0.01) on = !on;
    if (rnd() < 0.02) phase = phase ? 0 : whole(1, 3);
    if (to !== null && to < 0 && lights < 5) lights++;
    if (!phase && rnd() < 0.01) { lights = 0; to = within(1, 12); }
    const reset = rnd() < 0.005;
    if (reset) plan.reset();
    const shot = plan.update({ enabled: on, showPlaying: false, phase: PHASES[phase], lightsOn: lights, toLightsS: to, dtS: dt });
    frames.push([Number(reset), Number(on), Number(phase === 0), lights, to ?? none, dt, shot.active ? shot.progress : none]);
  }
  return frames;
});

const at = new THREE.Vector3();
const look = new THREE.Vector3();
const orbits = Array.from({ length: 60 }, (_, i) => {
  const of = i % 2;
  const t = i < 4 ? [0, 0, 1, 48][i] : of ? within(-1, 120) : within(-0.1, 1.1);
  const place = new THREE.Vector3(within(-900, 900), within(-20, 80), within(-900, 900));
  const turn = new THREE.Quaternion().setFromEuler(new THREE.Euler(within(-0.2, 0.2), within(-3, 3), within(-0.2, 0.2), "YXZ"));
  if (of) resultsOrbitPose(t, false, at, look);
  else startOrbitPose(t, false, at, look);
  return { results: of, t, place: xyz(place), turn: turned(turn), at: xyz(at.applyQuaternion(turn).add(place)), look: xyz(look.applyQuaternion(turn).add(place)) };
});
let mix = 1;
let shown = false;
const hush = Array.from({ length: 300 }, () => {
  if (rnd() < 0.03) shown = !shown;
  const dt = rnd() < 0.03 ? -1 : within(0, 0.1);
  mix = stepResultsMix(mix, shown, dt);
  return [Number(shown), dt, resultsMixGain(mix)];
});

const HILLY = JSON.parse(readFileSync("native/tests/hilly_track.json", "utf8"));
const PAD = JSON.parse(readFileSync("test-content/tracks/test_pad/track_data.json", "utf8"));
/** The pad so many times as large: its corners are hardly bends. As in the test */
type Placed = { s: number; p: number[]; r: number[] };
const larger = (by: number) => ({
  ...PAD,
  metadata: { ...PAD.metadata, lengthMeters: PAD.metadata.lengthMeters * by, sampleSpacingM: PAD.metadata.sampleSpacingM * by },
  spawnGrid: PAD.spawnGrid.map((g: { s: number }) => ({ ...g, s: g.s * by })),
  samples: PAD.samples.map((q: Placed) => ({ ...q, s: q.s * by, p: q.p.map((v) => v * by), r: q.r.map((v) => v * by) })),
});
/** One long bend that is no corner, of 500 m */
const round = {
  ...PAD,
  metadata: { ...PAD.metadata, lengthMeters: 3150, sampleSpacingM: 8.75 },
  spawnGrid: [{ ...PAD.spawnGrid[0], s: 3120 }],
  samples: PAD.samples.slice(0, 360).map((q: Placed & { t: number[] }, i: number) => {
    const [x, z] = [500 * Math.sin(i / 57.29577951308232), 500 * Math.cos(i / 57.29577951308232)];
    return { ...q, s: i * 8.75, p: [x, 0, z], r: [x, 0, z], t: [z / 500, 0, -x / 500] };
  }),
};
const TRACKS: Record<string, unknown> = {
  pad: PAD,
  round,
  wide8: larger(8),
  wide16: larger(16),
  hilly: HILLY,
  climb: { ...HILLY, metadata: { ...HILLY.metadata, pointToPoint: { finishS: 2100, endS: 2500, startS: 6000 } } },
};

/** Banked over a stretch about the pole, with a grade, ripples and holes: as in the test */
interface Lay { x: number; y: number; z: number; fx: number; fz: number; bank: number; flat: number; grade: number; ripple: number; hole: number }
const groundOf = (l: Lay): GroundQuery => ({
  query(x: number, z: number, from: number, out: GroundHit): boolean {
    const along = (x - l.x) * l.fx + (z - l.z) * l.fz;
    const across = (x - l.x) * l.fz - (z - l.z) * l.fx;
    if (Math.abs(along - l.hole) < 2) return false;
    const share = Math.max(0, Math.min(1, (l.flat - Math.abs(along)) / 20));
    const y = l.y + l.bank * across * share + l.grade * along + l.ripple * Math.sin(x * 0.9) * Math.sin(z * 0.7);
    if (y > from) return false;
    out.height = y;
    return true;
  },
} as GroundQuery);

const circuits = Object.entries(TRACKS).map(([name, data]) => {
  setActiveTrack("test_pad", data as RawTrackJson);
  const track = getActiveTrackData();
  const L = track.totalLengthM;
  const pole = track.spawnGrid[0]?.s ?? L - 30;
  const tours = [pole, within(0, L), within(0, L)].map((from) => {
    const tour = new MenuAerial(track);
    tour.restart(from);
    const out = { position: new THREE.Vector3(), lookAt: new THREE.Vector3(), fovDeg: 0 };
    const views = Array.from({ length: 60 }, (_, i) => {
      const t = i < 40 ? i * 2.45 : within(-1, 200);
      const [aspect, haze] = [rnd() < 0.2 ? within(0.4, 1) : within(1, 2.4), rnd() < 0.5 ? 0.00035 : within(0, 0.003)];
      tour.pose(t, aspect, haze, false, out);
      return [t, aspect, haze, ...xyz(out.position), ...xyz(out.lookAt), out.fovDeg];
    });
    const inside = tour as unknown as { shot(i: number): unknown; clearOfMenu(shot: unknown): number };
    return { from, views, clear: Array.from({ length: 12 }, (_, i) => inside.clearOfMenu(inside.shot(i))) };
  });
  const sets = Array.from({ length: 160 }, (_, i) => {
    // The first ones as the straight is: level, then a bank with and without a flat stretch near
    const s = i < 80 ? pole : within(0, L);
    const road = track.getSampleAtDistance(s);
    const f = new THREE.Vector3(road.tangent.x, 0, road.tangent.z).normalize();
    const lay: Lay = {
      x: road.position.x, y: road.position.y, z: road.position.z, fx: f.x, fz: f.z,
      bank: i % 4 === 0 ? 0 : Math.tan((within(-32, 32) * Math.PI) / 180), flat: rnd() < 0.5 ? within(10, 200) : 1e9,
      grade: rnd() < 0.5 ? 0 : within(-0.12, 0.12), ripple: rnd() < 0.6 ? 0 : within(0, 0.2), hole: rnd() < 0.7 ? 1e9 : within(-12, 25),
    };
    // Steeper than any road, now and then
    if (i % 20 === 7) Object.assign(lay, { bank: 1.2, grade: 0.1, hole: 1e9 });
    // And about as banked as a podium may be
    if (i % 5 === 3) Object.assign(lay, { bank: Math.tan((within(2.6, 3.4) * Math.PI) / 180), ripple: 0, hole: 1e9 });
    const ground = groundOf(lay);
    const stretch = podiumStretch(track, ground, s);
    const set = podiumSet(track, ground);
    const [u, aspect] = [within(-0.1, 1.1), within(0.15, 2.4)];
    let height = 0;
    if (set) {
      podiumCameraAt(set, u, aspect, at, look);
      height = at.y;
      if (rnd() < 0.4) at.y -= within(0, 3);
    }
    const before = xyz(at);
    if (set) liftOverGround(at, ground);
    return {
      s, lay, stretch: stretch ? [stretch.bankDeg, stretch.tiltDeg] : null, distance: podiumDistance(track, ground, s),
      set: set && { slots: set.slots.map((slot) => [...xyz(slot.position), ...turned(slot.quaternion)]), forward: xyz(set.forward), left: xyz(set.left) },
      u, aspect, camera: before, height, lifted: xyz(at), look: xyz(look),
    };
  });
  return { name, tours, sets };
});

// Races from the player's flag on: who comes in when, retires, and what is passed over
const STAGES = ["idle", "waiting", "playing", "board", "done"];
const entry = (code: number, player: boolean): RaceResultEntry => ({
  position: 0, driverCode: `C${code}`, name: `C${code}`, teamColorHex: "#fff", isPlayer: player, finishTimeS: null, gapS: null,
  lapsDown: 0, lapsCompleted: 3, bestLapMs: rnd() < 0.1 ? null : whole(80000, 80030), dnf: false,
});
const plain = (r: RaceResultEntry) => [Number(r.driverCode.slice(1)), Number(r.isPlayer), r.finishTimeS ?? none, r.gapS ?? none, r.lapsDown, r.bestLapMs ?? none, Number(r.dnf), Number(Boolean(r.dq))];
function ordered(rows: RaceResultEntry[]) {
  const out = [...rows].sort((a, b) => Number(Boolean(a.dq)) - Number(Boolean(b.dq)) || Number(a.dnf) - Number(b.dnf) || (a.finishTimeS ?? 1e6) - (b.finishTimeS ?? 1e6));
  out.forEach((r, i) => {
    r.position = i + 1;
    r.gapS = i > 0 && r.finishTimeS !== null && r.lapsDown === 0 ? r.finishTimeS - out[0].finishTimeS! : null;
  });
  return out;
}
const flows = Array.from({ length: 30 }, (_, n) => {
  const flow = new PodiumFlow();
  const size = whole(1, 5);
  const rows = Array.from({ length: size }, (_, i) => entry(i, i === size - 1));
  const comes = rows.map(() => (rnd() < 0.15 ? Infinity : within(0, 12)));
  const mine = rows[size - 1];
  if (n % 9 === 8) mine.dnf = true;
  const stands = rnd() > 0.2;
  let board = rnd() > 0.2;
  const frames: { race: number[][] | null; final: number; dt: number; board: number; skip: number; stage: number; rows: number[]; shot: number; boardS: number }[] = [];
  let t = 0;
  const starts = within(0, 1);
  let gone = false;
  for (let i = 0; i < 200 && t < 90; i++) {
    const dt = rnd() < 0.05 ? 0 : within(0.1, 0.9);
    t += dt;
    if (t > starts && mine.finishTimeS === null && !mine.dnf) mine.finishTimeS = 300;
    rows.forEach((r, k) => {
      if (r !== mine && r.finishTimeS === null && !r.dnf && t > comes[k]) {
        if (rnd() < 0.15) r.dnf = true;
        else r.finishTimeS = 295 + comes[k];
      }
    });
    if (rnd() < 0.01) board = !board;
    if (rnd() < 0.004) gone = !gone;
    const results = !gone && (mine.finishTimeS !== null || mine.dnf) ? ordered(rows) : undefined;
    const final = Boolean(results) && (rows.every((r) => r.dnf || r.finishTimeS !== null) || t > 55);
    let stood: number[] = [];
    flow.step({ results, resultsFinal: final } as unknown as RaceStatus, dt, true, (top) => ((stood = top.map((r) => Number(r.driverCode.slice(1)))), stands), board);
    const skip = rnd() < 0.02 ? 1 + Number(flow.skip()) : 0;
    frames.push({ race: results ? results.map(plain) : null, final: Number(final), dt, board: Number(board), skip, stage: STAGES.indexOf(flow.stage), rows: stood, shot: flow.elapsedS, boardS: flow.boardElapsedS });
  }
  return { stands, frames };
});

(globalThis as Record<string, unknown>).window = { localStorage: { getItem: () => null, setItem: () => {} }, addEventListener: () => {}, removeEventListener: () => {}, matchMedia: () => ({ matches: false, addEventListener: () => {}, removeEventListener: () => {} }) };
const gapsOf = (race: RaceStatus) => {
  const html = renderToStaticMarkup(React.createElement(I18nProvider, null, React.createElement(PodiumBoard, { race, context: null, trackName: "T", timeS: () => 0 }))).replace(/<!-- -->/g, "");
  return [...html.matchAll(/<bdi>([^<]*)<\/bdi>/g)].map((m) => m[1]);
};
const boards = Array.from({ length: 80 }, (_, n) => {
  const size = n < 6 ? n + 1 : whole(1, 20);
  const me = whole(0, size - 1);
  const rows = Array.from({ length: size }, (_, i) => {
    const r = entry(i, i === me);
    r.finishTimeS = rnd() < 0.15 ? null : 300 + within(0, 90);
    if (rnd() < 0.08) r.bestLapMs = 0;
    if (rnd() < 0.12) { r.dnf = true; r.finishTimeS = null; }
    if (rnd() < 0.08) r.dq = true;
    return r;
  });
  const results = ordered(rows);
  results.forEach((r, i) => { if (i > 0 && r.finishTimeS !== null && rnd() < 0.2) { r.lapsDown = whole(1, 3); r.gapS = null; } });
  const final = rnd() < 0.5;
  const board = podiumBoard(results, final, null);
  const code = (d: { code: string }) => Number(d.code.slice(1));
  return {
    results: results.map(plain), final,
    board: board && {
      podium: board.podium.map((e) => [e.position, code(e.driver)]), rest: board.rest.map((e) => [e.position, code(e.driver)]), apart: board.playerApart,
      fastest: board.fastest ? [code(board.fastest.driver), board.fastest.ms] : null,
      // The cards first, by the second, the first and the third place
      gaps: gapsOf({ results, resultsFinal: final } as unknown as RaceStatus),
    },
  };
});

process.stdout.write(JSON.stringify({ starts, orbits, hush, circuits, flows, boards }));
