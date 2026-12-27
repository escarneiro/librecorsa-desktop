/**
 * What the web version's loader (Three.js) makes of the Bonneville, for `tests/model_test.cpp` to compare the native
 * loader with. From the repository's root:
 *
 *   npx tsx native/tools/model-reference.ts > native/tests/model_reference.inc
 *
 * Numbers of meshes are hashed (FNV-1a over 32-bit floats and integers), so one wrong bit changes the fingerprint.
 * Normals are summed instead: the decoder's WebAssembly build rounds 1 in 200 of them one step differently.
 */
import { readFileSync } from "node:fs";
import sharp from "sharp";
import * as THREE from "three";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { bodyFloorClearance } from "../../src/lib/render/body-floor";
import { MeshoptDecoder } from "three/examples/jsm/libs/meshopt_decoder.module.js";

const FILE = "test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/bonneville-58.glb";

function fnv(bytes: Uint8Array): string {
  let hash = 0xcbf29ce484222325n;
  for (const b of bytes) hash = BigInt.asUintN(64, (hash ^ BigInt(b)) * 0x100000001b3n);
  return `0x${hash.toString(16)}ULL`;
}

/** Sums of x, y and z, plain and then with weights that tell the order */
function normalSums(a: THREE.BufferAttribute | THREE.InterleavedBufferAttribute): number[] {
  const sums = [0, 0, 0, 0, 0, 0];
  for (let i = 0; i < a.count; i++)
    for (let c = 0; c < 3; c++) {
      const value = Math.fround(a.getComponent(i, c));
      sums[c] += value;
      sums[3 + c] += (value * ((i * 7) % 13)) / 12;
    }
  return sums;
}

/** An attribute as the shader gets it: normalized integers as fractions */
function attributeHash(a: THREE.BufferAttribute | THREE.InterleavedBufferAttribute): string {
  const out = new Float32Array(a.count * a.itemSize);
  for (let i = 0; i < a.count; i++) for (let c = 0; c < a.itemSize; c++) out[i * a.itemSize + c] = a.getComponent(i, c);
  return fnv(new Uint8Array(out.buffer));
}

