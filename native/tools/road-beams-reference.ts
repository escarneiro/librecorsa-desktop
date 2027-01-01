/**
 * Which of the other cars' headlight beams the web's circuit is lit by (src/lib/render/opponent-beams.ts) out of made-up
 * ones around made-up eyes, for `tests/road_beams_test.cpp` to compare the port's with.
 *
 * Run on upstream's code, from the root of a checkout of its main with this file in its `native/tools/`:
 *
 *   npx tsx native/tools/road-beams-reference.ts > native/tests/road_beams_reference.json
 */
import * as THREE from "three";
import { BEAM_CULL_M, CONE_OUTER_RAD, CONE_PENUMBRA, createOpponentBeams, MAX_BEAMS } from "../../src/lib/render/opponent-beams";
import type { HeadlightBeam } from "../../src/lib/render/car-headlights";

let seed = 20261230;
const random = () => {
  // mulberry32
  seed = (seed + 0x6d2b79f5) | 0;
  let t = Math.imul(seed ^ (seed >>> 15), 1 | seed);
  t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
};
const within = (lo: number, hi: number) => lo + (hi - lo) * random();
const chance = (p: number) => random() < p;
const place = (far: number) => new THREE.Vector3(within(-far, far), within(0, 4), within(-far, far));

type Uniforms = Record<"uLcBeamPos" | "uLcBeamDir" | "uLcBeamColor" | "uLcBeamCone", { value: never }>;
const picks = [];
const look: Record<string, unknown> = {};
for (const quality of ["low", "medium", "high"] as const) {
  // The circuit, and what its shader reads
  const material = new THREE.MeshStandardMaterial();
  const beams = createOpponentBeams(new THREE.Mesh(new THREE.BufferGeometry(), material), MAX_BEAMS[quality]);
  const shader = { uniforms: {} as Uniforms, vertexShader: THREE.ShaderLib.standard.vertexShader, fragmentShader: THREE.ShaderLib.standard.fragmentShader };
  material.onBeforeCompile(shader as never, null as never);
  const at = shader.uniforms.uLcBeamPos.value as THREE.Vector4[];
  const aim = shader.uniforms.uLcBeamDir.value as THREE.Vector4[];
  look[quality] = {
    most: MAX_BEAMS[quality], shaped: shader.fragmentShader.includes("lcLowBeamLite( dot("),
    colour: (shader.uniforms.uLcBeamColor.value as THREE.Color).toArray(), cone: (shader.uniforms.uLcBeamCone.value as THREE.Vector2).toArray(),
  };
  for (let i = 0; i < 80; i++) {
    const far = chance(0.3) ? 30 : 260;
    const eye = place(far);
    const all: HeadlightBeam[] = Array.from({ length: Math.floor(within(0, 20)) }, () => ({
      pos: chance(0.05) ? eye.clone().add(new THREE.Vector3(BEAM_CULL_M, 0, 0)) : place(far), dir: place(1).subScalar(0.5).normalize(),
      intensity: chance(0.1) ? 0 : within(10, 900), range: chance(0.05) ? 0.5 : within(40, 400),
    }));
    beams.update(all, all.length, eye);
    picks.push({
      quality, eye: eye.toArray(), beams: all.map((b) => ({ at: b.pos.toArray(), aim: b.dir.toArray(), strength: b.intensity, range: b.range })),
      // What gives no light is left out of both
      shown: at.map((p, k) => [...p.toArray(), ...aim[k].toArray()]).filter((b) => b[3] > 0),
    });
  }
}
process.stdout.write(`${JSON.stringify({ look, cone: [Math.cos(CONE_OUTER_RAD), Math.cos(CONE_OUTER_RAD * (1 - CONE_PENUMBRA))], picks })}\n`);
