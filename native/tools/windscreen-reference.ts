/**
 * The water on the web's windscreens and visors (src/lib/render/windscreen-water.ts) in made-up drives, the glass it
 * finds in made-up cars, and when and how far the wipers go (rain-fx.ts), for `tests/windscreen_water_test.cpp` and
 * `tests/windscreen_test.cpp`.
 *
 * Run on upstream's code, from the root of a checkout of its main with this file in its `native/tools/`:
 *
 *   npx tsx native/tools/windscreen-reference.ts > native/tests/windscreen_reference.json
 */
import * as THREE from "three";
import { registerModCars, type CarDefinition } from "../../src/lib/cars/car-registry";
import { stepWindscreenWipers, type WindscreenWetState } from "../../src/lib/render/rain-fx";
import {
  findSideGlass, findWindscreenGlass, glassDrying, mirrorWiper, WindscreenWaterPass, wiperBladeDeg, wiperSpecFor, wiperStrokeStartDeg,
  type DropletField, type WetnessGrid,
} from "../../src/lib/render/windscreen-water";

let a = 20261231;
function random(): number {
  a = (a + 0x6d2b79f5) >>> 0;
  let t = a;
  t = Math.imul(t ^ (t >>> 15), t | 1);
  t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
}
const chance = (p: number) => random() < p;
const between = (lo: number, hi: number) => lo + (hi - lo) * random();
const oneOf = <T>(list: readonly T[]) => list[Math.floor(random() * list.length)];

/** Short in the file */
const short = (x: number) => Number(x.toFixed(6));

const CLASSES = ["gt3", "road", "classic", "f1", "fs", "hypercar"] as const;
registerModCars(CLASSES.map((classId) => ({ id: `mod:made.up/${classId}`, classId, mod: {} }) as unknown as CarDefinition));
const idOf = (classId: string) => `mod:made.up/${classId}` as never;

// The wipers' switch
const switches = Array.from({ length: 6 }, () => {
  const state: WindscreenWetState = { dropletDensity: 0, wiperPhase: 0, wiperMode: "off", wiperRestS: 0 };
  let rain = 0, spray = 0;
  return Array.from({ length: 700 }, () => {
    if (chance(0.01)) rain = chance(0.4) ? 0 : short(between(-0.1, 1.2));
    if (chance(0.01)) spray = chance(0.6) ? 0 : short(between(-0.1, 1.2));
    const dt = chance(0.02) ? 0 : short(between(0.004, 0.06));
    stepWindscreenWipers(state, dt, rain, spray, between(0, 80));
    return [dt, rain, spray, state.wiperPhase, state.wiperMode === "off" ? 0 : 1];
  });
});
const blades = CLASSES.flatMap((classId) => [false, true].map((left) => {
  let spec = wiperSpecFor(idOf(classId));
  if (spec && left) spec = mirrorWiper(spec);
  return {
    classId, left, pivots: spec?.pivots ?? [], inner: spec?.inner ?? 0, outer: spec?.outer ?? 0,
    at: spec ? Array.from({ length: 41 }, (_v, i) => [i / 40, wiperBladeDeg(spec, i / 40), wiperStrokeStartDeg(spec, i / 40)]) : [],
  };
}));
const drying = Array.from({ length: 60 }, (_v, i) => { const d = glassDrying(i * 0.7); return [i * 0.7, d.dropMs, d.filmPerS]; });

