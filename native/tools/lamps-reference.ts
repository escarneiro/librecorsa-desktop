/**
 * What the web version's own lamp code (src/lib/render/car-ext-lights.ts and car-headlights.ts, on Three.js) makes of the
 * lamps in converted cars, for `tests/car_lamps_test.cpp` to compare the native one with: the light each part of the
 * model gives off, frame by frame, as the car brakes, reverses, revs and blinks, and the glare around its lamps.
 *
 * Run on upstream's code, from the root of a checkout of its main with this file in its `native/tools/`:
 *
 *   npx tsx native/tools/lamps-reference.ts > native/tests/car_lamps_reference.json
 *
 * The cars are made up, by chance from a fixed seed, and written into the reference. For cars of one's own (never to be
 * committed): `MODELS=/path/a.glb:/path/b.glb npx tsx … > /tmp/own.json`, read by the test with
 * `LCD_LAMPS_REFERENCE=/tmp/own.json`.
 */
import { readFileSync } from "node:fs";
import * as THREE from "three";
import { GLTFLoader } from "three/examples/jsm/loaders/GLTFLoader.js";
import { MeshoptDecoder } from "three/examples/jsm/libs/meshopt_decoder.module.js";
import { parseCarExtFx } from "../../src/lib/render/car-ext-fx";
import type { CarExtFxFrameContext } from "../../src/lib/render/car-ext-fx-types";
import { CarExtLights } from "../../src/lib/render/car-ext-lights";
import { CarHeadlights } from "../../src/lib/render/car-headlights";
import type { CarTelemetry } from "../../src/types/f1";

let seed = 20261224;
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
const round = (v: number, digits = 4) => Number(v.toFixed(digits));

type Json = Record<string, unknown>;

const NODES = [
  "REAR_LIGHT", "Rear Light.L", "RearLight_1", "RearLight_2", "tail_light", "b_glow_tail_L", "Lamp_Rear", "lights", "light_004",
  "my_light", "R_stop_light", "brake_light_glass", "STOPLIGHT[2]", "Bulb_Brake", "HEAD_LIGHT_L", "FrontLight", "MIRROR_GLASS_L",
  "Mirror_Turn_Glass", "Mirror", "Dash_Gauge", "GLASS", "Door", "Roof", "interactive_lights_x", "Reverse_Light", "disc_light", "light_12_b",
  "Two  Spaces", "Two\\Ways", "LAMP12", "LAMP13", "CAR",
];
const MATERIALS = [
  "light_020", "Lights1", "GT_Lights", "tail_light_red", "glass_red", "paint", "carbon", "Dash", "dash light", "brakelight",
  "reflector_light", "LAMP_REAR", "mirror_glass", "lens",
];
const SOURCES = [
  "always", "headlights", "low_beam", "parking", "license_plate", "dash", "interior", "high_beam", "fog_front", "fog_rear", "rain_light",
  "high_beam", "dash", "fog_rear", "abs", "tc", "brake", "brake", "brake", "reverse", "turn_left", "turn_right", "hazard", "extra_a", "extra_c", "extra_h", "open_door",
  "pit_limiter", "abs", "tc", "drs", "ers", "kers", "rpm", "rpm", "speed", "throttle", "steer", "turbo", "fuel_low", "water_temp",
  "oil_temp", "engine_stalled", "nonsense",
];

const KINDS = [
  "headlight", "brake", "reverse", "turn_left", "turn_right", "cornering_left", "cornering_right", "cornering_left", "cornering_right",
  "license_plate", "interior", "flame", "extra", "extra",
];

