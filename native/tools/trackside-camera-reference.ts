/**
 * The web version's cameras beside the track (`TracksideBroadcastDirector` in render/camera-rig.ts, with what blocks their
 * view, render/segment-occluder.ts) and its free camera (render/free-camera.ts), for tests/trackside_camera_test.cpp:
 * where the stations of two circuits stand, where they go when walls, woods, banks and roofs are in the way, what they
 * film of made-up drives, and made-up flights.
 *
 * Run on upstream's code, from the root of a checkout of its main with this file in its `native/tools/`:
 *
 *   npx tsx native/tools/trackside-camera-reference.ts > native/tests/trackside_camera_reference.json
 *
 * A circuit's own model instead, to check locally (`LCD_TRACKSIDE_REFERENCE=that.json` makes the test read it; never
 * commit one made of a mod): CIRCUIT=path/to/track_data.json MODEL=path/to.glb npx tsx native/tools/trackside-camera-reference.ts
 */
import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import * as THREE from "three";
import { sightLineOccluders, TracksideBroadcastDirector } from "../../src/lib/render/camera-rig";
import { FreeCameraController } from "../../src/lib/render/free-camera";
import { SegmentOccluder, type NearestHit } from "../../src/lib/render/segment-occluder";
import { getActiveTrackData, setActiveTrack, type BuiltTrackData, type RawTrackJson } from "../../src/lib/track-data";

let a = 20261230;
function random(): number {
  a = (a + 0x6d2b79f5) >>> 0;
  let t = a;
  t = Math.imul(t ^ (t >>> 15), t | 1);
  t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
}
const chance = (p: number) => random() < p;
const between = (lo: number, hi: number) => lo + (hi - lo) * random();
const oneOf = <T,>(list: readonly T[]) => list[Math.floor(random() * list.length)];

/** What the director keeps to itself */
interface Inside { centreS: Float64Array; curves: THREE.CatmullRomCurve3[]; active: boolean[]; sectorHalfM: number }
const stationsOf = (director: TracksideBroadcastDirector) => {
  const { centreS, curves, active } = director as unknown as Inside;
  return curves.map((curve, k) => ({
    s: centreS[k], films: active[k], points: curve.points.flatMap((p) => p.toArray()),
    on: [0, 0.13, 0.4, 0.55, 0.999, 1].flatMap((u) => curve.getPoint(u).toArray()),
  }));
};
const courseOf = (file: string, id: string): BuiltTrackData => {
  setActiveTrack(id, JSON.parse(readFileSync(file, "utf8")) as RawTrackJson);
  return getActiveTrackData();
};
const cleared = (director: TracksideBroadcastDirector, root: THREE.Object3D) => {
  let changed = 0;
  for (const n of director.occlusionSteps(root)) changed = n;
  return changed;
};

// ---- What stands in the way

type Part = { parent: number; matrix: number[]; triangles: number[]; twoSided: boolean; transparent: boolean; opacity: number; hidden: boolean; drifts: boolean };
const quad = (p: number[], q: number[], r: number[], s: number[]) => [...p, ...q, ...r, ...p, ...r, ...s];
const box = (x: number, y: number, z: number) => [
  ...quad([-x, 0, z], [x, 0, z], [x, y, z], [-x, y, z]), ...quad([x, 0, -z], [-x, 0, -z], [-x, y, -z], [x, y, -z]),
  ...quad([x, 0, z], [x, 0, -z], [x, y, -z], [x, y, z]), ...quad([-x, 0, -z], [-x, 0, z], [-x, y, z], [-x, y, -z]),
  ...quad([-x, y, z], [x, y, z], [x, y, -z], [-x, y, -z]),
];
const upward = (x: number, z: number) => quad([-x, 0, -z], [-x, 0, z], [x, 0, z], [x, 0, -z]);
const downward = (x: number, z: number) => quad([-x, 0, -z], [x, 0, -z], [x, 0, z], [-x, 0, z]);