// Glass: made-up cars of a few panes each
type Part = { name: string; under: string; material: string; seeThrough: boolean; hidden: boolean; world: number[]; positions: number[]; indices: number[] };
function sheet(at: THREE.Vector3, wide: number, tall: number, euler: THREE.Euler, skins: "front" | "back" | "both", curve: number) {
  const nx = 2 + Math.floor(random() * 4), ny = 1 + Math.floor(random() * 3);
  const turn = new THREE.Matrix4().makeRotationFromEuler(euler).setPosition(at);
  const positions: number[] = [], indices: number[] = [];
  for (let j = 0; j <= ny; j++)
    for (let i = 0; i <= nx; i++) {
      const x = i / nx - 0.5;
      positions.push(...new THREE.Vector3(x * wide, (j / ny - 0.5) * tall, -curve * x * x + between(-0.002, 0.002)).applyMatrix4(turn).toArray());
    }
  for (let j = 0; j < ny; j++)
    for (let i = 0; i < nx; i++) {
      const p = j * (nx + 1) + i, q = p + 1, r = p + nx + 1, s = r + 1;
      if (skins !== "back") indices.push(p, q, s, p, s, r);
      if (skins !== "front") indices.push(p, s, q, p, r, s);
    }
  return { positions, indices };
}
function madeCar(plain: boolean) {
  const eye = new THREE.Vector3((chance(0.5) ? 1 : -1) * between(0.1, 0.45), between(0.7, 1.2), between(-0.7, 0.2));
  const parts: Part[] = [];
  const chassis = new THREE.Group();
  chassis.position.set(between(-50, 50), between(0, 3), between(-50, 50));
  chassis.quaternion.setFromEuler(new THREE.Euler(between(-0.1, 0.1), between(-3, 3), between(-0.1, 0.1), "YXZ"));
  const skins = () => oneOf(["front", "back", "both"] as const);
  const add = (name: string, material: string, s: ReturnType<typeof sheet>, seeThrough = true, hidden = false, under = "BODY") => {
    const holder = new THREE.Group();
    holder.name = under;
    // The place of the node, which its points undo; now and then a mirror image
    holder.position.set(between(-1, 1), between(-1, 1), between(-1, 1));
    holder.scale.set(chance(0.25) ? -1 : 1, between(0.5, 2), 1);
    holder.updateMatrix();
    const back = holder.matrix.clone().invert();
    const own = new Float32Array(s.positions.length);
    for (let i = 0; i < own.length; i += 3) own.set(new THREE.Vector3().fromArray(s.positions, i).applyMatrix4(back).toArray().map(short), i);
    const geometry = new THREE.BufferGeometry().setAttribute("position", new THREE.BufferAttribute(own, 3)).setIndex(s.indices);
    const mesh = new THREE.Mesh(geometry, new THREE.MeshStandardMaterial({ name: material, transparent: seeThrough }));
    mesh.name = name;
    mesh.visible = !hidden;
    holder.add(mesh);
    chassis.add(holder);
    parts.push({ name, under, material, seeThrough, hidden, world: holder.matrix.toArray(), positions: Array.from(own, short), indices: s.indices });
  };
  const ahead = (dz: number, dy: number) => new THREE.Vector3(between(-0.05, 0.05), eye.y + dy, eye.z + dz);
  // Facing up and ahead: a sheet's own front is +z
  const lean = () => new THREE.Euler(-between(0.6, 1.2), between(-0.05, 0.05), 0);
  add("Front", oneOf(["glass_001", "WINDSHIELD", "Glss", "window_ext"]), sheet(ahead(between(0.6, 0.9), between(-0.05, 0.1)), between(1.1, 1.5), between(0.5, 0.9), lean(), skins(), between(0, 0.3)));
  if (!plain) {
    if (chance(0.4)) add("Front2", "glass_002", sheet(ahead(0.7, 0.05), 1.2, 0.6, lean(), skins(), 0.1));
    for (const x of [-0.75, 0.75])
      if (chance(0.8)) add(`Side${x}`, oneOf(["glass_003", "Windows"]), sheet(new THREE.Vector3(x, eye.y, eye.z + between(-0.3, 0.3)), between(0.2, 1), between(0.1, 0.5), new THREE.Euler(0, (Math.PI / 2) * Math.sign(x) + between(-0.9, 0.9), 0), skins(), 0.05));
    add("Rear", "glass_004", sheet(ahead(-1.2, 0.1), 1.2, 0.5, new THREE.Euler(between(0.6, 1.2), Math.PI, 0), "both", 0.1));
    // None of these are windows
    add("Lamp", "headlight_glass", sheet(ahead(1, 0), 1, 0.5, lean(), "both", 0));
    add("Glass", "glass_005", sheet(ahead(1.1, 0), 1, 0.5, lean(), "both", 0), true, false, "MIRROR_L");
    add("Bonnet", "paint", sheet(ahead(1.4, -0.3), 1.2, 0.8, lean(), "both", 0));
    add("Solid", "glass_006", sheet(ahead(0.9, 0), 1, 0.5, lean(), "both", 0), false);
    add("Hidden", "glass_007", sheet(ahead(0.9, 0.2), 1, 0.5, lean(), "both", 0), true, true);
    if (chance(0.5)) add("Bit", "glass_008", sheet(ahead(0.9, 0.2), 0.1, 0.1, lean(), "both", 0));
  }
  chassis.updateMatrixWorld(true);
  return { eye, parts, chassis };
}
const glassOf = (g: NonNullable<ReturnType<typeof findWindscreenGlass>>) => ({
  names: g.meshes.map((m) => m.name), fronts: g.side === THREE.FrontSide, origin: g.origin.toArray(), across: g.axisU.toArray(), up: g.axisV.toArray(), out: g.axisN.toArray(),
  reach: [g.uMin, g.uMax, g.vMin, g.vMax],
});
const cars = Array.from({ length: 50 }, (_v, n) => {
  const { eye, parts, chassis } = madeCar(false);
  if (n % 10 === 9) {
    // An open car
    chassis.children.filter((c) => /Front/.test(c.children[0].name)).forEach((c) => c.removeFromParent());
    parts.splice(0, parts.length, ...parts.filter((p) => !/Front/.test(p.name)));
  }
  chassis.position.set(0, 0, 0); chassis.quaternion.identity(); chassis.updateMatrixWorld(true);
  const g = findWindscreenGlass(chassis, eye);
  return { eye: eye.toArray(), parts, glass: g && glassOf(g), sides: findSideGlass(chassis, eye).map((s) => ({ name: s.mesh.name, fronts: s.side === THREE.FrontSide })) };
});