/** A made-up car with lamps, as scripts/cars/ac_ext_config.py notes them */
function madeUpCar(variant: number): Buffer {
  const chunks: Buffer[] = [];
  let size = 0;
  const bufferViews: Json[] = [];
  const accessors: Json[] = [];
  const floats = (values: number[], type: string, each: number) => {
    const bytes = Buffer.from(Float32Array.from(values).buffer);
    chunks.push(bytes);
    bufferViews.push({ buffer: 0, byteOffset: size, byteLength: bytes.length });
    size += bytes.length;
    const columns = Array.from({ length: each }, (_, i) => values.filter((_v, at) => at % each === i).map(Math.fround));
    accessors.push({
      bufferView: bufferViews.length - 1, componentType: 5126, count: values.length / each, type,
      min: columns.map((c) => Math.min(...c)), max: columns.map((c) => Math.max(...c)),
    });
    return accessors.length - 1;
  };
  const materials: Json[] = Array.from({ length: 14 }, () => ({
    ...(chance(0.93) ? { name: oneOf(MATERIALS) } : {}),
    pbrMetallicRoughness: { ...(chance(0.6) ? { baseColorTexture: { index: 0 } } : {}), baseColorFactor: [0.5, 0.5, 0.5, 1] },
    ...(chance(0.25) ? { emissiveFactor: [round(random()), round(random()), 0.25] } : {}),
    ...(chance(0.25) ? { emissiveTexture: { index: 1 } } : {}),
    ...(chance(0.08) ? { extensions: { KHR_materials_unlit: {} } } : {}),
  }));
  const nodes: Json[] = [];
  const meshes: Json[] = [];
  const eye = [round(within(-0.4, 0.4)), 1.05, round(within(-0.3, 0.4))];
  const add = (name: string, more: Json = {}, children: number[] = []) => {
    nodes.push({ name, ...more, ...(children.length ? { children } : {}) });
    return nodes.length - 1;
  };
  const mesh = () => {
    if (meshes.length > 3 && chance(0.1)) return Math.floor(random() * meshes.length);
    meshes.push({
      ...(chance(0.8) ? { name: oneOf(NODES) } : {}),
      primitives: Array.from({ length: oneOf([1, 1, 1, 2, 3]) }, () => ({
        attributes: {
          POSITION: floats(Array.from({ length: 9 }, () => within(-0.15, 0.15)), "VEC3", 3),
          NORMAL: floats([0, 1, 0, 0, 1, 0, 0, 1, 0], "VEC3", 3),
        },
        ...(chance(0.95) ? { material: Math.floor(random() * materials.length) } : {}),
      })),
    });
    return meshes.length - 1;
  };
  const part = (children: number[] = []) => {
    const where = random();
    // At the tail, some of it just before where the tail begins; around the driver's eye; or at the nose
    const z = where < 0.55 ? (chance(0.2) ? within(-1.0, -0.3) : within(-2.2, -0.8)) : where < 0.85 ? eye[2] + within(-0.9, 1.4) : within(0.9, 2);
    return add(oneOf(NODES), {
      ...(chance(0.92) ? { mesh: mesh() } : {}),
      translation: [within(-0.9, 0.9), where >= 0.55 && where < 0.85 ? eye[1] + within(-1.1, 0.6) : within(0.2, 1), children.length ? z * 0.2 : z],
      ...(chance(0.3) ? { rotation: new THREE.Quaternion().setFromEuler(new THREE.Euler(within(-1, 1), within(-1, 1), 0)).toArray() } : {}),
      ...(chance(0.08) ? { extras: { mirror: { side: "L" } } } : chance(0.05) ? { extras: { rawName: oneOf(NODES) } } : {}),
    }, children);
  };
  const parts = (count: number) =>
    Array.from({ length: count }, () => (chance(0.2) ? part([part(), ...(chance(0.3) ? [part([part()])] : [])]) : part()));
  const steer = add("STEER", {}, [...parts(2), add("STEER_BASE", {}, [part()])]);
  const driver = add("DRIVER", {}, parts(1));
  const inside = variant % 4 === 1;
  const body = add("BODY", {}, [...parts(16), ...(inside ? [steer] : [])]);
  const wheel = add("WHEEL_LR", { translation: [0.8, 0.3, -1.4] }, [part()]);

  // A list may name what isn't there; and a name may be written another way
  const some = (from: readonly string[], most: number) =>
    Array.from({ length: Math.floor(random() * (most + 1)) }, () => {
      const name = oneOf(from);
      return chance(0.1) ? ` ${name.toUpperCase()} ` : chance(0.1) ? `${name}_7` : name;
    });
  const colour = (most: number) => [round(within(0, most), 2), round(within(0, most / 4), 2), round(within(-0.1, 0.2) * most, 2)];
  const emissives = Array.from({ length: 14 }, (_, i) => ({
    id: `lamp_${i}`, source: oneOf(SOURCES), nodes: some(NODES, 3), materials: some(MATERIALS, chance(0.4) ? 2 : 0),
    color: colour(oneOf([0, 1, 3, 20, 500])),
    ...(chance(0.3) ? { offColor: colour(oneOf([0.5, 9, 120])) } : {}),
    ...(chance(0.2) ? { intensity: round(within(0.2, 2)) } : {}),
    ...(chance(0.4) ? { lagUpS: round(within(0, 0.5)) } : {}),
    ...(chance(0.4) ? { lagDownS: round(within(0, 0.5)) } : {}),
    ...(chance(0.25) ? { blinkHz: round(within(0.5, 6)) } : {}),
    ...(chance(0.15) ? { blinkDuty: round(random()) } : {}),
    ...(chance(0.15) ? { blinkOffsetS: round(within(-1, 1)) } : {}),
    ...(chance(0.2) ? { inputThreshold: oneOf([0, 0.3, 5, 95, 6000]) } : {}),
    ...(chance(0.2) ? { inputMax: oneOf([0.2, 1, 93, 150, 7000]) } : {}),
    ...(chance(0.12) ? { invert: true } : {}),
    ...(chance(0.12) ? { requireHeadlights: true } : {}),
    ...(chance(0.25) ? { adaptive: chance(0.6) } : {}),
    ...(chance(0.5) ? { role: oneOf(["front", "rear", "brake", "interior", "other"]) } : {}),
  }));
  // Before and behind the cabin
  const madeUpLights = () => Array.from({ length: 7 }, (_, i) => ({
    id: chance(0.1) ? oneOf(["light_extra_0_gt3_interior_37", "Cabin_2", "COCKPIT"]) : `light_${i}`, kind: oneOf(KINDS), source: oneOf(SOURCES),
    position: [chance(0.15) ? 0.0005 : round(within(-0.8, 0.8)), round(within(0.1, 1.2)), round(chance(0.5) ? within(1.7, 2.4) : within(-2.4, -1.2))],
    color: colour(oneOf([0, 0.5, 2, 40])), intensity: 1, rangeM: 4,
    ...(chance(0.4) ? { mirrorX: true } : {}), ...(chance(0.4) ? { flareSizeM: round(oneOf([-0.1, 0, 0.12, 0.3, 2.2])) } : {}),
    ...(chance(0.3) ? { blinkHz: round(within(0.5, 4)) } : {}), ...(chance(0.3) ? { blinkOffsetS: round(within(-1, 1)) } : {}),
    ...(chance(0.3) ? { lagUpS: round(within(0, 0.5)) } : {}), ...(chance(0.3) ? { lagDownS: round(within(0, 0.5)) } : {}),
  }));
  const car = add("CAR", {
    extras: {
      ...(variant % 8 === 5 ? {} : { wheelCentres: { WHEEL_LF: [0.8, 0.3, 1.32], WHEEL_LR: [0.8, 0.3, -1.41] } }),
      ...(variant === 3 ? {} : { cameras: { cockpit: { pos: eye, pitchDeg: 0, fov: 60 } } }),
      ...(variant === 9 ? {} : {
        extFx: {
          version: variant === 6 ? 2 : 1, emissives,
          ...(variant % 3 === 0 || variant % 4 === 3 ? {
            refractingHeadlights: [
              { surfaceNodes: some(NODES, 2), surfaceMaterials: [], insideNodes: some(NODES, 6), insideMaterials: some(MATERIALS, 3), color: [1, 1, 1], intensity: 20 },
              ...(variant % 2 ? [{ surfaceNodes: some(NODES, 3), surfaceMaterials: some(MATERIALS, 1), insideNodes: some(NODES, 3), insideMaterials: [], ...(chance(0.5) ? { color: colour(2) } : {}) }] : []),
            ],
          } : {}),
          ...(variant % 3 === 1 ? {
            ledPanels: Array.from({ length: 4 }, (_, i) => ({
              id: `panel_${i}`, nodes: some(NODES, 3), materials: some(MATERIALS, 1), color: colour(oneOf([0, 1, 3])),
              ...(chance(0.85) ? { mode: oneOf(["position", "class", "flag", "flash"]) } : {}), ...(chance(0.5) ? { intensity: round(within(0.2, 30)) } : {}),
            })),
          } : {}),
          ...(variant % 5 ? { lights: madeUpLights() } : {}),
          ...(variant % 2 === 0 ? { adaptiveEmissive: { intensity: oneOf([0.4, 1, 1.4]), headlightsDimming: oneOf([0, 0.3, 0.9]) } } : {}),
        },
      }),
    },
  }, [body, ...(inside ? [] : [steer]), driver, wheel]);
  const picture = Buffer.from("iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==", "base64");
  bufferViews.push({ buffer: 0, byteOffset: size, byteLength: picture.length });
  chunks.push(picture, Buffer.alloc((4 - (picture.length % 4)) % 4));
  const binary = Buffer.concat(chunks);
  let text = Buffer.from(JSON.stringify({
    asset: { version: "2.0" }, scene: 0, scenes: [{ nodes: [car] }], nodes, meshes, materials, bufferViews, accessors,
    extensionsUsed: ["KHR_materials_unlit"], images: [{ bufferView: bufferViews.length - 1, mimeType: "image/png" }],
    textures: [{ source: 0 }, { source: 0 }], buffers: [{ byteLength: binary.length }],
  }));
  text = Buffer.concat([text, Buffer.alloc((4 - (text.length % 4)) % 4, 0x20)]);
  const words = (...values: number[]) => {
    const out = Buffer.alloc(values.length * 4);
    values.forEach((v, i) => out.writeUInt32LE(v, i * 4));
    return out;
  };
  return Buffer.concat([words(0x46546c67, 2, 28 + text.length + binary.length), words(text.length, 0x4e4f534a), text, words(binary.length, 0x004e4942), binary]);
}

