/**
 * What the web version's own headlights (src/lib/render/car-headlights.ts, on Three.js) make of made-up cars, for
 * `tests/headlamps_test.cpp` to compare the native ones with: where the beams start and what they are aimed at, the
 * glare of the lamps for somebody looking at the car, the light of their glass, and the dark covers made clear. And the
 * what a wet road shows of the lamps, the dipped beam's shape, the lamp's light on a place (Three.js's spot light), and the button's and the flash's timing.
 *
 * Run on upstream's code, from the root of a checkout of its main with this file in its `native/tools/`:
 *
 *   npx tsx native/tools/headlamps-reference.ts > native/tests/headlamps_reference.json
 *
 * The cars have no lamps in the ways that the port treats otherwise on purpose: none listed as a headlamp but standing
 * in the cabin or shining for another reason, and no listed colour under full strength.
 */
import * as THREE from "three";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { registerModCars, type CarDefinition } from "../../src/lib/cars/car-registry";
import { FlashTimer, HeadlightButton } from "../../src/lib/input/headlight-button";
import { parseCarExtFx } from "../../src/lib/render/car-ext-fx";
import { CarExtLights } from "../../src/lib/render/car-ext-lights";
import { CarHeadlights, shouldHeadlightsBeOn } from "../../src/lib/render/car-headlights";
import type { WetLamp } from "../../src/lib/render/wet-road-lamps";
import { lowBeam } from "../../src/lib/render/headlight-profile";

