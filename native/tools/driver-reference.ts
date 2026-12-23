/**
 * What the web version's own driver code (src/lib/render/ported-driver.ts, on Three.js) makes of the drivers in cars'
 * models, for `tests/car_driver_test.cpp` to compare the native one with: where the suit's vertices and the helmet are
 * frame by frame, as the steering wheel turns, gears change and the car corners. From the repository's root:
 *
 *   npx tsx native/tools/driver-reference.ts > native/tests/car_driver_reference.json
 *
 * The drivers are made up, by chance from a fixed seed, and written into the reference. For a car of one's own (never
 * to be committed): `MODEL=car.glb npx tsx native/tools/driver-reference.ts > /tmp/own.json`, read by the test with
 * `LCD_DRIVER_REFERENCE=/tmp/own.json`.
 */
import { readFileSync } from "node:fs";
import * as THREE from "three";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { MeshoptDecoder } from "three/examples/jsm/libs/meshopt_decoder.module.js";
import { installPortedDriver, portedDriverExtras } from "../../src/lib/render/ported-driver";
import type { CarTelemetry } from "../../src/types/f1";

let seed = 20261223;
const random = () => {
  // mulberry32
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const within = (lo: number, hi: number) => lo + (hi - lo) * random();
const chance = (p: number) => random() < p;
const turn = (most: number) =>
  new THREE.Quaternion().setFromEuler(new THREE.Euler(within(-most, most), within(-most, most), within(-most, most))).toArray();
const place = (most: number) => [within(-most, most), within(-most, most), within(-most, most)];

type Json = Record<string, unknown>;

/** A made-up car with a driver, as scripts/cars/ac_driver.py writes one */
function madeUpCar(variant: number): Buffer {
  const chunks: Buffer[] = [];
  let size = 0;
  const bufferViews: Json[] = [];
  const accessors: Json[] = [];
  const add = (values: ArrayBufferView, componentType: number, type: string, count: number, more: Json = {}) => {
    const bytes = Buffer.from(values.buffer, values.byteOffset, values.byteLength);
    const pad = (4 - (size % 4)) % 4;
    chunks.push(Buffer.alloc(pad), bytes);
    bufferViews.push({ buffer: 0, byteOffset: size + pad, byteLength: bytes.length });
    size += pad + bytes.length;
    accessors.push({ bufferView: bufferViews.length - 1, componentType, count, type, ...more });
    return accessors.length - 1;
  };
  const floats = (values: number[], type: string, each: number) =>
    add(Float32Array.from(values), 5126, type, values.length / each, type === "VEC3" ? { min: [-9, -9, -9], max: [9, 9, 9] } : {});

  const nodes: Json[] = [];
  const node = (name: string, more: Json = {}, children: number[] = []) => {
    nodes.push({ name, ...more, ...(children.length ? { children } : {}) });
    return nodes.length - 1;
  };
  const bone = (name: string, children: number[] = []) =>
    // Now and then a matrix, which is taken apart when it is read
    chance(0.15)
      ? node(name, { matrix: new THREE.Matrix4().compose(new THREE.Vector3(...place(0.3)), new THREE.Quaternion(...turn(1)), new THREE.Vector3(1, 1, 1)).toArray() }, children)
      : node(name, { translation: place(0.3), rotation: turn(1), ...(chance(0.2) ? { scale: [within(0.8, 1.2), 1, within(0.8, 1.2)] } : {}) }, children);

  const meshes: Json[] = [];
  const mesh = (bones: number) => {
    const count = 6;
    const attributes: Json = {
      POSITION: floats(Array.from({ length: count * 3 }, () => within(-0.5, 0.5)), "VEC3", 3),
      NORMAL: floats(Array.from({ length: count }, () => [0, 1, 0]).flat(), "VEC3", 3),
    };
    if (bones) {
      const joints = Array.from({ length: count * 4 }, () => Math.floor(random() * bones));
      attributes.JOINTS_0 = variant % 2
        ? add(Uint16Array.from(joints), 5123, "VEC4", count)
        : add(Uint8Array.from(joints), 5121, "VEC4", count);
      const weights = Array.from({ length: count * 4 }, () => (chance(0.3) ? 0 : random()));
      // A vertex of no weight at all follows its first bone
      if (variant % 3 === 0) weights.splice(4, 4, 0, 0, 0, 0);
      // As bytes they add up to 255: Three.js rounds others to whole bytes again once it has evened them out
      const bytes = weights.map((_, i) => [100, 80, 60, 15][(i + (i >> 2)) % 4]);
      attributes.WEIGHTS_0 = variant % 4 === 3
        ? add(Uint8Array.from(bytes), 5121, "VEC4", count, { normalized: true })
        : floats(weights, "VEC4", 4);
    }
    meshes.push({ primitives: [{ attributes, indices: add(Uint32Array.from([0, 1, 2, 3, 4, 5]), 5125, "SCALAR", 6) }] });
    return meshes.length - 1;
  };

  const visor = node("DRV_VISOR", { mesh: mesh(0), translation: place(0.1) });
  const helmet = node("DRV_HELMET", { mesh: mesh(0), rotation: turn(0.4) }, [visor]);
  const face = node("DRV_FACE", { mesh: mesh(0) });
  const head = bone("DRV_RIG_HEAD", [helmet, face]);
  const neck = bone("DRV_RIG_Neck", [head]);
  const fingers = ["L", "R"].map((side) => bone(`DRV_RIG_Finger_${side}`));
  const hands = ["L", "R"].map((side, i) => bone(`DRV_RIG_HAND_${side}`, [fingers[i]]));
  const arms = ["L", "R"].map((side, i) => bone(`DRV_RIG_Arm_${side}`, [hands[i]]));
  const spine = bone("DRV_RIG_Spine", [neck, ...arms]);
  const skeleton = node("DRV_DRIVER", { translation: place(0.5), rotation: turn(0.3), scale: [0.875, 0.875, 0.875] }, [spine]);
  const bones = [spine, neck, head, ...arms, ...hands, ...fingers];
  const skins = [bones, [...hands, ...fingers].reverse()].map((joints, i) => ({
    joints,
    ...(variant === 5 && i === 1
      ? {}
      : {
          inverseBindMatrices: floats(
            joints.flatMap(() => new THREE.Matrix4().compose(new THREE.Vector3(...place(0.5)), new THREE.Quaternion(...turn(2)), new THREE.Vector3(1, 1, 1)).toArray()),
            "MAT4", 16),
        }),
  }));
  // Where the node of a mesh with bones is doesn't matter
  const suit = node("DRV_SUIT", { mesh: mesh(bones.length), skin: 0, translation: place(3), rotation: turn(2) });
  const gloves = node("DRV_GLOVES", { mesh: mesh(4), skin: 1, translation: place(3) });
  const simple = node("DRV_LOD", { mesh: mesh(0) }, [node("DRV_LOD_1", { mesh: mesh(0) })]);

  // Turns a little, key by key, from how the node is; or what is to be added to it
  const clip = (name: string, moved: number[], end: number, added: boolean, more: boolean) => {
    const samplers: Json[] = [];
    const channels: Json[] = [];
    for (const n of moved) {
      // The head's always goes on between the middle and either end: see the frames below
      const keys = n === head ? 5 : 1 + Math.floor(random() * 7);
      const times = Array.from({ length: keys }, (_, i) => (n === head ? i / 4 : random())).sort((a, b) => a - b).map((t) => t * end);
      if (n === moved[0]) times[keys - 1] = end;
      const input = floats(times, "SCALAR", 1);
      (accessors[input] as Json).min = [times[0]];
      (accessors[input] as Json).max = [times[keys - 1]];
      const paths = more ? ["rotation", "translation", ...(chance(0.3) ? ["scale"] : [])] : ["rotation"];
      for (const path of paths) {
        const values = times.flatMap(() => {
          if (path === "rotation") {
            const q = new THREE.Quaternion(...turn(added ? 0.8 : chance(0.3) ? 0.02 : 1.5));
            // The same turn the other way round now and then
            return q.toArray().map((v, _, all) => (all[3] > 0.97 && variant % 2 ? -v : v));
          }
          return path === "translation" ? place(added ? 0.05 : 0.3) : added ? place(0.1) : [within(0.8, 1.2), 1, 1];
        });
        samplers.push({
          input,
          output: floats(values, path === "rotation" ? "VEC4" : "VEC3", path === "rotation" ? 4 : 3),
          ...(n !== head && chance(0.2) ? { interpolation: "STEP" } : chance(0.5) ? { interpolation: "LINEAR" } : {}),
        });
        channels.push({ sampler: samplers.length - 1, target: { node: n, path } });
      }
    }
    return { name, samplers, channels };
  };
  const mirror = node("MIRROR", { translation: place(1) });
  const withHead = variant % 2 === 0;
  const animations = [
    { ...clip("ext_wiper", [mirror], 5, false, true) },
    // The clip's own end may come before 1; and it moves something outside the driver, for longer in one of them
    clip("steer", [...arms, ...hands, ...(withHead ? [neck, head] : []), mirror], variant % 3 ? 1 : 0.83, false, variant % 4 === 1),
    ...(variant === 4 ? [] : [clip("shift_up", [hands[1], fingers[1]], within(0.3, 1.4), true, variant === 6)]),
    ...(variant === 7 ? [] : [clip("shift_dw", [fingers[0], hands[1]], within(0.3, 1.4), true, false)]),
  ];
  const extras: Json = {
    model: "made up",
    steer: variant === 8 ? null : { clip: "steer", lockDeg: 200, clipLockDeg: within(150, 500), frames: 100 },
    shift: variant === 9 ? null : { blendMs: 50, positiveMs: variant === 2 ? 0 : 90, staticMs: 60, negativeMs: 120, invertHands: false },
    hide: variant % 3 === 1 ? ["DRV_HELMET", "DRV_NONE"] : ["DRV_FACE", "DRV_HELMET"],
    head: variant === 3 || variant === 9
      ? null
      : { node: "DRV_RIG_HEAD", filter: variant === 1 ? 0 : 0.1, maxG: variant === 1 ? 0 : 1.7, rollDeg: -8, pitchDeg: 11, yawDeg: 15 },
    lod: variant === 6 ? null : { node: "DRV_LOD", model: "simple", draws: 1 },
  };
  const driver = node("DRIVER", { translation: place(1), rotation: turn(0.2), extras }, [skeleton, gloves, suit, simple]);
  const car = node("CAR", {}, [driver, mirror]);
  const binary = Buffer.concat(chunks);
  let text = Buffer.from(JSON.stringify({
    asset: { version: "2.0" }, scene: 0, scenes: [{ nodes: [car] }], nodes, meshes, skins, animations, bufferViews, accessors,
    buffers: [{ byteLength: binary.length }],
  }));
  text = Buffer.concat([text, Buffer.alloc((4 - (text.length % 4)) % 4, 0x20)]);
  const bin = Buffer.concat([binary, Buffer.alloc((4 - (binary.length % 4)) % 4)]);
  const words = (...values: number[]) => {
    const out = Buffer.alloc(values.length * 4);
    values.forEach((v, i) => out.writeUInt32LE(v, i * 4));
    return out;
  };
  return Buffer.concat([words(0x46546c67, 2, 28 + text.length + bin.length), words(text.length, 0x4e4f534a), text, words(bin.length, 0x004e4942), bin]);
}

const round = (v: number) => Number(v.toFixed(7));

async function referenceOf(file: Buffer, frames: number, most: number): Promise<Json> {
  const loader = new GLTFLoader();
  loader.setMeshoptDecoder(MeshoptDecoder);
  // Node has no pictures
  loader.register(() => ({ name: "reference", loadTexture: () => Promise.resolve(new THREE.Texture()) }) as never);
  const gltf = await loader.parseAsync(file.buffer.slice(file.byteOffset, file.byteOffset + file.byteLength) as ArrayBuffer, "");
  const node = gltf.scene.getObjectByName("DRIVER")!;
  const extras = portedDriverExtras(node)!;
  const driver = installPortedDriver(node, gltf.animations, { opponent: false })!;
  const nodeOf = (o: THREE.Object3D): number => gltf.parser.associations.get(o as never)?.nodes ?? nodeOf(o.parent!);
  const hidden = new Set<THREE.Object3D>();
  for (const name of extras.hide) node.getObjectByName(name)?.traverse((o) => hidden.add(o));
  const numbers = (list: readonly THREE.Object3D[]) => [...new Set(list.map(nodeOf))].sort((a, b) => a - b);

  const skinned = driver.fullDetail.filter((o) => (o as THREE.SkinnedMesh).isSkinnedMesh) as THREE.SkinnedMesh[];
  const rigid = driver.fullDetail.filter((o) => !(o as THREE.SkinnedMesh).isSkinnedMesh);
  const lock = extras.steer?.clipLockDeg ?? 300;
  let gear = 1;
  const out: Json[] = [];
  for (let i = 0; i < frames; i++) {
    const rimDeg = round(within(-1, 1) * lock * (chance(0.1) ? 1.3 : 0.99));
    const seconds = chance(0.1) ? value([-0.5, 0, 0.7]) : round(within(0.004, 0.05));
    if (chance(0.25)) gear += chance(0.5) ? 1 : -1;
    const movement = i === 0 || chance(0.08) ? null : { gear, lateralG: round(within(-3, 3)), longitudinalG: round(within(-3, 3)) };
    // Three.js leaves a value alone that is as it was in the last frame, though the web's code has put the head back
    // to its rest: with the wheel held still its head falls to there. Not copied: a look straight ahead in between
    // makes the web's code set it each time
    driver.update(0, null, 0);
    driver.update(rimDeg, movement as CarTelemetry | null, seconds);
    gltf.scene.updateMatrixWorld(true);
    out.push({
      rimDeg, seconds, movement,
      vertices: skinned.map((m) => {
        const count = m.geometry.attributes.position.count;
        const step = Math.max(1, Math.floor(count / most));
        const all: number[] = [];
        for (let v = 0; v < count; v += step) {
          const at = m.getVertexPosition(v, new THREE.Vector3()).applyMatrix4(m.matrixWorld);
          all.push(...at.toArray().map(round));
        }
        return { node: nodeOf(m), step, all };
      }),
      rigid: rigid.map((m) => ({ node: nodeOf(m), at: m.matrixWorld.toArray().map(round) })),
    });
  }
  const { fullDetail } = driver;
  const lod = extras.lod ? node.getObjectByName(extras.lod.node) : undefined;
  return {
    head: numbers(fullDetail.filter((m) => hidden.has(m))), body: numbers(fullDetail.filter((m) => !hidden.has(m))),
    distant: lod ? nodeOf(lod) : -1, frames: out,
  };
}
const value = <T,>(of: T[]): T => of[Math.floor(random() * of.length)];

async function main(): Promise<void> {
  const own = process.env.MODEL;
  const cars: Json[] = [];
  if (own) {
    cars.push({ file: own, ...(await referenceOf(readFileSync(own), 60, 40)) });
  } else {
    for (let variant = 0; variant < 12; variant++) {
      const glb = madeUpCar(variant);
      cars.push({ glb: glb.toString("base64"), ...(await referenceOf(glb, 30, 6)) });
    }
  }
  process.stdout.write(`${JSON.stringify({ cars })}\n`);
}
void main();