async function referenceOf(file: Buffer, frames: number): Promise<Json> {
  const loader = new GLTFLoader();
  loader.setMeshoptDecoder(MeshoptDecoder);
  // Node has no pictures
  loader.register(() => ({ name: "reference", loadTexture: () => Promise.resolve(new THREE.Texture()) }) as never);
  const gltf = await loader.parseAsync(file.buffer.slice(file.byteOffset, file.byteOffset + file.byteLength) as ArrayBuffer, "");
  let car = gltf.scene.getObjectByName("CAR")!;
  gltf.scene.traverse((o) => { if (!car.userData.wheelCentres && o.userData.wheelCentres) car = o; });
  gltf.scene.updateMatrixWorld(true);

  // Which part of which node each mesh is, before the web takes the car apart
  const places = new Map<THREE.Mesh, { node: number; part: number }>();
  const associations = gltf.parser.associations as Map<unknown, { nodes?: number }>;
  gltf.scene.traverse((o) => {
    const node = associations.get(o)?.nodes;
    if (node === undefined) return;
    if ((o as THREE.Mesh).isMesh) places.set(o as THREE.Mesh, { node, part: 0 });
    else if (gltf.parser.json.nodes[node].mesh !== undefined) {
      const own = o.children.filter((c) => (c as THREE.Mesh).isMesh && associations.get(c)?.nodes === undefined);
      own.forEach((c, part) => places.set(c as THREE.Mesh, { node, part }));
    }
  });

  // As ported-car-model.ts puts it together
  const middle = round(within(-0.2, 0.25));
  const lf = car.userData.wheelCentres?.WHEEL_LF ?? [0.8, 0.35, 1.5];
  const lr = car.userData.wheelCentres?.WHEEL_LR ?? [0.8, 0.35, -1.5];
  const offset = new THREE.Vector3(0, 0, middle - 0.5 * (lf[2] + lr[2]));
  const bodyGroup = new THREE.Group();
  bodyGroup.name = "PORTED_BODY";
  bodyGroup.position.copy(offset);
  for (const name of ["BODY", "STEER", "DRIVER"]) {
    const node = gltf.scene.getObjectByName(name);
    if (node) bodyGroup.add(node);
  }
  const chassis = new THREE.Group();
  chassis.add(bodyGroup);
  const extFx = parseCarExtFx(car.userData.extFx);
  const eye = car.userData.cameras?.cockpit?.pos;
  const lights = extFx
    ? new CarExtLights(bodyGroup, extFx, { skipPrimaryFlares: true, cabinEye: eye ? new THREE.Vector3(eye[0], eye[1], eye[2]) : undefined })
    : null;
  const headlights = new CarHeadlights("mod:a.b/c" as never);
  headlights.attach(chassis);

  const switches = { a: false, b: false, c: false, d: false, e: false, f: false, g: false, h: false };
  const ctx: CarExtFxFrameContext = {
    dtS: 1 / 60, nowS: 0, headlightsOn: false, highBeamOn: false, sunElevationDeg: 35, rainIntensity: 0, wiperPhase: 0,
    wiperActive: false, turnLeft: false, turnRight: false, hazard: false, extraSwitches: switches, opponent: false,
  };
  const out: Json[] = [];
  for (let i = 0; i < frames; i++) {
    const car = {
      brake: chance(0.5) ? 0 : chance(0.3) ? 0.05 : chance(0.3) ? 0.35 : round(random()), throttle: chance(0.3) ? 0 : chance(0.2) ? 0.35 : round(random()), steering: round(within(-1, 1)),
      gear: Math.floor(within(-1, 5)), rpm: Math.round(within(0, 9000)), speedKmh: round(within(0, 260)), turboBoostBar: round(within(0, 2.5)),
      fuelKg: chance(0.1) ? 5 : round(within(0, 20)), engineStalled: chance(0.2), slip: round(within(-0.5, 0.5)),
    };
    const around = {
      headlights: chance(0.5), highBeam: chance(0.3), lit: chance(0.1), turnLeft: chance(0.2), turnRight: chance(0.2), hazard: chance(0.15),
      pitLimiter: chance(0.15), rain: chance(0.4) ? 0 : chance(0.4) ? 0.22 : round(random()), sun: round(within(-20, 40)),
      switches: Object.keys(switches).map(() => chance(0.3)),
      // Yellow, double yellow or blue; and the place in a race, 0 for none
      flag: chance(0.4) ? 1 + Math.floor(random() * 3) : 0,
      place: Math.floor(random() * 6),
    };
    // Behind the safety car as under a yellow
    const safetyCar = chance(0.5);
    const seconds = chance(0.1) ? oneOf([-1, 0, 0.7]) : round(within(0.004, 0.08));
    const telemetry = {
      race: around.place || around.flag ? {
        position: around.place || 9, vsc: around.flag === 1 && safetyCar ? {} : undefined, yellow: around.flag === 2 || (around.flag === 1 && !safetyCar),
        doubleYellow: around.flag === 2, blueFlag: around.flag === 3 ? "ABC" : undefined,
      } : undefined,
      ...car, tireSlipRatio: [-0.4, car.slip, 0, -0.1], pit: { limiterOn: around.pitLimiter }, mgukPowerKw: 0, brakeTempsC: [20, 20, 20, 20],
    } as unknown as CarTelemetry;
    // As CarExtFxController takes the time
    ctx.dtS = Number.isFinite(seconds) && seconds > 0 ? Math.min(seconds, 0.25) : 1 / 60;
    ctx.nowS += ctx.dtS;
    ctx.headlightsOn = around.headlights;
    ctx.highBeamOn = around.highBeam;
    ctx.lensesLit = around.lit;
    ctx.turnLeft = around.turnLeft;
    ctx.turnRight = around.turnRight;
    ctx.hazard = around.hazard;
    ctx.rainIntensity = around.rain;
    ctx.sunElevationDeg = around.sun;
    Object.keys(switches).forEach((k, n) => { switches[k as "a"] = around.switches[n]; });
    lights?.update(telemetry, ctx);
    headlights.setEnabled(around.headlights, car.brake > 0.05);
    const parts: unknown[] = [];
    for (const [mesh, { node, part }] of places) {
      const m = mesh.material as THREE.MeshStandardMaterial;
      // Headlights by name are Headlamps' (headlamps-reference.ts)
      if (!m.isMeshStandardMaterial || (around.headlights && m.userData.__lampSide === "front")) continue;
      const light = m.emissive.toArray().map((c) => c * m.emissiveIntensity);
      if (light.every((c) => c === 0) && !m.userData.__extLightsClone) continue;
      parts.push([node, part, ...light, !m.emissiveMap ? 0 : m.emissiveMap === m.map ? 2 : 1]);
    }
    // As the model has the places
    const flares: number[][] = [];
    lights?.group.traverse((o) => {
      const s = o as THREE.Sprite;
      if (s.isSprite && s.visible) flares.push([...s.position.toArray(), s.scale.x, ...s.material.color.toArray().map((c) => c * s.material.opacity)]);
    });
    out.push({ car, around, seconds, parts, flares });
  }
  return { middle, frames: out };
}

async function main(): Promise<void> {
  const cars: Json[] = [];
  if (process.env.MODELS) {
    for (const file of process.env.MODELS.split(":")) cars.push({ file, ...(await referenceOf(readFileSync(file), 60)) });
  } else {
    for (let variant = 0; variant < 24; variant++) {
      const glb = madeUpCar(variant);
      cars.push({ glb: glb.toString("base64"), ...(await referenceOf(glb, 14)) });
    }
  }
  process.stdout.write(`${JSON.stringify({ cars })}\n`);
}
void main();