// The water, frame by frame
function hashOf(numbers: ArrayLike<number>, n: number, hash = 0x811c9dc5): number {
  const words = new Uint32Array(new Float32Array(Array.prototype.slice.call(numbers, 0, n)).buffer);
  for (const w of words) hash = Math.imul(hash ^ w, 0x01000193) >>> 0;
  return hash;
}
type Inside = {
  field: DropletField; visorField: DropletField; wetGrid: WetnessGrid; enabled: boolean; sideWet: number; sideSlide: number; sideStretch: number; pendingDt: number; mapDirty: boolean;
  wipe: THREE.Vector4; wiperDegNow: number; glass: ReturnType<typeof findWindscreenGlass>; modeNow: string; quality: string;
};
/** What happens in a drive, if it isn't left to chance */
type Script = (frame: number) => { rain: number; spray: number; wanted: number; dt: number; wipes: boolean };
function drive(classId: string, quality: "low" | "medium" | "high", frames: number, storm: number, script?: Script) {
  const { eye, chassis } = madeCar(true);
  const pass = new WindscreenWaterPass(new THREE.Scene());
  pass.setQuality(quality);
  const aspect = between(1.2, 2.4);
  pass.setSize(1000 * aspect, 1000);
  const inside = pass as unknown as Inside;
  const camera = new THREE.PerspectiveCamera(50, aspect, 0.05, 1000);
  const wipers: WindscreenWetState = { dropletDensity: 0, wiperPhase: 0, wiperMode: "off", wiperRestS: 0 };
  const open = classId === "f1";
  let mode: "off" | "windscreen" | "visor" = open ? "visor" : "windscreen";
  let rain = storm, spray = 0, speed = 0, wanted = 60, yaw = between(-3, 3), turning = 0;
  const rate = quality === "low" ? 40 : between(45, 150);
  const at = chassis.position;
  const out = [];
  for (let f = 0; f < frames; f++) {
    const dt = script ? script(f).dt : chance(0.01) ? 0 : chance(0.01) ? short(between(0.05, 0.3)) : short(between(0.8, 1.2) / rate);
    if (f > 300 && chance(0.004)) rain = chance(0.5) ? 0 : short(between(0, 1));
    if (chance(0.004)) spray = chance(0.7) ? 0 : short(between(0, 1));
    if (chance(0.01)) wanted = chance(0.3) ? 0 : between(0, 85);
    if (chance(0.02)) turning = between(-0.5, 0.5);
    const set = script?.(f);
    if (set) ({ rain, spray, wanted } = set);
    if (!script && chance(mode === "off" ? 0.03 : 0.006)) mode = mode === "off" ? (open ? "visor" : "windscreen") : "off";
    speed += Math.max(-12, Math.min(6, wanted - speed)) * dt;
    yaw += turning * dt;
    if (chance(0.002)) at.set(between(-400, 400), 0, between(-400, 400));
    at.x += Math.sin(yaw) * speed * dt;
    at.z += Math.cos(yaw) * speed * dt;
    at.set(short(at.x), short(at.y), short(at.z));
    const turned = new THREE.Quaternion().setFromEuler(new THREE.Euler(between(-0.03, 0.03), yaw, between(-0.03, 0.03), "YXZ"));
    chassis.quaternion.set(short(turned.x), short(turned.y), short(turned.z), short(turned.w));
    if (!set || set.wipes) stepWindscreenWipers(wipers, dt, rain, spray, speed);
    pass.update({ dt, rain, spray, mode, carId: idOf(classId), chassis, eye, camera, wiperPhase: wipers.wiperPhase, light: 0.5 });
    const field = inside.modeNow === "visor" ? inside.visorField : inside.field;
    const n = field.count;
    const some = n > 0 ? Math.floor(random() * n) : -1;
    let hash = 0x811c9dc5;
    for (const list of [field.x, field.y, field.r, field.vx, field.vy, field.pin]) hash = hashOf(list, n, hash);
    const packed = (inside.wetGrid as unknown as { data: Uint8Array }).data;
    // dt, rain, spray, phase, mode, place, turn; then whether there is water, how many drops, all of them as one number, one of
    // them, the film, its wettest, the sides, the time not stepped yet, whether the map changed, and the blade's stroke
    out.push([
      dt, rain, spray, wipers.wiperPhase, { off: 0, windscreen: 1, visor: 2 }[mode], ...at.toArray(), ...chassis.quaternion.toArray(),
      inside.enabled ? 1 : 0, n, hash, ...(some < 0 ? [0, 0, 0, 0] : [some, field.x[some], field.y[some], field.r[some]]),
      hashOf(packed, packed.length), inside.wetGrid.maxWet, inside.sideWet, inside.sideSlide, inside.sideStretch, inside.pendingDt,
      inside.enabled && inside.mapDirty ? 1 : 0, inside.wipe.x, inside.wipe.y, inside.wipe.z,
    ]);
  }
  const g = inside.glass;
  return { classId, quality, aspect, left: eye.x > 0.05, glass: g && glassOf(g), frames: out };
}
const drives = [drive("gt3", "high", 900, 1), drive("road", "high", 900, 0.6), drive("road", "medium", 500, 0.9), drive("classic", "low", 500, 0.8), drive("f1", "high", 700, 1)];