/** Short, so that the file is too */
const short = (values: ArrayLike<number>, digits: number) => Array.from(values, (v) => Number(v.toFixed(digits)));

function scenery(track: BuiltTrackData, count: number): { parts: Part[]; root: THREE.Group } {
  const parts: Part[] = [];
  const root = new THREE.Group();
  const objects: THREE.Object3D[] = [];
  for (let i = 0; i < count; i++) {
    // Mostly about where a station looks
    const { centreS, sectorHalfM } = new TracksideBroadcastDirector(track) as unknown as Inside;
    const sample = track.getSampleAtDistance(chance(0.8) ? centreS[Math.floor(random() * centreS.length)] + between(-0.7, 0.7) * sectorHalfM : between(0, track.totalLengthM));
    const kind = oneOf(["wall", "wall", "wall", "box", "box", "bank", "bank", "roof", "net", "wood"] as const);
    const away = kind === "bank" ? between(5, 40) : between(5, 34);
    const side = oneOf([-1, 1]);
    const long = between(8, 70);
    const tall = oneOf([between(1, 4), between(4, 12), between(12, 40)]);
    const triangles = short(kind === "wall" ? quad([-long, -3, 0], [long, -3, 0], [long, tall, 0], [-long, tall, 0])
      : kind === "box" ? box(long / 2, tall, between(1, 8))
      : kind === "bank" ? upward(long, between(3, 20))
      : kind === "roof" ? downward(long, between(3, 20))
      : kind === "net" ? quad([-long, 0, 0], [long, 0, 0], [long, tall, 0], [-long, tall, 0])
      : Array.from({ length: 12 }, () => { const x = between(-long, long); const y = between(0, tall); return [x, y, 0, x + 6, y, between(-3, 3), x, y + 6, 0]; }).flat(), 2);
    const place = new THREE.Matrix4().compose(
      new THREE.Vector3(sample.position.x + sample.binormal.x * away * side, sample.position.y + (kind === "bank" || kind === "roof" ? between(4, 30) : -1), sample.position.z + sample.binormal.z * away * side),
      new THREE.Quaternion().setFromEuler(new THREE.Euler(chance(0.2) ? between(-0.6, 0.6) : 0, Math.atan2(sample.binormal.x, sample.binormal.z) + (chance(0.5) ? Math.PI : 0) + between(-0.1, 0.1), 0)),
      new THREE.Vector3(chance(0.1) ? -1 : 1, 1, oneOf([1, 1, 1.4])),
    );
    const parent = i > 0 && chance(0.15) ? Math.floor(random() * i) : -1;
    if (parent >= 0) place.premultiply(objects[parent].matrixWorld.clone().invert());
    place.fromArray(short(place.elements, 6));
    const geometry = new THREE.BufferGeometry();
    geometry.setAttribute("position", new THREE.Float32BufferAttribute(triangles, 3));
    const part: Part = {
      parent, matrix: place.toArray(), triangles, twoSided: kind === "wood" || chance(0.3),
      transparent: kind === "net" || chance(0.1), opacity: oneOf([0.05, 0.19, 0.2, 0.6, 1]), hidden: chance(0.06), drifts: chance(0.05),
    };
    if (part.drifts) geometry.setAttribute("_drift", new THREE.Float32BufferAttribute(new Float32Array(triangles.length / 3), 1));
    const mesh = new THREE.Mesh(geometry, new THREE.MeshBasicMaterial({ side: part.twoSided ? THREE.DoubleSide : THREE.FrontSide, transparent: part.transparent, opacity: part.opacity }));
    mesh.matrixAutoUpdate = false;
    mesh.matrix.copy(place);
    mesh.matrixWorldNeedsUpdate = true;
    mesh.visible = !part.hidden;
    (parent >= 0 ? objects[parent] : root).add(mesh);
    mesh.updateWorldMatrix(true, false);
    objects.push(mesh);
    parts.push(part);
  }
  return { parts, root };
}

