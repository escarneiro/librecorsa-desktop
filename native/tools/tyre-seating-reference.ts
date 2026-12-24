/**
 * How the web version seats a car's wheels on the road and shapes its tyres, for tests/tyre_seating_test.cpp and
 * tests/tyre_shape_test.cpp: updateCorners (src/lib/render/corner-rig.ts) with installTyreDeformation
 * (tyre-deformation.ts) on made-up cars, poses and roads, each a few pictures long, and some of each tyre's vertices as
 * deformTyreVertex (tyre-shape.ts) moves them.
 *
 * From the repository's root:
 *   npx tsx native/tools/tyre-seating-reference.ts > native/tests/tyre_seating_reference.json
 */
import * as THREE from "three";

const gradient = { addColorStop: () => {} };
(globalThis as unknown as { document: unknown }).document = {
  createElement: () => ({ width: 0, height: 0, getContext: () => ({ createRadialGradient: () => gradient, fillRect: () => {} }) }),
};
let nowMs = 1000;
performance.now = () => nowMs;

function mulberry32(seed: number): () => number {
  let a = seed >>> 0;
  return () => {
    a = (a + 0x6d2b79f5) >>> 0;
    let t = a;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
}
const random = mulberry32(20261227);
const chance = (p: number) => random() < p;
const between = (lo: number, hi: number) => lo + (hi - lo) * random();
const pick = <T>(from: readonly T[]): T => from[Math.floor(random() * from.length)];

/** A tyre turned on a lathe: bead, side, shoulder, tread */
function tyre(radius: number, halfWidth: number): THREE.BufferGeometry {
  const bead = radius * between(0.62, 0.78);
  const shoulder = bead + (radius - bead) * between(0.5, 0.8);
  const ring: [number, number][] = [
    [-halfWidth * 0.8, bead], [-halfWidth, 0.5 * (bead + shoulder)], [-halfWidth * 0.97, shoulder], [-halfWidth * 0.7, radius],
    [halfWidth * 0.7, radius], [halfWidth * 0.97, shoulder], [halfWidth, 0.5 * (bead + shoulder)], [halfWidth * 0.8, bead],
  ];
  const segments = 24;
  const positions: number[] = [];
  for (let s = 0; s < segments; s++)
    for (const [x, r] of ring) positions.push(x, r * Math.cos((2 * Math.PI * s) / segments), r * Math.sin((2 * Math.PI * s) / segments));
  const index: number[] = [];
  for (let s = 0; s < segments; s++)
    for (let k = 0; k + 1 < ring.length; k++) {
      const [a, b] = [s * ring.length + k, ((s + 1) % segments) * ring.length + k];
      index.push(a, a + 1, b, b, a + 1, b + 1);
    }
  const g = new THREE.BufferGeometry();
  g.setAttribute("position", new THREE.BufferAttribute(new Float32Array(positions), 3));
  g.setAttribute("normal", new THREE.BufferAttribute(new Float32Array(positions), 3));
  g.setIndex(index);
  return g;
}

const v3 = (v: { x: number; y: number; z: number }) => [v.x, v.y, v.z];
const v4 = (v: THREE.Vector4) => [v.x, v.y, v.z, v.w];

void (async () => {
  const { updateCorners } = await import("../../src/lib/render/corner-rig");
  const { installTyreDeformation } = await import("../../src/lib/render/tyre-deformation");
  const { deformTyreVertex, tyreProfileRadii } = await import("../../src/lib/render/tyre-shape");

  const cars = Array.from({ length: 50 }, () => {
    // A leaning plane with steps up and down across it, and an edge past which there is nothing
    const road = {
      height: between(-5, 5), alongX: between(-0.15, 0.15), alongZ: between(-0.15, 0.15), hasGround: chance(0.9),
      heading: between(-3, 3), wide: between(0.3, 2), offset: between(0, 2), step: pick([0, 0, 0.003, 0.02, 0.05, 0.12]), end: chance(0.2) ? between(0, 1.2) : 1e9,
    };
    const normal = new THREE.Vector3(-road.alongX, 1, -road.alongZ).normalize();
    const query = (x: number, z: number, maxY: number, out: { height: number; nx: number; ny: number; nz: number }) => {
      if (!road.hasGround) return false;
      const t = x * Math.cos(road.heading) + z * Math.sin(road.heading) + road.offset;
      if (t > road.end) return false;
      const height = road.height + road.alongX * x + road.alongZ * z + (Math.floor(t / road.wide) % 2 === 0 ? road.step : 0);
      if (height > maxY) return false;
      Object.assign(out, { height, nx: normal.x, ny: normal.y, nz: normal.z });
      return true;
    };
    const root = new THREE.Group();
    const mounts = { front: between(1.1, 1.5), rear: -between(1.1, 1.5), half: between(0.6, 0.85) };
    const swap = [1, 0, 3, 2]; // the port's order (LF, RF, LR, RR) in the web's (RF, LF, RR, LR)
    const wheels = Array.from({ length: 4 }, (_, i) => {
      const isFront = i < 2;
      const isLeft = i % 2 === 1;
      const radius = between(0.28, 0.36);
      const halfWidth = between(0.09, 0.17);
      const geometry = tyre(radius * between(0.98, 1.02), halfWidth);
      const mesh = new THREE.Mesh(geometry, new THREE.MeshStandardMaterial());
      const steer = new THREE.Group();
      steer.position.set((isLeft ? 1 : -1) * (mounts.half + between(-0.03, 0.03)), radius, (isFront ? mounts.front : mounts.rear) + between(-0.05, 0.05));
      const frame = new THREE.Group();
      frame.quaternion.setFromEuler(new THREE.Euler(0, (isLeft ? 0 : pick([0, Math.PI])) + between(-0.02, 0.02), between(-0.06, 0.06)));
      const spin = new THREE.Group();
      spin.add(mesh);
      frame.add(spin);
      steer.add(frame);
      root.add(steer);
      const handle = installTyreDeformation(mesh, { unloadedRadiusM: radius, halfWidthM: halfWidth, subdivide: false });
      const shader = { uniforms: {} as Record<string, { value: unknown }>, vertexShader: "", fragmentShader: "" };
      try {
        (handle.material.onBeforeCompile as unknown as (s: unknown) => void)(shader);
      } catch {
        // The shader's text is not there to be changed; its uniforms are
      }
      frame.updateMatrix();
      return {
        corner: { steer, spin, isFront, isLeft, restY: radius, tyre: handle }, uniforms: shader.uniforms, geometry, frame: [...frame.matrix.elements],
        radius, halfWidth, section: tyreProfileRadii(geometry, radius), x: steer.position.x, z: steer.position.z,
      };
    });
    const position = new THREE.Vector3(between(-3, 3), 0, between(-3, 3));
    position.y = road.height + road.alongX * position.x + road.alongZ * position.z + between(-0.02, 0.05);
    let rolled = wheels.map(() => between(-3, 3));
    const speeds = wheels.map(() => pick([0, between(0, 10), between(0, 250), -between(0, 20)]));
    const flat = chance(0.1);
    const pictures = Array.from({ length: 4 }, () => {
      const seconds = pick([0, 1 / 240, 1 / 60, 1 / 60, 1 / 30, 0.4]);
      nowMs += seconds * 1000;
      position.x += between(-0.1, 0.1);
      position.z += between(-0.1, 0.1);
      const quaternion = new THREE.Quaternion().setFromEuler(new THREE.Euler(between(-0.12, 0.12), between(-3, 3), between(-0.12, 0.12), "YXZ"));
      if (flat) quaternion.set(0, 0, 0, 1);
      const steer = between(-0.5, 0.5);
      rolled = rolled.map((r, i) => r + (chance(0.1) ? 0 : speeds[i] * seconds));
      const tyres = wheels.map((w) => {
        const up = Math.max(0.5, new THREE.Vector3(0, 1, 0).applyQuaternion(quaternion).y);
        const mount = new THREE.Vector3((w.corner.isLeft ? 1 : -1) * mounts.half, 0, w.corner.isFront ? mounts.front : mounts.rear);
        const at = mount.clone().applyQuaternion(quaternion).add(position);
        const bottom = (road.height + road.alongX * at.x + road.alongZ * at.z - at.y) / up;
        const own = w.radius + between(-0.01, 0.01);
        const pressed = pick([0, between(0, 0.005), between(0, 0.03), 0.09]);
        return {
          contactInCar: { x: mount.x, y: bottom, z: mount.z }, hubInCar: { x: mount.x, y: bottom + own - pressed + pick([0, 0, between(0, 0.1)]), z: mount.z }, hubRateInCarMs: between(-1, 1),
          loadedRadiusM: own - pressed, verticalDeflectionM: pressed, lateralForceN: 0, camberRad: 0, onRoad: pressed > 0,
          carcassDeflectionXM: between(-0.03, 0.03), carcassDeflectionYM: between(-0.03, 0.03), spinRad: 0, spinVelRadS: 0,
        };
      });
      tyres.forEach((t, i) => Object.assign(t, { spinRad: rolled[i], spinVelRadS: speeds[i] }));
      const leadS = between(0, 0.02);
      const seating = { tyres: tyres as never, ground: { query } as never, position, quaternion, hubs: true, leadS, timeS: nowMs / 1000 };
      updateCorners(wheels.map((w) => w.corner) as never, steer, 0, seating);
      const drawn = swap.map((i) => {
        const { corner, uniforms, geometry } = wheels[i];
        const u = uniforms as Record<string, { value: never }>;
        const shadow = (corner as unknown as { shadow: THREE.Mesh }).shadow;
        shadow.updateMatrix();
        const at = geometry.getAttribute("position");
        const patch = v3(u.uPatch.value);
        return {
          steer: corner.steer.rotation.y, spin: corner.spin.rotation.x, hub: corner.steer.position.y,
          turn: [u.uSpinAngle.value, u.uDeflection.value, u.uWindup.value, patch[2]],
          section: [...v3(u.uTyreProfile.value), patch[0]], lean: [...v3(u.uLean.value), patch[1]], road: v4(u.uRoadPlane.value),
          across: [v4(u.uAcrossNeg.value), v4(u.uAcrossPos.value), v4(u.uAcrossEnds.value)],
          along: [v4(u.uAlongNeg.value), v4(u.uAlongPos.value), v4(u.uAlongEnds.value)],
          patch: shadow.visible ? { place: [...shadow.matrix.elements], darkness: (shadow.material as THREE.MeshBasicMaterial).opacity } : null,
          vertices: Array.from({ length: 5 }, () => {
            const k = Math.floor(random() * at.count);
            const p = new THREE.Vector3().fromBufferAttribute(at, k).multiplyScalar(between(0.97, 1.0));
            const n = new THREE.Vector3(between(-1, 1), between(-1, 1), between(-1, 1)).normalize();
            const d = deformTyreVertex(uniforms, p, n);
            return [...v3(p), ...v3(n), ...v3(d.p), ...v3(d.n)];
          }),
        };
      });
      return {
        seconds, position: v3(position), turn: quaternion.toArray(), lead: leadS,
        tyres: swap.map((i) => {
          const t = tyres[i];
          return {
            hub: v3(t.hubInCar), hubSpeed: t.hubRateInCarMs, foot: v3(t.contactInCar), radius: t.loadedRadiusM + Math.max(0, t.verticalDeflectionM), pressed: t.verticalDeflectionM,
            onRoad: t.onRoad, along: t.carcassDeflectionXM, sideways: t.carcassDeflectionYM, spin: rolled[i], spinSpeed: speeds[i],
          };
        }),
        drawn,
      };
    });
    return {
      road: { ...road, normal: v3(normal) },
      wheels: swap.map((i) => {
        const w = wheels[i];
        return { x: w.x, z: w.z, frame: w.frame, radius: w.radius, halfWidth: w.halfWidth, section: [w.section.beadM, w.section.shoulderM, w.section.outerM] };
      }),
      pictures,
    };
  });
  process.stdout.write(JSON.stringify(cars, (_, v) => (typeof v === "number" ? Number(v.toPrecision(12)) : v)) + "\n");
})();
