/**
 * Where the web version's driving cameras are and what shakes them, for tests/driving_camera_test.cpp: the places on
 * made-up cars (src/lib/ported-car-model.ts, read from its source as it isn't exported, and render/onboard-views.ts)
 * and the camera of each view (render/camera-rig.ts, with the player's shake from render/camera-feel.ts) on made-up
 * drives over bumps and kerbs.
 *
 * From the repository's root:
 *   npx tsx native/tools/driving-camera-reference.ts > native/tests/driving_camera_reference.json
 */
import { transformSync } from "esbuild";
import { readFileSync } from "node:fs";
import { join } from "node:path";
import * as THREE from "three";
import { cameraFeelFrame, NO_CAMERA_FEEL } from "../../src/lib/render/camera-feel";
import { cabinExposureFor, CAMERA_CYCLE, CAMERA_MODES, nextCameraMode } from "../../src/lib/render/camera-modes";
import { CameraRig, type CameraRigFrame } from "../../src/lib/render/camera-rig";
import { OnboardViews } from "../../src/lib/render/onboard-views";
import { getActiveTrackData, setActiveTrack, type RawTrackJson } from "../../src/lib/track-data";
import type { CameraMode } from "../../src/types/f1";

let a = 20261229;
function random(): number {
  a = (a + 0x6d2b79f5) >>> 0;
  let t = a;
  t = Math.imul(t ^ (t >>> 15), t | 1);
  t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
  return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
}
const chance = (p: number) => random() < p;
const between = (lo: number, hi: number) => lo + (hi - lo) * random();

const MODES: CameraMode[] = ["cockpit", "dash", "tv_pod", "cockpit_shoulder", "nose", "chase_close", "chase", "chase_far", "chase_low", "helicopter"];
const ON_CAR = MODES.slice(0, 5);

// ---- The places on a car
const source = readFileSync(join(process.cwd(), "src/lib/ported-car-model.ts"), "utf8");
const from = source.indexOf("const cams = { ...extras.cameras };");
const to = source.indexOf("if (options.opponent) disableCarCastShadow(standInHelmet.group);");
const keys = /const CAMERA_KEYS[^=]*= (\[[^\]]*\])/.exec(source);
if (from < 0 || to < from || !keys) throw new Error("the anchors aren't placed there any more");
const code = transformSync(`function anchorsOf(extras: any, driverNode: any, bodyOffset: any) {
  let cameraAnchors: any, standInHelmet: any;
  const options: any = {}, url = "", TCAM_CLEAR_OF_AERIALS: any = {}, cameraFit = null, CAMERA_KEYS = ${keys[1]};
  const bodyGroup = { add() {} }, createDriverHelmet = () => ({ group: new THREE.Group() });
  ${source.slice(from, to)} }
  return cameraAnchors;
}`, { loader: "ts" }).code;
const anchorsOf = new Function("THREE", `${code}; return anchorsOf;`)(THREE);

const views = new OnboardViews();
const cars = Array.from({ length: 40 }, () => {
  const side = chance(0.2) ? between(-0.1, 0.1) : between(-0.45, 0.45);
  const eye = [side, between(0.5, 1.3), between(-0.9, 0.3)];
  const place = (pos: number[]) => ({ pos, pitchDeg: between(-12, 4), fov: chance(0.2) ? between(12, 118) : between(45, 75) });
  const cameras: Record<string, unknown> = {
    cockpit: place(eye),
    tcam: place([0, eye[1] + 0.5, eye[2] - 0.1]),
    dash: place([eye[0], eye[1], eye[2] + 0.7]),
    bumper: place([0, 0.7, 2.2]),
  };
  if (chance(0.3)) cameras.shoulder = place([eye[0], eye[1] + 0.3, eye[2] - 0.4]);
  const driver = chance(0.5);
  const drop = chance(0.3) ? 0 : between(-0.03, 0.08);
  const anchors = anchorsOf({ cameras }, driver ? {} : null, new THREE.Vector3(0, -drop, 0));
  const eyes = Object.fromEntries(ON_CAR.map((mode) => {
    const at = views.resolve(anchors, mode, "mod:test/car" as never, undefined)!;
    // The nose keeps the model's own field of view
    const fov = CAMERA_MODES[mode].playerFov ? Math.min(90, Math.max(25, at.fovDeg)) : at.fovDeg;
    return [mode, [...at.pos.toArray(), at.pitchRad, fov]];
  }));
  return { cameras, driver, drop, eyes };
});