// What the web hands to the graphics card for it, after a second or so in the rain
type Shown = {
  dropAttr: THREE.BufferAttribute; stretchAttr: THREE.BufferAttribute; sky: THREE.Color;
  proxies: { mesh: THREE.Mesh }[]; sideProxies: { mesh: THREE.Mesh }[];
};
const looks = Array.from({ length: 24 }, (_v, n) => {
  const classId = n % 4 === 3 ? "f1" : oneOf(["gt3", "road"]);
  const { eye, chassis } = madeCar(false);
  const pass = new WindscreenWaterPass(new THREE.Scene());
  const quality = oneOf(["low", "medium", "high"] as const);
  pass.setQuality(quality);
  const aspect = short(between(1.2, 2.4));
  pass.setSize(1000 * aspect, 1000);
  const inside = pass as unknown as Inside;
  const camera = new THREE.PerspectiveCamera(short(between(30, 80)), aspect, 0.05, 1000);
  const place = [between(-50, 50), 0, between(-50, 50)].map(short);
  const turned = new THREE.Quaternion().setFromEuler(new THREE.Euler(between(-0.1, 0.1), between(-3, 3), between(-0.1, 0.1), "YXZ")).toArray().map(short);
  const light = short(between(-0.2, 1.2)), rain = short(between(0.3, 1)), speed = chance(0.3) ? 0 : short(between(5, 70));
  // Now and then he looks the other way
  const looksBack = n % 8 === 5;
  const has3dWiper = chance(0.3);
  const frames = 40 + Math.floor(random() * 40), dt = 1 / 60;
  const forwards = new THREE.Vector3(0, 0, 1).applyQuaternion(new THREE.Quaternion().fromArray(turned));
  const phases = [];
  const head = eye.toArray().map(short), gaze = [between(-0.2, 0.2), between(-0.3, 0.3), between(-0.1, 0.1)].map(short);
  for (let f = 0; f < frames; f++) {
    chassis.position.fromArray(place).addScaledVector(forwards, speed * dt * f);
    chassis.quaternion.fromArray(turned);
    chassis.updateMatrixWorld(true);
    camera.position.fromArray(head).applyMatrix4(chassis.matrixWorld);
    camera.quaternion.copy(chassis.quaternion).multiply(new THREE.Quaternion().setFromEuler(new THREE.Euler(gaze[0], gaze[1] + (looksBack ? 0 : Math.PI), gaze[2], "YXZ")));
    camera.updateMatrixWorld(true);
    phases.push(short((f / 45) % 1));
    pass.update({ dt, rain, spray: 0, mode: classId === "f1" ? "visor" : "windscreen", carId: idOf(classId), chassis, eye, camera, wiperPhase: phases[f], light, has3dWiper });
  }
  const shown = pass as unknown as Shown;
  const field = classId === "f1" ? inside.visorField : inside.field;
  const uniforms = (list: { mesh: THREE.Mesh }[]) => {
    const u = list.length ? (list[0].mesh.material as THREE.ShaderMaterial).uniforms : null;
    return u && Object.fromEntries(Object.entries(u).flatMap(([name, { value }]) =>
      typeof value === "number" ? [[name, [value]]] : value instanceof THREE.Vector2 || value instanceof THREE.Vector4 ? [[name, value.toArray()]] : []));
  };
  const some = Array.from({ length: Math.min(12, field.count) }, () => Math.floor(random() * field.count));
  return {
    classId, quality, aspect, fov: camera.fov, left: eye.x > 0.05, place, turned, light, rain, speed, has3dWiper, phases, looksBack,
    camera: camera.matrixWorld.toArray(), glass: inside.glass && glassOf(inside.glass), count: field.count, sky: shown.sky.toArray(),
    drops: some.map((i) => [i, ...Array.from(shown.dropAttr.array.slice(i * 4, i * 4 + 4)), ...Array.from(shown.stretchAttr.array.slice(i * 2, i * 2 + 2))]),
    windscreen: classId === "f1" ? null : uniforms(shown.proxies), side: classId === "f1" ? null : uniforms(shown.sideProxies),
  };
});

