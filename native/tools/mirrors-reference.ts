/**
 * What the web version's mirrors show and when, for tests/mirrors_test.cpp, tests/mirror_clock_test.cpp and
 * tests/hud_mirror_test.cpp: the glass of made-up cars and the rear view fitted to it (render/mirror-reflection.ts,
 * render/wing-mirrors.ts), how often that is drawn (render/mirror-clock.ts), and the HUD's mirror
 * (render/virtual-mirror.ts, render/virtual-mirror-auto.ts).
 *
 * From the repository's root:
 *   npx tsx native/tools/mirrors-reference.ts > native/tests/mirrors_reference.json
 */
import * as THREE from "three";
import { CAMERA_MODES, chaseOutsideMirrors, isChaseCameraMode } from "../../src/lib/render/camera-modes";
import { MirrorClock } from "../../src/lib/render/mirror-clock";
import { fitMirrorView, mirrorLookup, reflectingGeometry } from "../../src/lib/render/mirror-reflection";
import { virtualMirrorRect } from "../../src/lib/render/virtual-mirror";
import { virtualMirrorWanted } from "../../src/lib/render/virtual-mirror-auto";
import { createMirrorOffMaterial, WingMirrors } from "../../src/lib/render/wing-mirrors";
import type { CameraMode } from "../../src/types/f1";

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
const oneOf = <T>(list: readonly T[]) => list[Math.floor(random() * list.length)];

/** A pane of `nx` by `ny` squares round `at`, turned, a little uneven; both its sides if `double` */
function pane(at: THREE.Vector3, wide: number, tall: number, yaw: number, pitch: number, double: boolean): number[] {
  const nx = 1 + Math.floor(random() * 3), ny = 1 + Math.floor(random() * 2);
  const turn = new THREE.Matrix4().makeRotationFromEuler(new THREE.Euler(pitch, yaw, 0, "YXZ")).setPosition(at);
  const bulge = chance(0.3) ? between(0, 0.004) : 0;
  const p = (i: number, j: number) =>
    new THREE.Vector3((i / nx - 0.5) * wide, (j / ny - 0.5) * tall, bulge * Math.sin((3 * i) / nx)).applyMatrix4(turn).toArray();
  const out: number[] = [];
  for (let i = 0; i < nx; i++)
    for (let j = 0; j < ny; j++) {
      const [q, r, s, t] = [p(i, j), p(i + 1, j), p(i + 1, j + 1), p(i, j + 1)];
      out.push(...q, ...r, ...s, ...q, ...s, ...t);
      if (double) out.push(...q, ...s, ...r, ...q, ...t, ...s);
    }
  return out;
}