/** Looks from about the road to about the road, and what the index says of them */
function looks(track: BuiltTrackData, root: THREE.Object3D, count: number) {
  const index = new SegmentOccluder();
  for (const _ of index.build(sightLineOccluders(root), (m) => m.visible && m.colorWrite && !(m.transparent && m.opacity < 0.2)));
  let about = 0;
  const near = () => {
    const p = track.getSampleAtDistance(about + between(-70, 70));
    const off = between(-45, 45);
    return new THREE.Vector3(p.position.x + p.binormal.x * off, p.position.y + between(-2, 20), p.position.z + p.binormal.z * off);
  };
  return Array.from({ length: count }, () => {
    about = between(0, track.totalLengthM);
    const from = near();
    const dir = chance(0.2) ? new THREE.Vector3(0, oneOf([-1, 1]), 0) : chance(0.1) ? new THREE.Vector3(oneOf([-1, 1]), 0, 0) : near().sub(from).normalize();
    const far = oneOf([between(5, 60), between(60, 400), between(60, 400), chance(0.2) ? -1 : 200]);
    const hit: NearestHit = { normal: new THREE.Vector3(), back: false, culled: false };
    const at = index.nearestHit(from, dir, far, hit);
    return { from: from.toArray(), dir: dir.toArray(), far, blocked: index.blocked(from, dir, far), hit: Number.isFinite(at) ? [at, ...hit.normal.toArray(), hit.culled ? 1 : 0] : null };
  });
}

/** A car round the lap, with pauses, long frames, jumps and other cameras in between */
function drive(track: BuiltTrackData, director: TracksideBroadcastDirector, frames: number) {
  let s = between(0, track.totalLengthM);
  let speed = between(5, 90);
  let kerb = false;
  const last = new THREE.Vector3();
  const out = [];
  for (let i = 0; i < frames; i++) {
    const dt = chance(0.03) ? 0 : chance(0.03) ? between(0.1, 0.5) : between(0.004, 0.04) * (chance(0.4) ? 4 : 1);
    if (chance(0.01)) s = between(0, track.totalLengthM);
    if (chance(0.02)) speed = between(0, 90);
    if (chance(0.06)) kerb = !kerb;
    s = (s + speed * dt + track.totalLengthM * (chance(0.01) ? 0.999 : 1)) % track.totalLengthM;
    const sample = track.getSampleAtDistance(s);
    const position = sample.position.clone().addScaledVector(sample.binormal, 4 * Math.sin(i / 30));
    const velocity = i > 0 && dt > 0 && last.distanceTo(position) < 60 ? position.clone().sub(last).divideScalar(dt) : sample.tangent.clone().multiplyScalar(speed);
    last.copy(position);
    const reset = chance(0.01);
    if (reset) director.reset();
    const seen = director.update(dt, position, s, velocity, kerb);
    out.push({ dt, s, kerb, reset, position: position.toArray(), velocity: velocity.toArray(), seen: [...seen.position.toArray(), ...seen.lookAt.toArray(), seen.fovDeg, seen.cameraIndex, seen.cut ? 1 : 0] });
  }
  return out;
}