// ---- Their cameras while driving
setActiveTrack("test_pad", JSON.parse(readFileSync("test-content/tracks/test_pad/track_data.json", "utf8")) as RawTrackJson);
const track = getActiveTrackData(1200);
const drives = Array.from({ length: 5 }, (_, d) => {
  const wanted = { speedFov: d === 0 ? 0 : random(), vignette: 0, radialBlur: 0, shake: d === 0 ? 0 : d === 1 ? 1 : random(), outside: d !== 2 };
  const car = cars[d];
  const eyes = Object.fromEntries(ON_CAR.map((mode) => {
    const [x, y, z, pitchRad, fovDeg] = car.eyes[mode];
    return [mode, { pos: new THREE.Vector3(x, y, z), pitchRad, fovDeg }];
  }));
  const shape = { wheelbaseM: between(2.3, 3.4), cgHeightM: between(0.25, 0.7) };
  // One for each view, and one that goes from view to view
  const rigs = [...MODES, null].map((mode) => {
    const camera = new THREE.PerspectiveCamera(60, 1.7, 0.12, 5000);
    return { mode, camera, rig: new CameraRig(camera, track) };
  });
  let roaming: CameraMode = "chase";
  const position = new THREE.Vector3(between(-50, 50), 3, between(-50, 50));
  const chassis = new THREE.Group();
  let nowMs = 0;
  let kerb: [boolean, boolean] = [false, false];
  const at = between(0, 9);
  const frames = Array.from({ length: 110 }, (_, i) => {
    const t = i / 60 + at;
    const dt = chance(0.04) ? 0 : chance(0.04) ? between(0.05, 0.3) : between(0.004, 0.034);
    nowMs += dt * 1000;
    const speed = i < 8 ? 0 : Math.min(95, i * between(0.9, 1.1));
    const yaw = 0.8 * Math.sin(t * 0.9);
    const turn = new THREE.Quaternion().setFromEuler(new THREE.Euler(0.12 * Math.sin(t * 2), yaw, 0.5 * Math.sin(t * 0.7), "YXZ"));
    const velocity = new THREE.Vector3(Math.sin(yaw - 0.05) * speed, 2 * Math.sin(t * 2), Math.cos(yaw - 0.05) * speed);
    position.addScaledVector(velocity, dt);
    if (i === 70) position.x += 300;
    if (chance(0.15)) kerb = [chance(0.4), chance(0.4)];
    if (chance(0.08)) roaming = MODES[Math.floor(random() * MODES.length)];
    if (i === 90) for (const r of rigs) r.rig.reset();
    const rough = chance(0.2) ? 25 : 4;
    const telemetry = {
      suspensionTravelMm: [0, 1, 2, 3].map((k) => Math.round((8 * Math.sin(t * 9 + k) + between(-rough, rough)) * 100) / 100),
      onKerbLeft: kerb[0],
      onKerbRight: kerb[1],
      speedKmh: Math.max(0, speed * 3.6 + between(-1, 1)),
      longitudinalG: Math.sin(t * 3),
      lateralG: 1.5 * Math.sin(t * 1.3),
      verticalG: 1 + 0.6 * Math.sin(t * 9),
      manualOverrideActive: false,
    };
    const physics = { telemetry, worldQuaternion: turn, worldPosition: position.clone(), ...shape, rideHeightOffsetM: 0, pitchRad: 0, rollRad: 0, vxMs: speed, vyMs: 0, yawRateRadS: 0, sMeters: 0, lateralOffsetM: 0 };
    chassis.position.copy(position);
    chassis.quaternion.copy(turn);
    const seen = rigs.map(({ mode, camera, rig }) => {
      const shown = mode ?? roaming;
      const feel = cameraFeelFrame(wanted, { mode: shown, speedKmh: telemetry.speedKmh, inVr: false, triple: false, menu: false }, { ...NO_CAMERA_FEEL });
      rig.update({
        dt, nowMs, mode: shown, car: physics, carPos: position.clone(), carVelocity: velocity, anchor: eyes[shown] ?? null, chassis,
        onboardFovShift: 0, headMovement: "static", driving: true, inVr: false, menu: null, feel,
      } as unknown as CameraRigFrame);
      return [...camera.position.toArray(), ...camera.quaternion.toArray(), camera.fov];
    });
    return {
      dt, roaming, reset: i === 90, position: position.toArray(), turn: turn.toArray(), velocity: velocity.toArray(),
      g: [telemetry.longitudinalG, telemetry.lateralG, telemetry.verticalG], travels: telemetry.suspensionTravelMm, kerb: [...kerb],
      kmh: telemetry.speedKmh, seen,
    };
  });
  return { car: d, wanted, wheelbase: shape.wheelbaseM, gravityHeight: shape.cgHeightM, frames };
});

const exposures = MODES.map((mode) => ({ mode, closed: cabinExposureFor(mode, true), open: cabinExposureFor(mode, false) }));
const after = Object.fromEntries([...CAMERA_CYCLE, "chase_low" as const, "helicopter" as const].map((mode) => [mode, nextCameraMode(mode)]));
console.log(JSON.stringify({ modes: MODES, cars, drives, exposures, after }, (_, v) => (typeof v === "number" ? Number(v.toPrecision(13)) : v)));
