/**
 * What the web's `fitVisualRoad` (src/lib/render/fit-visual-road.ts) makes of a circuit's drawn road, for
 * tests/visual_road_test.cpp: the model loaded by Three.js's GLTFLoader as the game loads a circuit, its ground fitted
 * (`TrackColliderQuery.fromTrackRoot` with `conformSurfaces`, as `trackColliders` builds it), then the drawn road laid
 * on it. For each drawn mesh (`Track_Model`'s, the first object of each geometry): its name, vertex count and a hash of
 * its positions' float32 bytes, and whether it lies on the ground.
 *
 * The cases are the Test Pad's made-up model (tools/pad-model.ts): with its road material, without any, and with its
 * paint lines kept as built (`keepShape`, which lays the rest on the ground under the kerbs). Two more hang small made-up
 * pieces under it (`pieces`): flat road with walls, steps, decks and parts out where no ground is, for which of them lie
 * on the ground.
 *
 * From the repository's root:
 *   npx tsx native/tools/visual-road-reference.ts > native/tests/visual_road_reference.json
 * For a circuit of one's own (never commit what comes of a mod), with the autopilot's edges on its ground too (the
 * private `autopilotEdges` of F12026CarSim, as a Scirocco reads them), which the made-up pad can't give on banked road:
 *   CIRCUIT=path/to/track_data.json MODEL=path/to.glb npx tsx native/tools/visual-road-reference.ts > that.json
 * COLLIDERS=1 lays it on the ground the game does (`trackColliders`, with the pit road's ground) in place of the model's own
 */
