/**
 * Where the web version's driving cameras are and what shakes them, for tests/driving_camera_test.cpp: the places on
 * made-up cars (src/lib/ported-car-model.ts, read from its source as it isn't exported, and render/onboard-views.ts)
 * and the camera of each view (render/camera-rig.ts, with the player's shake from render/camera-feel.ts) on made-up
 * drives over bumps and kerbs, with the head fixed to the car, on its neck, with the helmet camera and looking around
 * (render/head-motion.ts); and the player's own seat (settings/camera-nudges.ts).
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
import { nudgeOf, parseCameraNudges, stepNudge, type CameraNudges, type NudgeView } from "../../src/lib/settings/camera-nudges";
import { clampFov } from "../../src/lib/settings/player-settings";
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

const MODES: CameraMode[] = ["cockpit", "dash", "tv_pod", "cockpit_shoulder", "nose", "chase_close", "chase", "chase_far", "chase_low", "helicopter", "tv_side"];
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

const CAR = "mod:test/car";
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
  const seen = (nudges: CameraNudges | undefined, wider: number) => Object.fromEntries(ON_CAR.map((mode) => {
    const at = views.resolve(anchors, mode, CAR as never, nudges)!;
    // The nose keeps the model's own field of view
    const fov = CAMERA_MODES[mode].playerFov ? clampFov(at.fovDeg + wider) : at.fovDeg;
    return [mode, [...at.pos.toArray(), at.pitchRad, fov]];
  }));
  // The player's own seat and field of view (camera-rig.ts's onboardFovShift)
  const seat = () => ({ fwd: between(-0.4, 0.4), up: between(-0.4, 0.4), right: between(-0.4, 0.4), tiltDeg: between(-24, 24), fovDeg: between(-36, 36) });
  const nudges = parseCameraNudges({ [CAR]: { cockpit: seat(), dash: seat() } });
  const wider = chance(0.3) ? 0 : Math.round(between(-30, 30));
  return { cameras, driver, drop, eyes: seen(undefined, 0), seat: nudges[CAR], wider, seated: seen(nudges, wider) };
});

// ---- Seats moved step by step, past their ends too, and put back
const moved = Array.from({ length: 30 }, () => {
  let nudges: CameraNudges = {};
  const steps: unknown[] = [];
  const way = { fwd: between(-1, 1), up: between(-1, 1), right: between(-1, 1), tiltDeg: between(-1, 1), fovDeg: between(-1, 1) };
  for (let i = 0; i < 150; i++) {
    const view: NudgeView = chance(0.5) ? "cockpit" : "dash";
    const key = (["fwd", "up", "right", "tiltDeg", "fovDeg"] as const)[Math.floor(random() * 5)];
    const size = { fwd: 0.01, up: 0.01, right: 0.01, tiltDeg: 0.5, fovDeg: 1 }[key] * (chance(0.4) ? between(0, 15) : 1);
    const step = chance(0.01) ? null : { [key]: (random() < 0.5 + way[key] / 2 ? 1 : -1) * size };
    nudges = stepNudge(nudges, CAR, view, step);
    steps.push([view, step, nudgeOf(nudges, CAR, view)]);
  }
  return steps;
});

// ---- Their cameras while driving
setActiveTrack("test_pad", JSON.parse(readFileSync("test-content/tracks/test_pad/track_data.json", "utf8")) as RawTrackJson);
const track = getActiveTrackData(1200);
const drives = Array.from({ length: 12 }, (_, d) => {
  // The first with the head fixed to the car, then on its neck, then with the helmet camera, in open cars too
  const head = { natural: d >= 4, helmet: d >= 7 ? [1, 0.1, 1.5, between(0.3, 1.4), 1][d - 7] : null, open: d >= 9 };
  const wanted = { speedFov: d === 0 ? 0 : random(), vignette: 0, radialBlur: 0, shake: d === 0 ? 0 : d === 1 ? 1 : random(), outside: d !== 2 };
  const car = cars[d];
  const eyes = Object.fromEntries(ON_CAR.map((mode) => {
    const [x, y, z, pitchRad, fovDeg] = car.eyes[mode];
    return [mode, { pos: new THREE.Vector3(x, y, z), pitchRad, fovDeg }];
  }));
  const shape = { wheelbaseM: between(2.3, 3.4), cgHeightM: between(0.25, 0.7) };
  // One for each view, and one that goes from view to view
  // The road ahead is made up as well
  const ahead = new THREE.Vector3();
  // (The later drives are about the head: its own views, one beside them, and the one that goes round)
  const modes: CameraMode[] = d < 5 ? MODES : ["cockpit", "cockpit_shoulder", "dash"];
  const rigs = [...modes, null].map((mode) => {
    const camera = new THREE.PerspectiveCamera(60, 1.7, 0.12, 5000);
    const road = Object.create(track);
    const rig = new CameraRig(camera, road);
    road.getSampleAtDistance = () => ({ position: ahead });
    return { mode, camera, rig };
  });
  const bend = between(0.3, 1.5);
  let still = 0;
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
    // (One creeps, one goes faster than the air in the cockpit gets louder)
    const speed = i < 8 ? 0 : d === 5 ? Math.min(8, i * 0.2) : Math.min(d === 10 ? 125 : 95, i * between(0.9, 1.1) * (d === 10 ? 2 : 1));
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
      longitudinalG: (d >= 7 ? 5 : 1) * Math.sin(t * 3),
      lateralG: (d >= 7 ? 4 : 1.5) * Math.sin(t * 1.3),
      verticalG: 1 + 0.6 * Math.sin(t * 9),
      chassisVerticalG: chance(0.02) ? between(-3, 8) : 1 + (rough > 4 ? 1.5 : 0.2) * between(-1, 1),
      manualOverrideActive: false,
    };
    // A slide in the middle of a drive, and off the road now and then
    const vyMs = d >= 4 ? speed * (i % 60 > 30 ? (d % 2 ? 1 : -1) * Math.min(1.4, 0.1 * d) * Math.sin(((i % 60) - 30) / 10) : between(-0.05, 0.05)) : 0;
    const lateral = d >= 4 ? 14 * Math.sin(t * bend) : 0;
    // (Now and then so near that it says nothing of where the road goes)
    if (chance(0.05)) ahead.set(0.4, 0, 0.5).applyQuaternion(turn).add(position);
    else ahead.set(0, 0, 25).applyQuaternion(turn).add(position).add(new THREE.Vector3(16 * Math.sin(t * bend * 2), 0, 16 * Math.cos(t)));
    // A pause, and the helmet camera turned off for a while
    if (d >= 4 && chance(0.02)) still = 4;
    const driving = still-- <= 0;
    const helmet = head.helmet !== null && (i < 40 || i > 46) ? { strength: head.helmet, openCockpit: head.open } : null;
    // The player looks here and there, and ahead again
    const look = d >= 3 && i % 40 > 12 ? { yawRad: 1.9 * Math.sin(Math.floor(i / 14) * 2.3 + d), pitchRad: 0.7 * Math.cos(Math.floor(i / 9) * 1.7 + d) } : null;
    const physics = { telemetry, worldQuaternion: turn, worldPosition: position.clone(), ...shape, rideHeightOffsetM: 0, pitchRad: 0, rollRad: 0, vxMs: speed, vyMs, yawRateRadS: 0, sMeters: 0, lateralOffsetM: lateral };
    chassis.position.copy(position);
    chassis.quaternion.copy(turn);
    const seen = rigs.map(({ mode, camera, rig }) => {
      const shown = mode ?? roaming;
      const feel = cameraFeelFrame(wanted, { mode: shown, speedKmh: telemetry.speedKmh, inVr: false, triple: false, menu: false }, { ...NO_CAMERA_FEEL });
      rig.update({
        dt, nowMs, mode: shown, car: physics, carPos: position.clone(), carVelocity: velocity, anchor: eyes[shown] ?? null, chassis,
        onboardFovShift: 0, headMovement: head.natural ? "natural" : "static", driving, inVr: false, menu: null, feel, helmetCam: helmet, freeLook: look,
      } as unknown as CameraRigFrame);
      return [...camera.position.toArray(), ...camera.quaternion.toArray(), camera.fov];
    });
    return {
      dt, roaming, reset: i === 90, position: position.toArray(), turn: turn.toArray(), velocity: velocity.toArray(),
      g: [telemetry.longitudinalG, telemetry.lateralG, telemetry.verticalG], travels: telemetry.suspensionTravelMm, kerb: [...kerb],
      kmh: telemetry.speedKmh, sideways: vyMs, forwards: speed, ahead: ahead.toArray(), lateral, upG: telemetry.chassisVerticalG, driving, helmet: helmet?.strength ?? null, look: look && [look.yawRad, look.pitchRad], seen,
    };
  });
  return { car: d, modes, wanted, head, wheelbase: shape.wheelbaseM, gravityHeight: shape.cgHeightM, frames };
});

const exposures = MODES.map((mode) => ({ mode, closed: cabinExposureFor(mode, true), open: cabinExposureFor(mode, false) }));
const after = Object.fromEntries([...CAMERA_CYCLE, "chase_low" as const, "helicopter" as const, "tv_side" as const, "free" as const].map((mode) => [mode, nextCameraMode(mode)]));
console.log(JSON.stringify({ modes: MODES, cars, moved, drives, exposures, after }, (_, v) => (typeof v === "number" ? Number(v.toPrecision(13)) : v)));