const v3 = (v: THREE.Vector3) => v.toArray();
const cars = Array.from({ length: 60 }, (_, n) => {
  const eye = new THREE.Vector3(chance(0.2) ? 0 : between(-0.45, 0.45), between(0.6, 1.3), between(-0.8, 0.3));
  // Glass faces backwards, towards the driver: a pane's own front is +z, so half a turn and some
  const side = (x: number) =>
    pane(new THREE.Vector3(x, eye.y + between(-0.25, 0.15), eye.z + between(0.3, 0.9)), between(0.1, 0.25), between(0.05, 0.14),
      Math.PI + Math.sign(x) * between(-0.2, 0.7), chance(0.4) ? 0 : between(-0.25, 0.25), chance(0.3));
  const left = side(between(0.5, 1));
  const right = side(-between(0.5, 1));
  const middle = pane(new THREE.Vector3(between(-0.12, 0.12), eye.y + between(0.05, 0.2), eye.z + between(0.3, 0.6)), 0.22, 0.06,
    Math.PI + between(-0.5, 0.5), between(-0.2, 0.2), false);
  // Edge-on, in line with the eye: it reflects nothing
  const edge = pane(new THREE.Vector3(0.6, eye.y, eye.z + 0.5), 0.1, 0.1, Math.atan2(0.6 - eye.x, 0.5) + Math.PI / 2, 0, false);
  const kind = n % 5;
  const meshes = kind === 0 ? [[...left, ...right]] : kind === 1 ? [left, right, middle] : kind === 2 ? [middle] : kind === 3 ? [left, edge, middle] : [right, [...middle, ...edge]];
  const surfaces = meshes.flatMap((list) => {
    const mesh = new THREE.Mesh(new THREE.BufferGeometry().setAttribute("position", new THREE.BufferAttribute(new Float32Array(list), 3)));
    const built = reflectingGeometry(mesh, new THREE.Matrix4(), eye);
    return built ? [built] : [];
  });
  const view = fitMirrorView(surfaces, eye);
  if (!view) throw new Error("a car without a view");
  const islands = surfaces.flatMap((s) => s.islands);
  const looks = surfaces.flatMap((s) => s.islands.flatMap((i) => {
    if (!i.normal) return [];
    const p = new THREE.Vector3().fromArray(s.model as unknown as number[], i.tris[0] * 9);
    const at = mirrorLookup(p, i.normal, eye, view.camera);
    return [{ p: v3(p), n: v3(i.normal), at: at ? at.toArray() : null }];
  }));

  // Which of its glass is seen, from cameras round and in it (`WingMirrors.inView` on an object with what it reads)
  const live = islands.filter((i) => i.normal);
  const root = new THREE.Object3D();
  root.position.set(between(-500, 500), between(-5, 20), between(-500, 500));
  root.quaternion.setFromEuler(new THREE.Euler(between(-0.1, 0.1), between(-3, 3), between(-0.1, 0.1), "YXZ"));
  root.updateMatrixWorld(true);
  const self = {
    found: true, islands: live, viewProj: new THREE.Matrix4(), frustum: new THREE.Frustum(), camWorld: new THREE.Vector3(),
    carModelRoot: root, islandCentre: new THREE.Vector3(), islandNormal: new THREE.Vector3(), sphere: new THREE.Sphere(),
  };
  const seen = Array.from({ length: 40 }, (_, k) => {
    const fov = between(25, 90), aspect = between(0.6, 2.4), tall = oneOf([200, 600, 1080, 2160]);
    const camera = new THREE.PerspectiveCamera(fov, aspect, 0.05, 20000);
    const inside = k % 3 !== 0;
    const at = inside
      ? eye.clone().add(new THREE.Vector3(between(-0.1, 0.1), between(-0.1, 0.1), between(-0.3, 0.1)))
      : new THREE.Vector3(between(-3, 3), between(0.5, 3), between(-9, k % 2 ? 6 : -3));
    const target = oneOf(live).centre.clone().add(new THREE.Vector3(between(-1, 1), between(-0.6, 0.6), between(-0.4, 0.4)));
    camera.position.copy(at).applyMatrix4(root.matrixWorld);
    camera.lookAt(target.applyMatrix4(root.matrixWorld));
    camera.updateMatrixWorld(true);
    const inView = (framed: boolean) => (WingMirrors.prototype.inView as (this: unknown, c: THREE.Camera, h: number, f: boolean) => boolean).call(self, camera, tall, framed);
    return { fov, aspect, tall, world: camera.matrixWorld.toArray(), any: inView(false), framed: inView(true) };
  });

  return {
    eye: v3(eye),
    meshes: meshes.map((m) => Array.from(new Float32Array(m))),
    islands: islands.map((i) => ({ tris: i.tris, normal: i.normal ? v3(i.normal) : null, centre: v3(i.centre), area: i.area, radius: i.radius })),
    view: { ...view, camera: v3(view.camera) },
    // As WingMirrors has it
    coversSides: live.some((i) => Math.abs(i.centre.x) > 0.25),
    looks,
    body: root.matrixWorld.toArray(),
    seen,
  };
});

const clocks = Array.from({ length: 12 }, () => {
  const clock = new MirrorClock();
  let base = between(4, 45);
  return Array.from({ length: 400 }, () => {
    if (chance(0.01)) base = between(4, 45);
    const ms = chance(0.02) ? between(60, 400) : chance(0.01) ? 0 : base * between(0.8, 1.2);
    return [ms, clock.tick(ms) ? 1 : 0];
  });
});

const off = createMirrorOffMaterial();
const choices = ["auto", "always", "off"] as const;
process.stdout.write(JSON.stringify({
  cars,
  clocks,
  rects: Array.from({ length: 60 }, (_, i) => 640 + i * 41 + (i % 3) * 0.5).map((w) => [w, virtualMirrorRect(w, 900)]),
  views: Object.fromEntries((Object.keys(CAMERA_MODES) as CameraMode[]).map((mode) => {
    const m = CAMERA_MODES[mode];
    return [mode, {
      mirrorsInShot: m.mirrorsInShot,
      // On High, and below
      outside: [true, false].map((high) => m.outsideMirrorsInShot && (chaseOutsideMirrors(high ? "high" : "medium") || !isChaseCameraMode(mode))),
      wanted: choices.map((setting) => [false, true].map((carMirrorsCoverSides) => [false, true].map((racing) => [0, 2].map((peersOnTrack) =>
        virtualMirrorWanted({ view: m.virtualMirror, setting, carMirrorsCoverSides, racing, peersOnTrack }))))),
    }];
  })),
  off: { color: off.color.toArray(), metalness: off.metalness, roughness: off.roughness, reflection: off.envMapIntensity, doubleSided: off.side === THREE.DoubleSide },
}));