let seed = 20261225;
const random = () => {
  // mulberry32
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const within = (lo: number, hi: number) => lo + (hi - lo) * random();
const chance = (p: number) => random() < p;
const oneOf = <T,>(of: readonly T[]): T => of[Math.floor(random() * of.length)];
const round = (v: number, digits = 6) => Number(v.toFixed(digits));

type Json = Record<string, unknown>;
type Three = [number, number, number];

const CLASSES = ["f1", "gt3", "hypercar", "proto", "stock", "classic", "road", "fs"] as const;
const NODES = [
  "HEAD_LIGHT_L", "FrontLight", "Lamp_Front", "HL_Glass", "light_front_2", "Farol", "Scheinwerfer_L", "lights", "light_004",
  "my_light", "GLASS", "Door", "Roof", "interactive_lights_x", "tail_light", "Rear_Light", "brake_light", "Reverse_Light", "Reflector", "Bumper",
  "Lens", "Light_Cover", "Windshield", "Visor", "Side_Glass", "CAR_BODY", "Dash_Light", "Wheel_Light", "Indicator_Light", "Caliper",
];
const MATERIALS = ["light_020", "GT_Lights", "paint", "carbon", "glass_dark", "lens", "dash light", "headlight", "tail_light", "LAMP_REAR", "cover", ""];
const FRONT = ["LOW_L", "LOW_R", "HIGH_L", "HIGH_R", "BOTH_FRONT"];
const REAR = ["TAIL_L", "TAIL_R", "STOP_L", "STOP_R", "BOTH_REAR"];

function madeUpCar(variant: number): { glb: Buffer; extFx: unknown } {
  const chunks: Buffer[] = [];
  let size = 0;
  const bufferViews: Json[] = [];
  const accessors: Json[] = [];
  const floats = (values: number[]) => {
    const bytes = Buffer.from(Float32Array.from(values).buffer);
    chunks.push(bytes);
    bufferViews.push({ buffer: 0, byteOffset: size, byteLength: bytes.length });
    size += bytes.length;
    const columns = [0, 1, 2].map((i) => values.filter((_v, at) => at % 3 === i).map(Math.fround));
    accessors.push({
      bufferView: bufferViews.length - 1, componentType: 5126, count: values.length / 3, type: "VEC3",
      min: columns.map((c) => Math.min(...c)), max: columns.map((c) => Math.max(...c)),
    });
    return accessors.length - 1;
  };
  const materials: Json[] = [];
  const material = (name: string, dark = false) => {
    materials.push({
      ...(name ? { name } : {}),
      pbrMetallicRoughness: {
        baseColorFactor: dark ? [0, round(within(0, 0.3), 3), 0, round(within(0.05, 0.8), 3)] : [0.5, 0.5, 0.5, 1],
        ...(chance(0.4) ? { baseColorTexture: { index: 0 } } : {}),
      },
      ...(dark && chance(0.9) ? { alphaMode: "BLEND" } : {}),
      ...(chance(0.3) ? { emissiveFactor: [0.25, 0.5, 0.75] } : {}),
      ...(chance(0.3) ? { emissiveTexture: { index: 0 } } : {}),
      ...(chance(0.06) ? { extensions: { KHR_materials_unlit: {} } } : {}),
    });
    return materials.length - 1;
  };
  const nodes: Json[] = [];
  const meshes: Json[] = [];
  const add = (name: string, more: Json = {}, children: number[] = []) => {
    nodes.push({ name, ...more, ...(children.length ? { children } : {}) });
    return nodes.length - 1;
  };
  /** A part around `at`, as wide as `half` each way */
  const part = (name: string, at: Three, half: Three, looks: number[], children: number[] = []) => {
    meshes.push({
      primitives: looks.map((look) => ({
        attributes: { POSITION: floats([-1, -1, -1, 1, 1, 1, 0, 0.3, 0.2].map((v, i) => v * half[i % 3])), NORMAL: floats([0, 1, 0, 0, 1, 0, 0, 1, 0]) },
        ...(look >= 0 ? { material: look } : {}),
      })),
    });
    return add(name, { mesh: meshes.length - 1, translation: at }, children);
  };
  const eye: Three = [0.35, 1.05, round(within(-0.3, 0.2))];
  const parts: number[] = [];
  const spots: Three[] = [];
  for (let i = 0; i < 22; i++) {
    const where = random();
    const end = variant % 5 === 3 ? 1.5 : 2.3;
    const z = where < 0.4 ? within(0.3, end) : where < 0.8 ? within(-end, -0.3) : within(-1, 1);
    const at: Three = [within(-0.8, 0.8), within(0.2, 1.1), z];
    spots.push(at);
    const looks = Array.from({ length: oneOf([1, 1, 1, 2]) }, () => (chance(0.95) ? material(oneOf(MATERIALS)) : -1));
    parts.push(part(oneOf(NODES), at, [within(0.02, 0.2), within(0.02, 0.1), within(0.02, chance(0.1) ? 4.5 : 0.2)], looks));
  }
  // Panes of dark glass, most of them before one of these
  for (let i = 0; i < 9; i++) {
    const [x, y, z] = oneOf(spots);
    const at: Three = [x + within(-0.1, 0.1), y + within(-0.1, 0.1), chance(0.8) ? z : -z];
    parts.push(part(oneOf(NODES), at, [0.15, 0.1, oneOf([0.1, 0.3, 0.9])], [material(oneOf(["glass_dark", "lens", "", "tint"]), true)]));
  }
  const listed = (names: readonly string[], front: boolean) => {
    for (const name of names) {
      const both = name.startsWith("BOTH");
      const side = name.endsWith("_L") ? 1 : -1;
      const z = front ? (variant % 5 === 3 ? within(1.4, 1.6) : within(1.9, 2.2)) : variant % 5 === 3 ? within(-1.6, -1.4) : within(-2.2, -1.6);
      parts.push(part(name, [both ? within(-0.1, 0.1) : side * within(0.3, 0.8), within(0.3, 0.9), z], [both ? within(0.1, 0.7) : 0.08, 0.05, 0.06], [material(chance(0.5) ? "bulb" : `m_${name}`)]));
    }
  };
  listed(FRONT, true);
  listed(REAR, false);
  const steer = add("STEER", {}, [part("light_004", [0.3, 0.8, 0.8], [0.05, 0.05, 0.05], [material("light_1")])]);
  const body = add("BODY", { translation: [0, 0.02, 0.05] }, parts);

  const some = (from: readonly string[]) => Array.from({ length: 1 + Math.floor(random() * 3) }, () => (chance(0.2) ? oneOf(from).toLowerCase() : oneOf(from)));
  const colour = () => [round(within(1, 300), 2), round(within(0, 200), 2), round(within(0, 100), 2)];
  const emissives: Json[] = [];
  const list = (role: string, source: string, from: readonly string[]) =>
    emissives.push({ id: `e_${emissives.length}`, role, source, nodes: chance(0.85) ? some(from) : [], materials: chance(0.25) ? [`m_${oneOf(from)}`] : [], color: colour() });
  if (variant % 3 !== 0) {
    for (let i = 0; i < 1 + (variant % 4); i++) if (variant % 5 !== 1) list("front", oneOf(["headlights", "low_beam", "parking", "high_beam"]), FRONT);
    for (let i = 0; i < 1 + (variant % 3); i++) if (variant % 5 !== 2) list(oneOf(["rear", "brake", "brake"]), oneOf(["headlights", "brake"]), REAR);
    list("other", "headlights", ["Roof", "Lens"]);
  }
  const lights: Json[] = [];
  const light = (kind: string, front: boolean) =>
    lights.push({
      id: `l_${lights.length}`, kind, source: "headlights", position: [round(within(-0.8, 0.8)), round(within(0.3, 0.9)), round(front ? within(0.9, 2.2) : within(-2.2, -0.9))],
      color: colour(), intensity: round(within(0.5, 9)), rangeM: round(oneOf([4, 80, 300, 800])),
      ...(chance(0.7) ? { mirrorX: true } : {}), ...(chance(0.5) ? { spotDeg: round(oneOf([3, 12, 70, 175])) } : {}),
      ...(chance(0.5) ? { spotSharpness: round(random()) } : {}), ...(chance(0.5) ? { flareSizeM: round(within(0.1, 0.6)) } : {}),
    });
  if (variant % 4 === 2) for (let i = 0; i < 1 + (variant % 3); i++) light("headlight", true);
  if (variant % 6 === 1 || variant % 6 === 2) for (let i = 0; i < 1 + (variant % 2); i++) light("brake", false);
  if (chance(0.5)) light("turn_left", true);
  const extFx = variant % 7 === 0 ? undefined : { version: 1, ...(emissives.length ? { emissives } : {}), ...(lights.length ? { lights } : {}) };
  const car = add("CAR", {
    extras: { wheelCentres: { WHEEL_LF: [0.8, 0.3, 1.32], WHEEL_LR: [0.8, 0.3, -1.41] }, cameras: { cockpit: { pos: eye, pitchDeg: 0, fov: 60 } }, ...(extFx ? { extFx } : {}) },
  }, [body, steer]);

  const picture = Buffer.from("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==", "base64");
  bufferViews.push({ buffer: 0, byteOffset: size, byteLength: picture.length });
  chunks.push(picture, Buffer.alloc((4 - (picture.length % 4)) % 4));
  const binary = Buffer.concat(chunks);
  let text = Buffer.from(JSON.stringify({
    asset: { version: "2.0" }, scene: 0, scenes: [{ nodes: [car] }], nodes, meshes, materials, bufferViews, accessors,
    extensionsUsed: ["KHR_materials_unlit"], images: [{ bufferView: bufferViews.length - 1, mimeType: "image/png" }],
    textures: [{ source: 0 }], buffers: [{ byteLength: binary.length }],
  }));
  text = Buffer.concat([text, Buffer.alloc((4 - (text.length % 4)) % 4, 0x20)]);
  const words = (...values: number[]) => {
    const out = Buffer.alloc(values.length * 4);
    values.forEach((v, i) => out.writeUInt32LE(v, i * 4));
    return out;
  };
  const glb = Buffer.concat([words(0x46546c67, 2, 28 + text.length + binary.length), words(text.length, 0x4e4f534a), text, words(binary.length, 0x004e4942), binary]);
  return { glb, extFx };
}

/** The car as the web puts it together, with its headlights: 2 beams, or 1 for both lamps */
async function rigged(glb: Buffer, id: string, offset: THREE.Vector3, eye: THREE.Vector3, spotCount: 1 | 2) {
  const loader = new GLTFLoader();
  // Node has no pictures
  loader.register(() => ({ name: "reference", loadTexture: () => Promise.resolve(new THREE.Texture()) }) as never);
  const gltf = await loader.parseAsync(glb.buffer.slice(glb.byteOffset, glb.byteOffset + glb.byteLength) as ArrayBuffer, "");
  const associations = gltf.parser.associations as Map<unknown, { nodes?: number; materials?: number }>;
  const places = new Map<THREE.Mesh, { node: number; part: number; original: THREE.Material; material: number | undefined }>();
  gltf.scene.traverse((o) => {
    const node = associations.get(o)?.nodes;
    if (node === undefined) return;
    const meshes = (o as THREE.Mesh).isMesh ? [o] : gltf.parser.json.nodes[node].mesh !== undefined ? o.children.filter((c) => (c as THREE.Mesh).isMesh && associations.get(c)?.nodes === undefined) : [];
    meshes.forEach((c, part) => {
      const m = (c as THREE.Mesh).material as THREE.Material;
      places.set(c as THREE.Mesh, { node, part, original: m, material: associations.get(m)?.materials });
    });
  });
  const extFx = parseCarExtFx(gltf.scene.getObjectByName("CAR")!.userData.extFx);
  const bodyGroup = new THREE.Group();
  bodyGroup.name = "PORTED_BODY";
  bodyGroup.position.copy(offset);
  for (const name of ["BODY", "STEER"]) bodyGroup.add(gltf.scene.getObjectByName(name)!);
  const chassis = new THREE.Group();
  chassis.add(bodyGroup);
  if (extFx) new CarExtLights(bodyGroup, extFx, { skipPrimaryFlares: true, cabinEye: eye });
  const headlights = new CarHeadlights(id as never, { spotCount });
  headlights.attach(chassis);
  headlights.applyExtFx(extFx, offset);
  return { chassis, headlights, places };
}

async function referenceOf(variant: number): Promise<Json> {
  const { glb } = madeUpCar(variant);
  const classId = variant < 24 ? CLASSES[variant % 8] : oneOf(["road", "classic", "gt3"] as const);
  const middle = round(within(-0.2, 0.25));
  const drop = chance(0.5) ? 0 : round(within(0, 0.08));
  const offset = new THREE.Vector3(0, -drop, middle - 0.5 * (1.32 - 1.41));
  const eye = JSON.parse(glb.subarray(20, 20 + glb.readUInt32LE(12)).toString()).nodes.at(-1).extras.cameras.cockpit.pos as Three;
  const id = `mod:made.up/${classId}`;
  const twin = await rigged(glb, id, offset, new THREE.Vector3(...eye), 2);
  const merged = await rigged(glb, id, offset, new THREE.Vector3(...eye), 1);
  const frames: Json[] = [];
  for (let i = 0; i < 12; i++) {
    const on = chance(0.6);
    const flash = chance(0.3);
    const braking = chance(0.4);
    const lit = chance(0.3);
    const fromCar = chance(0.15);
    const position: Three = [round(within(-500, 500)), round(within(-5, 60)), round(within(-500, 500))];
    const turn = new THREE.Quaternion().setFromEuler(new THREE.Euler(within(-0.2, 0.2), within(-3, 3), within(-0.2, 0.2)));
    const away = new THREE.Vector3(within(-6, 6), within(0, 3), within(-9, 9));
    const camera = new THREE.PerspectiveCamera();
    camera.position.copy(away).applyQuaternion(turn).add(new THREE.Vector3(...position));
    camera.updateMatrixWorld(true);
    const spotsOf = ({ chassis, headlights }: typeof twin) => {
      chassis.position.set(...position);
      chassis.quaternion.copy(turn);
      headlights.setFlash(flash);
      headlights.setLensesLit(lit);
      headlights.setEnabled(on, braking, camera, fromCar);
      chassis.updateMatrixWorld(true);
      return headlights.spotLights.filter((s) => s.intensity > 0).map((s) => {
        const from = new THREE.Vector3().setFromMatrixPosition(s.matrixWorld);
        const to = new THREE.Vector3().setFromMatrixPosition(s.target.matrixWorld).sub(from).normalize();
        return [...from.toArray(), ...to.toArray(), ...s.color.toArray().map((c) => c * s.intensity), s.distance, Math.cos(s.angle), Math.cos(s.angle * (1 - s.penumbra)), s.decay].map((v) => round(v));
      });
    };
    const two = spotsOf(twin);
    const one = spotsOf(merged);
    const flares: number[][] = [];
    twin.headlights.group.traverse((o) => {
      const s = o as THREE.Sprite;
      if (!s.isSprite || !s.visible) return;
      flares.push([...new THREE.Vector3().setFromMatrixPosition(s.matrixWorld).toArray(), s.scale.x, ...s.material.color.toArray().map((c) => c * s.material.opacity)].map((v) => round(v)));
    });
    // What a wet road mirrors
    const lamps: WetLamp[] = [];
    twin.headlights.wetRoadLamps(lamps, 0);
    const wet = lamps.map((l) => [...l.pos.toArray(), ...l.color.toArray(), l.radiusM].map((v) => round(v)));
    const pool = { pos: new THREE.Vector3(), dir: new THREE.Vector3(), intensity: 0, range: 0 };
    const beam = twin.headlights.beam(pool) ? [...pool.pos.toArray(), ...pool.dir.toArray(), pool.intensity, pool.range].map((v) => round(v)) : null;
    const glass: number[][] = [];
    for (const [mesh, { node, part, original }] of twin.places) {
      const m = mesh.material as THREE.MeshStandardMaterial;
      if (m === original || m.userData.__lampSide !== "front") continue;
      if (!(flash || on || lit) || ["f1", "fs"].includes(classId)) continue;
      glass.push([node, part, ...m.emissive.toArray().map((c) => round(c * m.emissiveIntensity))]);
    }
    frames.push({ on, flash, braking, lit, fromCar, position, turn: turn.toArray(), eye: camera.position.toArray(), two, one, flares, glass, wet, beam });
  }
  const covers = new Set<number>();
  for (const { original, material } of twin.places.values()) if (original.userData.__lampCoverCleared) covers.add(material!);
  return { glb: glb.toString("base64"), classId, middle, drop, forwards: offset.z, frames, covers: [...covers].sort((a, b) => a - b) };
}

/** What Three.js's spot light and the web's beam give a place, as its shader's text works it out */
function lightOn(at: THREE.Vector3, range: number, aim: THREE.Vector3, edge: number, whole: number): number {
  const way = at.length();
  const cos = at.clone().divideScalar(way).dot(aim);
  const cone = THREE.MathUtils.smoothstep(cos, edge, whole);
  if (cone <= 0) return 0;
  const reach = (1 / Math.max(way ** 0.8, 0.01)) * THREE.MathUtils.clamp(1 - (way / range) ** 4, 0, 1) ** 2;
  const right = aim.clone().cross(new THREE.Vector3(0, 1, 0)).normalize();
  const up = right.clone().cross(aim);
  const ahead = Math.max(cos, 1e-3);
  const degrees = (v: THREE.Vector3) => (at.dot(v) / way / ahead) * 57.29578;
  return cone * reach * lowBeam(degrees(right), degrees(up));
}

async function main(): Promise<void> {
  const part = (classId: string): CarDefinition => ({ id: `mod:made.up/${classId}`, classId, mod: {} }) as unknown as CarDefinition;
  registerModCars(CLASSES.map(part));
  const cars: Json[] = [];
  for (let variant = 0; variant < 48; variant++) cars.push(await referenceOf(variant));

  const beam = Array.from({ length: 400 }, () => {
    const h = round(within(-40, 40) * random());
    const v = round(within(-25, 15) * random());
    return [h, v, lowBeam(h, v)];
  });
  const places = Array.from({ length: 400 }, () => {
    const aim = new THREE.Vector3(within(-1, 1), within(-0.15, 0.1), within(-1, 1)).normalize();
    const angle = within(0.2, 1.3);
    const soft = within(0.3, 0.9);
    const range = within(40, 500);
    const at = aim.clone().multiplyScalar(within(0.5, 1.05 * range) * random()).add(new THREE.Vector3(within(-6, 6), within(-2, 2), within(-6, 6)));
    const edge = Math.cos(angle);
    const whole = Math.cos(angle * (1 - soft));
    return [...at.toArray(), range, ...aim.toArray(), edge, whole, lightOn(at, range, aim, edge, whole)];
  });

  const button = new HeadlightButton();
  const timer = new FlashTimer();
  const presses: unknown[] = [];
  let held = false;
  let active = true;
  let now = 5000;
  for (let i = 0; i < 1500; i++) {
    now += oneOf([4, 16, 33, 90]);
    const before = held;
    if (chance(held ? 0.08 : 0.15)) held = !held;
    if (chance(0.02)) active = !active;
    const step = button.update(held && !before, held, now, active);
    presses.push([now, held, active, step.flash, step.toggle, timer.update(step.flash, now, active)]);
  }
  const auto = Array.from({ length: 60 }, () => {
    const sun = round(within(-10, 20), 2);
    const rain = round(within(0, 0.5) * (chance(0.4) ? 0 : 1), 2);
    return [sun, rain, shouldHeadlightsBeOn("auto", sun, rain)];
  });
  process.stdout.write(`${JSON.stringify({ cars, beam, places, presses, auto })}\n`);
}
void main();