async function main(): Promise<void> {
  const file = readFileSync(FILE);
  const loader = new GLTFLoader();
  loader.setMeshoptDecoder(MeshoptDecoder);
  // Node has no pictures: a texture only remembers which one it is
  loader.register(() => ({
    name: "reference",
    loadTexture: (index: number) => Promise.resolve(Object.assign(new THREE.Texture(), { userData: { index } })),
  }) as never);
  const gltf = await loader.parseAsync(file.buffer.slice(file.byteOffset, file.byteOffset + file.byteLength) as ArrayBuffer, "");
  const { parser } = gltf;
  const json = parser.json as { [list: string]: { name: string; bufferView?: number; mimeType?: string }[] };
  gltf.scene.updateMatrixWorld(true);

  const lines: string[] = ["// Made by tools/model-reference.ts. Don't edit.", ""];
  const text = (s: string) => JSON.stringify(s);
  const num = (n: number) => (Number.isInteger(n) ? `${n}.0` : `${n}`);
  const list = (n: readonly number[]) => `{${n.map(num).join(", ")}}`;

  lines.push("constexpr PartReference kParts[] = {");
  for (let m = 0; m < json.meshes.length; m++) {
    const object = (await parser.getDependency("mesh", m)) as THREE.Object3D;
    const parts = (object as THREE.Mesh).isMesh ? [object] : object.children;
    for (const [p, part] of (parts as THREE.Mesh[]).entries()) {
      const { position, normal, uv } = part.geometry.attributes;
      const index = Uint32Array.from(part.geometry.index!.array);
      const hashes = [attributeHash(position), attributeHash(uv), fnv(new Uint8Array(index.buffer))];
      lines.push(`    {${m}, ${p}, ${position.count}, ${index.length}, ${hashes.join(", ")}, ${list(normalSums(normal))}},`);
    }
  }
  lines.push("};", "", "constexpr NodeReference kNodes[] = {");
  for (let n = 0; n < json.nodes.length; n++) {
    // The scene's own copy, as its ancestors place it
    let found: THREE.Object3D | null = null;
    gltf.scene.traverse((o) => { if (!found && parser.associations.get(o as never)?.nodes === n) found = o; });
    lines.push(`    {${text(json.nodes[n].name)}, ${list((found as THREE.Object3D | null)!.matrixWorld.elements)}},`);
  }
  lines.push("};", "", "constexpr MaterialReference kMaterials[] = {");
  for (let i = 0; i < json.materials.length; i++) {
    const m = (await parser.getDependency("material", i)) as THREE.MeshPhysicalMaterial;
    const texture = (t: THREE.Texture | null) => (t ? (t.userData.index as number) : -1);
    const { specularIntensity = 1, specularColor = new THREE.Color(1, 1, 1), clearcoat = 0, clearcoatRoughness = 0 } = m;
    lines.push(`    {${text(json.materials[i].name)}, ${list([...m.color.toArray(), m.opacity])}, ${num(m.metalness)}, ${num(m.roughness)}, ` +
      `${num(specularIntensity)}, ${list(specularColor.toArray())}, ${num(clearcoat)}, ${num(clearcoatRoughness)}, ` +
      `${num(m.alphaTest)}, ${m.transparent}, ${m.side === THREE.DoubleSide}, ${texture(m.map)}, ${texture(m.normalMap)}},`);
  }
  lines.push("};", "", "// Pixels of PNG files are exact. JPEG decoders may differ a little, so only averages are compared for those.", "constexpr ImageReference kImages[] = {");
  for (const image of json.images) {
    const view = (await parser.getDependency("bufferView", image.bufferView!)) as ArrayBuffer;
    const { data, info } = await sharp(Buffer.from(view)).toColourspace("srgb").ensureAlpha().raw().toBuffer({ resolveWithObject: true });
    const sums = [0, 0, 0, 0];
    for (let i = 0; i < data.length; i++) sums[i % 4] += data[i];
    const exact = image.mimeType === "image/png";
    lines.push(`    {${info.width}, ${info.height}, ${list(sums.map((s) => s / (data.length / 4)))}, ${exact ? fnv(data) : "0"}},`);
  }
  lines.push("};");

  // Where the car's physics have their floor, the Bonneville's first, and how far the model's is above it
  const body = gltf.scene.getObjectByName("BODY")!;
  const toCar = new THREE.Matrix4();
  lines.push("", "constexpr FloorReference kFloors[] = {");
  for (const y of [0.562109 - 0.39, 0, 0.3]) {
    const gap = bodyFloorClearance(body, toCar, 1.5494, -1.5494, { frontAxleZ: 1, rearAxleZ: -1, frontY: y, rearY: y });
    lines.push(`    {${num(y)}, ${num(gap!)}},`);
  }
  lines.push("};");

  // Made-up bodies of a few big triangles, more and less level, the axles at 1 and -1
  let state = 4711;
  const random = () => ((state = (Math.imul(state, 48271) >>> 0) % 2147483647) / 2147483647);
  lines.push("", "constexpr ShapeReference kShapes[] = {");
  for (let i = 0; i < 64; i++) {
    const places = Array.from({ length: 5 * 9 }, (_, k) => Math.fround(k % 3 === 1 ? random() * (i % 3) * 0.25 : (random() - 0.5) * (0.4 + (i % 4))));
    // The last are one triangle about as steep as still counts
    if (i >= 60) {
      const level = [0.89, 0.899, 0.901, 0.91][i - 60];
      const rise = Math.sqrt(1 / level ** 2 - 1);
      places.fill(0).splice(0, 9, ...[0, 0, 0, 0, 0, 0.8, 0.8, 0.8 * rise, 0].map(Math.fround));
    }
    const mesh = new THREE.Mesh(new THREE.BufferGeometry().setAttribute("position", new THREE.BufferAttribute(new Float32Array(places), 3)));
    const gap = bodyFloorClearance(mesh, toCar, 1, -1, { frontAxleZ: 1, rearAxleZ: -1, frontY: 0, rearY: 0 });
    // Over a floor that rises forwards, as between the pickups of a map of ride heights
    const raked = bodyFloorClearance(mesh, toCar, 1, -1, { frontAxleZ: 1, rearAxleZ: -1, frontY: 0.11, rearY: 0.03 });
    lines.push(`    {{${places.map((n) => `${num(n)}F`).join(", ")}}, ${[gap, raked].map((g) => (g === null ? "kNoGap" : num(g))).join(", ")}},`);
  }
  lines.push("};");
  console.log(lines.join("\n"));
}

void main();