function flight(steps: number) {
  const camera = new FreeCameraController();
  const position = new THREE.Vector3(between(-900, 900), between(-20, 60), between(-900, 900));
  const turn = new THREE.Quaternion().setFromEuler(new THREE.Euler(between(-0.3, 0.3), between(-3, 3), between(-0.3, 0.3)));
  if (chance(0.15)) turn.setFromEuler(new THREE.Euler(Math.PI / 2, 0, 0));
  let input = { forward: 0, right: 0, up: 0, fast: false, slow: false, lookYawRate: 0, lookPitchRate: 0 };
  return {
    car: [...position.toArray(), ...turn.toArray()],
    steps: Array.from({ length: steps }, () => {
      const look = chance(0.2) ? [between(-1, 1), between(-1, 1)] : null;
      const speed = chance(0.08) ? oneOf([0.3, 0.85, 1.18, 4]) : null;
      const wider = chance(0.08) ? oneOf([-30, -2, 2, 30]) : null;
      const reset = chance(0.03);
      if (chance(0.2)) input = { forward: oneOf([-1, 0, 0.4, 1]), right: oneOf([-1, 0, 0.7, 1]), up: oneOf([-1, 0, 1]), fast: chance(0.3), slow: chance(0.3), lookYawRate: oneOf([0, between(-2, 2)]), lookPitchRate: oneOf([0, between(-1.5, 1.5)]) };
      const dt = chance(0.05) ? 0 : chance(0.05) ? 0.3 : between(0.004, 0.05);
      if (reset) camera.reset();
      // As CameraRig does
      if (!camera.initialised) camera.spawnNear(position, turn);
      if (look) camera.lookDelta(look[0], look[1]);
      if (speed) camera.adjustSpeed(speed);
      if (wider) camera.adjustFov(wider);
      const lowest = chance(0.3) ? camera.position.y + between(-3, 1) : null;
      const seen = camera.update(dt, input, lowest ?? undefined);
      return { reset, look, speed, wider, dt, lowest, input: { ...input }, seen: [...seen.position.toArray(), ...seen.quaternion.toArray(), seen.fovDeg, camera.moveSpeedMs] };
    }),
  };
}

async function main() {
  if (process.env.MODEL) {
    const { GLTFLoader } = await import("three/examples/jsm/loaders/GLTFLoader.js");
    const { MeshoptDecoder } = await import("three/examples/jsm/libs/meshopt_decoder.module.js");
    const track = courseOf(process.env.CIRCUIT!, "own");
    const glb = readFileSync(process.env.MODEL);
    // Nobody looks at the pictures here
    const loader = new GLTFLoader();
    loader.setMeshoptDecoder(MeshoptDecoder);
    // No pictures in Node, and none are needed
    const all = loader as unknown as { pluginCallbacks: ((parser: unknown) => { name?: string })[] };
    all.pluginCallbacks = all.pluginCallbacks.filter((plugin) => {
      try {
        return !/texture/i.test(plugin({ json: {}, options: {} }).name ?? "");
      } catch {
        return true;
      }
    });
    loader.register((parser) => {
      (parser as unknown as { loadTexture: () => Promise<THREE.Texture> }).loadTexture = () => Promise.resolve(new THREE.Texture());
      return { name: "no-pictures" } as never;
    });
    const { scene } = await loader.parseAsync(glb.buffer.slice(glb.byteOffset, glb.byteOffset + glb.byteLength) as ArrayBuffer, "");
    scene.updateMatrixWorld(true);
    const director = new TracksideBroadcastDirector(track);
    const changed = cleared(director, scene);
    process.stdout.write(JSON.stringify({ own: { circuit: resolve(process.env.CIRCUIT!), model: resolve(process.env.MODEL), changed, stations: stationsOf(director) } }));
    return;
  }
  const files = { pad: "test-content/tracks/test_pad/track_data.json", hilly: "native/tests/hilly_track.json" };
  const circuits = Object.entries(files).map(([name, file]) => {
    const track = courseOf(file, name);
    const built = stationsOf(new TracksideBroadcastDirector(track));
    const scenes = [10, 60, 160, 360, 900].map((count) => {
      const { parts, root } = scenery(track, count);
      const director = new TracksideBroadcastDirector(track);
      const changed = cleared(director, root);
      return { parts, looks: looks(track, root, 150), changed, stations: stationsOf(director), drive: drive(track, director, 150) };
    });
    return { name, file, built, scenes };
  });
  process.stdout.write(JSON.stringify({ circuits, flights: Array.from({ length: 12 }, () => flight(80)) }));
}
void main();
