/**
 * Which lamps and beams the web's wet road shows (src/lib/render/wet-road-lamps.ts) out of made-up ones around made-up
 * eyes, for `tests/wet_road_test.cpp` to compare the port's with.
 *
 * Run on upstream's code, from the root of a checkout of its main with this file in its `native/tools/`:
 *
 *   npx tsx native/tools/wet-road-reference.ts > native/tests/wet_road_reference.json
 */
import * as THREE from "three";
import {
  makeWetLamp, pickWetRoadBeams, pickWetRoadLamps, wetBeamUniforms, wetLampUniforms, WET_BEAMS_BY_QUALITY, WET_LAMPS_BY_QUALITY,
  type WetBeam, type WetLamp,
} from "../../src/lib/render/wet-road-lamps";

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
const place = (far: number) => new THREE.Vector3(within(-far, far), within(0, 4), within(-far, far));

const picks = [];
for (let i = 0; i < 240; i++) {
  const quality = (["low", "medium", "high"] as const)[i % 3];
  const far = chance(0.3) ? 6 : 130;
  const eye = place(far);
  // Half of what is aimed is aimed about at the eye
  const aimFrom = (at: THREE.Vector3) => (chance(0.5) ? eye.clone().sub(at).normalize().add(place(1)) : place(1).subScalar(0.5)).normalize();
  const lamps: WetLamp[] = Array.from({ length: Math.floor(within(0, 16)) }, () => {
    const lamp = makeWetLamp();
    lamp.pos.copy(place(far));
    lamp.color.setRGB(within(0, 2), within(0, 2), within(0, 2)).multiplyScalar(chance(0.1) ? 0 : 1);
    lamp.radiusM = within(0, 0.3) * (chance(0.2) ? 0.1 : 1);
    if (chance(0.4)) {
      lamp.dir = aimFrom(lamp.pos);
      lamp.coneCos = within(0, 1);
    }
    return lamp;
  });
  const beams: WetBeam[] = Array.from({ length: Math.floor(within(0, 9)) }, () => {
    const pos = place(far);
    return { pos, dir: aimFrom(pos), intensity: chance(0.1) ? 0 : within(10, 900), range: within(40, 400) };
  });
  const night = chance(0.3) ? 0 : chance(0.4) ? 1 : random();
  const shownLamps = pickWetRoadLamps(lamps, lamps.length, eye, WET_LAMPS_BY_QUALITY[quality], true);
  const shownBeams = pickWetRoadBeams(beams, beams.length, eye, WET_BEAMS_BY_QUALITY[quality], true, 0.15 + (1 - 0.15) * night);
  picks.push({
    quality, eye: eye.toArray(), night,
    lamps: lamps.map((l) => ({ at: l.pos.toArray(), light: l.color.toArray(), radius: l.radiusM, aim: l.dir?.toArray() ?? null, edge: l.coneCos })),
    beams: beams.map((b) => ({ at: b.pos.toArray(), aim: b.dir.toArray(), strength: b.intensity, range: b.range })),
    shownLamps: wetLampUniforms.uWetLampPos.value.slice(0, shownLamps).map((p, s) => [
      ...p.toArray(), ...wetLampUniforms.uWetLampColor.value[s].toArray(), ...wetLampUniforms.uWetLampDir.value[s].toArray(),
    ]),
    shownBeams: wetBeamUniforms.uWetBeamPos.value.slice(0, shownBeams).map((p, s) => [...p.toArray(), ...wetBeamUniforms.uWetBeamDir.value[s].toArray()]),
  });
}
process.stdout.write(`${JSON.stringify(picks)}\n`);
