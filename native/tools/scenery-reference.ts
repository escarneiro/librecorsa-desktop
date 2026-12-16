/**
 * The shapes the web version gives two circuits without a model, for `tests/track_scenery_test.cpp` to compare the
 * native ones with. From the repository's root, after `tools/track-reference.ts` has made the hilly circuit:
 *
 *   npx tsx native/tools/scenery-reference.ts > native/tests/scenery_reference.inc
 *
 * The corners of every triangle are hashed in order (FNV-1a over 32-bit floats). Ours have materials where the web has
 * a colour at each corner, so those meshes are split by colour; and our pictures run from the top, so v is turned over.
 */
import { readFileSync } from "node:fs";
import * as THREE from "three";
import { buildCircuitScene } from "../../src/lib/scene-builder";
import { getActiveTrackData, setActiveTrack, type RawTrackJson } from "../../src/lib/track-data";

// Only the pictures need a browser, and they aren't compared: canvases here can't be drawn on
const canvas = () => ({ width: 1, height: 1, style: {}, getContext: () => null, addEventListener: () => {} });
Object.assign(globalThis, { document: { createElement: canvas, createElementNS: canvas } });

class Fnv {
  private hash = 0xcbf29ce484222325n;
  private readonly view = new DataView(new ArrayBuffer(4));
  add(value: number): void {
    this.view.setFloat32(0, value, true);
    for (let i = 0; i < 4; i++) this.hash = BigInt.asUintN(64, (this.hash ^ BigInt(this.view.getUint8(i))) * 0x100000001b3n);
  }
  toString(): string {
    return `0x${this.hash.toString(16)}ULL`;
  }
}

const num = (x: number) => (Number.isInteger(x) ? `${x}.0` : `${x}`);

/** A mesh's triangles, in one group for each colour; `names` are theirs, in the order they come along the lap */
function shapes(mesh: THREE.Mesh, names: string[], uvOf: (u: number, v: number) => [number, number]): string[] {
  const { position, normal, uv, color } = mesh.geometry.attributes;
  const material = mesh.material as THREE.MeshStandardMaterial;
  const groups = new Map<string, { hash: Fnv; corners: number; colour: number[] }>();
  for (const i of mesh.geometry.index!.array) {
    const colour = color ? [color.getX(i), color.getY(i), color.getZ(i)] : [1, 1, 1];
    const key = colour.join();
    const group = groups.get(key) ?? { hash: new Fnv(), corners: 0, colour };
    groups.set(key, group);
    group.corners++;
    for (const a of [position, normal]) for (let c = 0; c < 3; c++) group.hash.add(a.getComponent(i, c));
    for (const x of uv ? uvOf(uv.getX(i), uv.getY(i)) : [0, 0]) group.hash.add(x);
  }
  if (groups.size !== names.length) throw new Error(`${groups.size} colours for ${names.join()}`);
  return [...groups.values()].map((g, i) =>
    `    {"${names[i]}", ${g.corners}, ${g.hash}, {${g.colour.map(num).join(", ")}}, ${num(material.roughness)}, ${num(material.metalness)}, ${material.side === THREE.DoubleSide}},`);
}

function reference(name: string, id: string, file: string): string {
  setActiveTrack(id, JSON.parse(readFileSync(file, "utf8")) as RawTrackJson);
  const scene = buildCircuitScene(getActiveTrackData());
  const all = scene.sceneGroup.getObjectByName("FallbackProceduralGroup")!.children as THREE.Mesh[];
  if (all.length !== 6) throw new Error(`${all.length} meshes, not 6`);
  const [road, line, runoff, kerbs, grass, boards] = all;
  const down = (u: number, v: number): [number, number] => [u, -v];
  grass.updateMatrixWorld(true);
  const corner = (i: number) => new THREE.Vector3().fromBufferAttribute(grass.geometry.attributes.position, i).applyMatrix4(grass.matrixWorld);
  return `constexpr ShapeReference k${name}Shapes[] = {
${[
    ...shapes(road, ["Road"], down),
    ...shapes(line, ["Start line, light", "Start line, dark"], down),
    ...shapes(runoff, ["Run-off"], down),
    ...shapes(kerbs, ["Kerbs, red", "Kerbs, white"], down),
    ...shapes(boards, ["Boards"], (u, v) => [u, 1 - v]),
  ].join("\n")}
};
/// Two opposite corners
constexpr double k${name}Grass[] = {${[corner(0), corner(3)].flatMap((v) => v.toArray()).map(num).join(", ")}};
`;
}

console.log(`// Made by tools/scenery-reference.ts. Don't edit.

${reference("TestPad", "test_pad", "test-content/tracks/test_pad/track_data.json")}
${reference("Hilly", "hilly", "native/tests/hilly_track.json")}`);