// What chance left out: a visor at speed; a windscreen that dries for half a minute, in less rain than counts; one that
// nothing wipes, on a car that stands and then creeps
const frame60 = 1 / 60;
drives.push(
  drive("f1", "high", 600, 1, (f) => ({ rain: 1, spray: f % 200 > 150 ? 0.6 : 0, wanted: f < 450 ? 85 : 20, dt: f < 60 ? 0.1 : 0.011, wipes: true })),
  drive("road", "medium", 900, 1, (f) => ({ rain: f < 150 ? 0.9 : 0.008, spray: f < 150 ? 0 : 0.015, wanted: f < 400 ? 0 : 4, dt: f < 150 ? frame60 : 0.045, wipes: f < 150 })),
  drive("gt3", "high", 900, 1, (f) => ({ rain: 1, spray: 0, wanted: f < 600 ? 0 : 12, dt: f % 3 ? 0.007 : 0.012, wipes: false })),
);
// The switch near where it changes its mind
switches.push(...Array.from({ length: 6 }, () => {
  const state: WindscreenWetState = { dropletDensity: 0, wiperPhase: 0, wiperMode: "off", wiperRestS: 0 };
  let rain = 0;
  return Array.from({ length: 700 }, () => {
    if (chance(0.06)) rain = chance(0.4) ? 0 : short(between(0.02, 1.1));
    const dt = short(between(0.004, 0.03));
    stepWindscreenWipers(state, dt, rain, 0, 0);
    return [dt, rain, 0, state.wiperPhase, state.wiperMode === "off" ? 0 : 1];
  });
}));
process.stdout.write(`${JSON.stringify({ switches, blades, drying, cars, drives, looks })}\n`);