import * as THREE from "three";
import { readFileSync } from "node:fs";
import { resolve } from "node:path";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { MeshoptDecoder } from "three/examples/jsm/libs/meshopt_decoder.module.js";
import { TrackColliderQuery } from "../../src/lib/sim/f12026-car/TrackColliderQuery";
import { fitVisualRoad } from "../../src/lib/render/fit-visual-road";
import { trackColliders } from "../../src/lib/sim/track-colliders";
import { getActiveSurfaceTable, getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";
import { F12026CarSim } from "../../src/lib/sim/f12026-car/F12026CarSim";
import { VW_SCIROCCO_SIM_PROFILE } from "../../src/lib/sim/road/VwSciroccoSim";

/** FNV-1a over the float32 values' bytes */
function hashOf(values: Float32Array): number {
  const bytes = new Uint8Array(values.buffer, values.byteOffset, values.byteLength);
  let h = 0x811c9dc5;
  for (const b of bytes) h = Math.imul(h ^ b, 0x01000193) >>> 0;
  return h;
}

/** The positions as Three.js reads them (`getX`…: quantized ones scaled back, padding skipped), as 32-bit numbers */
function positionsOf(geometry: THREE.BufferGeometry): Float32Array {
  const p = geometry.getAttribute("position");
  const out = new Float32Array(p.count * 3);
  for (let i = 0; i < p.count; i++) out.set([p.getX(i), p.getY(i), p.getZ(i)], i * 3);
  return out;
}

async function load(glb: Buffer): Promise<THREE.Group> {
  const loader = new GLTFLoader();
  loader.setMeshoptDecoder(MeshoptDecoder);
  // No pictures in Node, and the fit needs none: the texture extensions are left out and every texture is a blank one
  const callbacks = (loader as unknown as { pluginCallbacks: ((parser: unknown) => { name?: string })[] }).pluginCallbacks;
  const named = (cb: (parser: unknown) => { name?: string }) => {
    try {
      return cb({ json: {}, options: {} }).name ?? "";
    } catch {
      return "";
    }
  };
  (loader as unknown as { pluginCallbacks: unknown[] }).pluginCallbacks = callbacks.filter((cb) => !/texture/i.test(named(cb)));
  loader.register((parser) => {
    (parser as unknown as { loadTexture: () => Promise<THREE.Texture> }).loadTexture = () => Promise.resolve(new THREE.Texture());
    return { name: "no-pictures" } as never;
  });
  const root = (await loader.parseAsync(glb.buffer.slice(glb.byteOffset, glb.byteOffset + glb.byteLength) as ArrayBuffer, "")).scene;
  root.name = "CircuitTrack";
  root.updateMatrixWorld(true);
  return root;
}

/** The autopilot's edges on a ground, every value as the sim keeps it */
function edgesOn(ground: TrackColliderQuery) {
  const sim = new F12026CarSim(getActiveTrackData(), null, VW_SCIROCCO_SIM_PROFILE);
  (sim as unknown as { collider: TrackColliderQuery }).collider = ground;
  const e = (sim as unknown as { autopilotEdges(): { neg: Float32Array; pos: Float32Array; negOut: Float32Array; posOut: Float32Array } }).autopilotEdges();
  const list = (a: Float32Array) => Array.from(a);
  const t = getActiveTrackData();
  let bank = 0;
  for (let s = 0; s < t.totalLengthM; s += 5) bank = Math.max(bank, Math.abs(t.getSampleAtDistance(s).binormal.y));
  console.error(`edges: ${e.neg.length} pieces, the road's binormal up to ${bank.toFixed(3)} out of level`);
  return { left: list(e.neg), right: list(e.pos), leftKerb: list(e.negOut), rightKerb: list(e.posOut) };
}

type Piece = { name: string; material: string; positions: number[]; indices: number[] };

/** Flat strips on and beside the Test Pad's road, each with some of: an upright face, a deck, vertices off all ground */
function madeUpPieces(count: number): Piece[] {
  let seed = 7;
  const random = () => {
    seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0;
    return seed / 2 ** 32;
  };
  const track = getActiveTrackData();
  const pieces: Piece[] = [];
  for (let n = 0; n < count; n++) {
    const positions: number[] = [];
    const indices: number[] = [];
    const start = 20 + random() * 1700;
    const side = (random() * 2 - 1) * 5;
    // Off the ground, 5 km up the road's right: no collider there
    const put = (s: number, off: number, up: number, away = false) => {
      const q = track.getSampleAtDistance(s);
      const l = Math.hypot(q.binormal.x, q.binormal.z) || 1;
      const o = off + (away ? 5000 : 0);
      for (const v of [q.position.x + (q.binormal.x / l) * o, q.position.y + up, q.position.z + (q.binormal.z / l) * o])
        positions.push(Math.round(v * 256) / 256);
      return positions.length / 3 - 1;
    };
    const quad = (a: number, b: number, c: number, d: number) => indices.push(a, b, c, a, c, d);
    const long = 4 + Math.floor(random() * 24);
    const lost = random() < 0.4 ? Math.floor(random() * (long + 1)) : 0;
    const high = 0.02 + random() * 0.05;
    for (let k = 0; k < long; k++) {
      const away = k >= long - lost;
      const [a, b] = [put(start + k, side, high, away), put(start + k, side + 1, high, away)];
      // No face from the ground to the far part
      if (k > 0 && k !== long - lost) quad(a - 2, a - 1, b, a);
    }
    const what = random();
    if (what < 0.45) {
      // An upright face, from a step to a wall, on the road, over it or away from it; some lean
      const tall = random() < 0.5 ? random() * 0.2 : random() * 4;
      const [from, away, lean] = [random() < 0.6 ? 0 : random() * 0.5, random() < 0.25, random() < 0.5 ? 0 : random() * tall * 3];
      quad(put(start, side, from, away), put(start + 1, side, from, away), put(start + 1, side + lean, from + tall, away), put(start, side + lean, from + tall, away));
    } else if (what < 0.75) {
      // A flat face, one end of it often lower
      const [up, down, away] = [random() * 4, random() * 4, random() < 0.25];
      const far = random() < 0.5 ? up : down;
      quad(put(start, side, up, away), put(start + 9, side, far, away), put(start + 9, side + 4, far, away), put(start, side + 4, up, away));
    }
    pieces.push({ name: `Piece_${n}`, material: random() < 0.5 ? "asph" : "plain", positions, indices });
  }
  return pieces;
}

async function run(glb: Buffer, roadMaterials: string[], keepShape?: string, withEdges = false, colliders = false, pieces: Piece[] = []) {
  const root = await load(glb);
  for (const { name, material, positions, indices } of pieces) {
    const geometry = new THREE.BufferGeometry();
    geometry.setAttribute("position", new THREE.BufferAttribute(Float32Array.from(positions), 3));
    geometry.setIndex(indices);
    const mesh = new THREE.Mesh(geometry, new THREE.MeshStandardMaterial({ name: material }));
    mesh.name = name;
    root.getObjectByName("Track_Model")!.add(mesh);
  }
  root.updateMatrixWorld(true);
  if (keepShape) root.getObjectByName(keepShape)!.userData.keepShape = true;
  // With `colliders`, the ground the game fits the road on: `trackColliders`', with the pit road's ground in it
  const ground = colliders ? trackColliders(root).ground! : TrackColliderQuery.fromTrackRoot(root, getActiveSurfaceTable(), { conformSurfaces: true });
  const drawn = (): Map<THREE.BufferGeometry, { name: string; before: Float32Array }> => {
    const out = new Map<THREE.BufferGeometry, { name: string; before: Float32Array }>();
    root.traverse((o) => {
      if (o.name !== "Track_Model") return;
      o.traverse((m) => {
        if (m instanceof THREE.Mesh && !out.has(m.geometry)) {
          out.set(m.geometry, { name: m.name, before: positionsOf(m.geometry) });
        }
      });
    });
    return out;
  };
  const meshes = drawn();
  const edges = withEdges ? edgesOn(ground) : undefined;
  fitVisualRoad(root, ground, roadMaterials);
  // What lies on the ground, and so throws no shadow
  const lying = new Set<THREE.BufferGeometry>();
  root.traverse((o) => {
    if (o instanceof THREE.Mesh && o.userData.onGround === true) lying.add(o.geometry);
  });
  let moved = 0;
  const out = [...meshes].map(([geometry, { name, before }]) => {
    const after = positionsOf(geometry);
    for (let i = 0; i < after.length; i++) if (after[i] !== before[i]) moved++;
    return { name, count: after.length / 3, hash: hashOf(after), onGround: lying.has(geometry) };
  });
  console.error(`${meshes.size} drawn meshes, ${moved} values moved`);
  console.error(`${out.filter((m) => m.onGround).length} of ${out.length} lie on the ground`);
  return { roadMaterials, ...(pieces.length ? { pieces: true } : {}), ...(keepShape ? { keepShape } : {}), meshes: out, ...(edges ? { edges } : {}) };
}

const quiet = console.warn;
console.warn = (...args: unknown[]) => {
  if (typeof args[0] === "string" && args[0].includes("Ignoring primitive type .extras")) return;
  quiet(...args);
};

void (async () => {
  if (process.env.MODEL) {
    const circuit = resolve(process.env.CIRCUIT ?? "");
    const raw = JSON.parse(readFileSync(circuit, "utf8")) as RawTrackJson & { metadata: { mesh?: { roadMaterials?: string[] } } };
    setActiveTrack("own", raw);
    const file = resolve(process.env.MODEL);
    const colliders = !!process.env.COLLIDERS;
    const result = await run(readFileSync(file), raw.metadata.mesh?.roadMaterials ?? [], undefined, true, colliders);
    process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/visual-road-reference.ts", cases: [{ circuit, file, ...(colliders ? { colliders } : {}), ...result }] })}\n`);
    return;
  }
  setActiveTrack("test_pad", JSON.parse(readFileSync("test-content/tracks/test_pad/track_data.json", "utf8")) as RawTrackJson);
  const glb = readFileSync("native/tests/pad_model.glb");
  const pieces = madeUpPieces(160);
  const cases = [
    await run(glb, ["asph"]),
    await run(glb, []),
    await run(glb, ["asph"], "Road_Lines"),
    await run(glb, ["asph"], undefined, false, false, pieces),
    await run(glb, ["asph"], "Road_Lines", false, false, pieces),
  ];
  // The pieces each on one line
  const lines = pieces.map((p) => `  ${JSON.stringify(p)}`).join(",\n");
  const text = JSON.stringify({ madeBy: "native/tools/visual-road-reference.ts", cases }, null, 1);
  process.stdout.write(`${text.replace(/\n}$/, "")},\n "pieces": [\n${lines}\n ]\n}\n`);
})();
