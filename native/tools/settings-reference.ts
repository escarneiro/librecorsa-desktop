/**
 * What the web version reads of a settings text, for `tests/settings_test.cpp` to compare `content/player_settings`
 * with: the fields this program has (the driving view, the aids, the keys and buttons, their tuning, force feedback,
 * the volume, the speed's unit), read by the web's own `parsePlayerSettings` from made-up settings (whole and broken,
 * fields of every kind and out of their ranges, duplicate keys, other fields around them) as JSON.parse reads them.
 * Each case's answer has the fields that differ from the web's defaults at their places in the file, as the program
 * writes them (the wheel's type wherever the file chose one), and the favourites and recents (`library`) when there
 * are any. From the repository's root:
 *
 *   npx tsx native/tools/settings-reference.ts > native/tests/settings_reference.json
 */
import { HUD_PART_IDS } from "../../src/lib/settings/hud-parts";
import { parsePlayerSettings, pushLibraryRecent, toggleLibraryFavorite, type ContentLibrary, type LibraryKind } from "../../src/lib/settings/player-settings";
import { TIME_OF_DAY_PRESETS, applyConditionsChoice, resolveTimeOfDay, DEFAULT_SESSION_CONDITIONS, SKY_COVER_IDS, WEATHER_PRESETS } from "../../src/lib/sim/weather";
import { SURFACE_GRIP_PRESETS, SURFACE_TIME_SCALES } from "../../src/lib/sim/track-evolution";
import { DRIVING_CAMERA_MODES } from "../../src/lib/render/camera-modes";

import { DEFAULT_KEY_BINDINGS, DEFAULT_PAD_PEDAL_SOURCES, KEY_ACTIONS, KEY_LAYOUTS, PAD_ACTIONS, PAD_LAYOUTS, PAD_PEDAL_SETS, RETIRED_FORMULA_STYLE_BUTTONS, RETIRED_GT_STYLE_BUTTONS } from "../../src/lib/input/bindings";

// The port's pedals start on the right stick, the web's on the triggers: read with the port's, wherever a file has none
Object.assign(DEFAULT_PAD_PEDAL_SOURCES, PAD_PEDAL_SETS.stick);

/** mulberry32 from a fixed seed: the texts are written out with their answers, so any repeatable chance will do */
let seed = 0x5e771295;
function within(lo: number, hi: number): number {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = seed;
  t = Math.imul(t ^ (t >>> 15), t | 1);
  t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
  return lo + (((t ^ (t >>> 14)) >>> 0) / 4294967296) * (hi - lo);
}

const COUNT = 2500;
const chance = (share: number) => within(0, 1) < share;
const pick = <T>(list: readonly T[]): T => list[Math.floor(within(0, list.length))];

/** A value of any kind, now and then the right kind */
function value(likely: readonly unknown[]): unknown {
  if (chance(0.6)) return pick(likely);
  return pick<unknown>([null, true, false, 0, -1, 1.5, 1e308, "", "on", "true", "1", [], [true], {}, { on: true }, "CHASE", " chase", "free"]);
}

const VIEWS = [...DRIVING_CAMERA_MODES, "free", "orbit", "around"];
const OTHER = { device: "wheel", hud: { preset: "blade", scale: 1 }, audio: { master: 0.8 } };

/** The fields compared, at their places: [path, kind, range or words] */
type Field = [string[], "number", number, number] | [string[], "boolean"] | [string[], "choice", readonly string[]] | [string[], "oneOf", readonly number[]] | [string[], "whole", number, number] | [string[], "rounded", number, number] | [string[], "within", number, number] | [string[], "seats"] | [string[], "carForces"] | [string[], "nodes"] | [string[], "hudParts"] | [string[], "keys"] | [string[], "padButtons"] | [string[], "pedals"] | [string[], "among", readonly unknown[]];
const assist = (group: string): Field[] => [
  [[group, "selfSteerStrength"], "number", 0, 1],
  [[group, "dampingStrength"], "number", 0, 1],
  [[group, "speedSensitivity"], "number", 0, 1],
  [[group, "slipLimitMargin"], "number", -0.25, 0.03],
  [[group, "maxSelfSteerAngleDeg"], "number", 5, 30],
];
const FIELDS: Field[] = [
  [["cockpitFovDeg"], "whole", 25, 90],
  [["cameraNudges"], "seats"],
  [["hud", "headMovement"], "choice", ["natural", "static"]],
  [["hud", "helmetCam"], "boolean"],
  [["hud", "helmetCamStrength"], "number", 0.1, 1.5],
  [["assistPreset"], "choice", ["pro", "semi_pro", "assisted"]],
  [["practiceDamage"], "choice", ["off", "reduced", "full"]],
  [["race", "length"], "choice", ["laps", "time"]],
  [["race", "laps"], "rounded", 1, 50],
  [["race", "minutes"], "within", 5, 90],
  [["race", "opponents"], "rounded", 1, 11],
  [["race", "grid"], "choice", ["back", "middle", "front", "random"]],
  [["race", "aiGrid"], "choice", ["pace", "qualifying", "reversed"]],
  [["race", "qualifying"], "oneOf", [0, 5, 10, 15]],
  [["race", "damage"], "choice", ["off", "reduced", "full"]],
  [["race", "aggression"], "choice", ["clean", "normal", "hard"]],
  [["race", "startMode"], "choice", ["auto", "standing", "rolling"]],
  [["race", "launch"], "choice", ["assisted", "manual"]],
  [["race", "rulePreset"], "choice", ["auto", "open_wheel", "endurance_sprint"]],
  [["race", "trackLimits"], "choice", ["auto", "off"]],
  [["race", "pitStops"], "rounded", 0, 3],
  [["race", "fuelUse"], "boolean"],
  [["realism"], "choice", ["casual", "standard", "full"]],
  [["conditions", "weather"], "choice", WEATHER_PRESETS],
  [["conditions", "weatherNodes"], "nodes"],
  [["conditions", "weatherDurationS"], "number", 300, 86400],
  [["conditions", "surfacePreset"], "choice", SURFACE_GRIP_PRESETS],
  [["conditions", "surfaceTimeScale"], "oneOf", SURFACE_TIME_SCALES],
  [["aiSkill"], "rounded", 0, 100],
  [["gamepadAssist"], "boolean"],
  [["autoGearbox"], "boolean"],
  [["autoClutch"], "boolean"],
  [["padSensitivity"], "choice", ["smooth", "default", "sharp"]],
  [["racingLine"], "boolean"],
  [["ghost"], "boolean"],
  [["pitGuide"], "boolean"],
  [["racingLineStyle", "shows"], "choice", ["full", "zones"]],
  [["racingLineStyle", "followsGrip"], "boolean"],
  [["racingLineStyle", "length"], "choice", ["short", "medium", "long", "lap"]],
  [["racingLineStyle", "opacity"], "number", 0.25, 1],
  [["racingLineStyle", "colour"], "choice", ["braking", "single"]],
  [["racingLineStyle", "shape"], "choice", ["dashes", "chevrons", "ribbon"]],
  [["racingLineStyle", "warning"], "choice", ["early", "normal", "late"]],
  [["racingLineStyle", "edges"], "boolean"],
  [["racingLineStyle", "edgeColour"], "choice", ["white", "braking"]],
  [["keys"], "keys"],
  [["padButtons"], "padButtons"],
  [["padTuning", "pedalSources"], "pedals"],
  [["padTuning", "freeLook"], "boolean"],
  [["padTuning", "freeLookRange"], "number", 0.5, 1.5],
  [["padTuning", "freeLookInvertY"], "boolean"],
  [["keyboardTuning", "throttleRiseS"], "number", 0, 1],
  [["keyboardTuning", "brakeRiseS"], "number", 0, 1],
  [["keyboardTuning", "steerRiseS"], "number", 0.05, 1],
  [["keyboardTuning", "steerReturnS"], "number", 0.05, 1],
  [["keyboardTuning", "steerSensitivity"], "number", 0.5, 1.5],
  [["keyboardTuning", "halfThrottle"], "number", 0.2, 0.9],
  [["keyboardTuning", "halfBrake"], "number", 0.2, 0.9],
  [["keyboardTuning", "exitAssist"], "boolean"],
  [["keyboardTuning", "brakeAssist"], "boolean"],
  [["keyboardTuning", "pedalAssistStrength"], "number", 0, 1],
  ...assist("keyboardTuning"),
  [["padTuning", "steeringRate"], "number", 0.1, 1.5],
  [["padTuning", "deadzone"], "number", 0, 0.3],
  [["padTuning", "outerDeadzone"], "number", 0, 0.3],
  [["padTuning", "linearity"], "number", 0.5, 3],
  [["padTuning", "throttleGamma"], "number", 0.5, 3],
  [["padTuning", "brakeGamma"], "number", 0.5, 3],
  [["padTuning", "stickPedalDeadzone"], "number", 0, 0.3],
  [["padTuning", "steerStick"], "choice", ["left", "right"]],
  ...assist("padTuning"),
  [["wheel", "type"], "choice", ["direct_drive", "belt_gear"]],
  [["wheel", "rotationDeg"], "number", 180, 2520],
  [["wheel", "brakeGamma"], "number", 0.5, 3],
  [["wheel", "steerDeadzone"], "number", 0, 0.2],
  [["wheel", "steerSmoothingS"], "number", 0, 0.2],
  [["wheel", "ffbEnabled"], "boolean"],
  [["wheel", "ffbGain"], "number", 0, 2],
  [["wheel", "ffbMinForce"], "number", 0, 0.2],
  [["wheel", "ffbCurve"], "number", 0.5, 2],
  [["wheel", "ffbKerb"], "number", 0, 1],
  [["wheel", "ffbAbs"], "number", 0, 1],
  [["wheel", "ffbSlip"], "number", 0, 1],
  [["wheel", "ffbShift"], "number", 0, 1],
  [["wheel", "ffbInvert"], "boolean"],
  [["wheel", "ffbDamping"], "number", 0, 1],
  [["wheel", "ffbFilterS"], "number", 0, 0.05],
  [["wheel", "ffbDownforceComp"], "number", 0, 1],
  [["wheel", "ffbCollisionGuard"], "boolean"],
  [["wheel", "telemetryOut"], "boolean"],
  [["wheel", "telemetryPort"], "rounded", 1024, 65535],
  [["wheel", "ffbPerCar"], "carForces"],
  [["audio", "volume"], "number", 0, 1],
  [["audio", "kerbs"], "number", 0, 1.5],
  [["audio", "muted"], "boolean"],
  [["audio", "uiSound"], "boolean"],
  // Its fourth, "synth", the port has not: never in the made-up texts
  [["audio", "uiSoundSet"], "choice", ["felt", "desk", "marimba"]],
  [["audio", "uiSoundVolume"], "number", 0, 1],
  [["audio", "spotter"], "boolean"],
  [["audio", "spotterVolume"], "number", 0, 1],
  [["audio", "spotterVoice"], "choice", ["jim", "clare", "geoffrey"]],
  [["audio", "spotterRadio"], "boolean"],
  [["audio", "menuMusic"], "number", 0, 1],
  [["audio", "raceMusic"], "number", 0, 1],
  [["audio", "replayMusic"], "number", 0, 1],
  [["audio", "raceMusicOn"], "boolean"],
  // The port keeps ids that the web doesn't know: never in the made-up texts
  [["audio", "musicOff"], "among", [[], ["air"], ["william-tell", "air", "william-tell"], [3, "air", null], "air", {}]],
  [["audio", "musicMuted"], "boolean"],
  [["ui", "units", "speed"], "choice", ["kmh", "mph"]],
  [["hud", "scale"], "number", 0.75, 1.5],
  [["hud", "radar"], "boolean"],
  [["hud", "showPlayerNames"], "boolean"],
  [["hud", "splitGaps"], "boolean"],
  [["hud", "deltaBar"], "boolean"],
  [["hud", "lapSummary"], "boolean"],
  [["hud", "engineeringTelemetry"], "boolean"],
  [["hud", "inputTrace"], "boolean"],
  [["hud", "showFps"], "boolean"],
  [["hud", "shiftBeep"], "boolean"],
  [["hud", "mapMode"], "choice", ["full", "local"]],
  [["hud", "virtualMirror"], "choice", ["auto", "always", "off"]],
  [["hud", "preset"], "choice", ["blade", "trackside", "pit-wall", "endurance", "racing-line", "bare", "touring", "formula", "gt-sim", "tinypedal", "irdashies", "racevision", "h2h", "retro", "blocks", "grand-prix"]],
  [["hud", "parts"], "hudParts"],
  [["hud", "noticeSize"], "choice", ["full", "compact"]],
  [["hud", "raceMessages"], "choice", ["all", "penalties"]],
  [["hud", "mfdAutoCollapse"], "boolean"],
  [["hud", "towerGaps"], "choice", ["interval", "leader"]],
  [["hud", "raceEventCards"], "boolean"],
  [["hud", "preRaceShow"], "boolean"],
  [["hud", "fullPodium"], "boolean"],
  [["hud", "gtLike", "startCamera"], "boolean"],
  [["hud", "gtLike", "order"], "boolean"],
  [["hud", "gtLike", "timer"], "boolean"],
  [["hud", "gtLike", "chimes"], "boolean"],
  [["hud", "gtLike", "map"], "boolean"],
  [["hud", "gtLike", "lapList"], "boolean"],
  [["hud", "gtLike", "cluster"], "boolean"],
  [["hud", "gtLike", "pedals"], "boolean"],
  [["hud", "gtLike", "tyres"], "boolean"],
  [["hud", "gtLike", "tyrePressure"], "boolean"],
  [["hud", "gtLike", "aids"], "boolean"],
  [["hud", "gtLike", "blindSpot"], "boolean"],
  [["hud", "gtLike", "mfdRadar"], "boolean"],
  [["hud", "gtLike", "overtake"], "boolean"],
  [["hud", "gtLike", "countdown"], "boolean"],
  [["hud", "gtLike", "countdownBeeps"], "boolean"],
  [["hud", "gtLike", "pitPanel"], "boolean"],
  [["hud", "gtLike", "session"], "boolean"],
  [["hud", "gtLike", "brakeCue"], "boolean"],
  [["hud", "gtLike", "revCounter"], "choice", ["auto", "digital", "analog"]],
  [["hud", "gtLike", "damage"], "choice", ["auto", "always", "off"]],
  [["hud", "gtSim", "show", "timing"], "boolean"],
  [["hud", "gtSim", "show", "session"], "boolean"],
  [["hud", "gtSim", "show", "banner"], "boolean"],
  [["hud", "gtSim", "show", "relative"], "boolean"],
  [["hud", "gtSim", "show", "radar"], "boolean"],
  [["hud", "gtSim", "show", "cluster"], "boolean"],
  [["hud", "gtSim", "show", "tyres"], "boolean"],
  [["hud", "gtSim", "show", "damage"], "boolean"],
  [["hud", "gtSim", "show", "pit"], "boolean"],
  [["hud", "gtSim", "list"], "choice", ["relative", "standings"]],
  [["hud", "gtSim", "radarSize"], "choice", ["small", "medium", "large"]],
  [["hud", "tinyPedal", "show", "session"], "boolean"],
  [["hud", "tinyPedal", "show", "timing"], "boolean"],
  [["hud", "tinyPedal", "show", "deltabest"], "boolean"],
  [["hud", "tinyPedal", "show", "flag"], "boolean"],
  [["hud", "tinyPedal", "show", "gear"], "boolean"],
  [["hud", "tinyPedal", "show", "rpmLed"], "boolean"],
  [["hud", "tinyPedal", "show", "trailing"], "boolean"],
  [["hud", "tinyPedal", "show", "pedal"], "boolean"],
  [["hud", "tinyPedal", "show", "steeringWheel"], "boolean"],
  [["hud", "tinyPedal", "show", "onboard"], "boolean"],
  [["hud", "tinyPedal", "show", "fuel"], "boolean"],
  [["hud", "tinyPedal", "show", "tyreTemp"], "boolean"],
  [["hud", "tinyPedal", "show", "tyreWear"], "boolean"],
  [["hud", "tinyPedal", "show", "brakeTemp"], "boolean"],
  [["hud", "tinyPedal", "show", "trackMap"], "boolean"],
  [["hud", "tinyPedal", "show", "weather"], "boolean"],
  [["hud", "tinyPedal", "show", "radar"], "boolean"],
  [["hud", "tinyPedal", "show", "damage"], "boolean"],
  [["hud", "tinyPedal", "show", "frictionCircle"], "boolean"],
  [["hud", "tinyPedal", "show", "tyrePressure"], "boolean"],
  [["hud", "tinyPedal", "show", "brakePressure"], "boolean"],
  [["hud", "tinyPedal", "show", "steeringMeter"], "boolean"],
  [["hud", "tinyPedal", "show", "wheelTelemetry"], "boolean"],
  [["hud", "tinyPedal", "show", "suspension"], "boolean"],
  [["hud", "tinyPedal", "show", "pitEstimate"], "boolean"],
  [["hud", "tinyPedal", "show", "navigation"], "boolean"],
  [["hud", "tinyPedal", "list"], "choice", ["relative", "standings", "both", "off"]],
  [["hud", "tinyPedal", "radarSize"], "choice", ["small", "medium", "large"]],
  // Its fourth, "ultra", the port has not: never in the made-up texts
  [["graphics", "quality"], "choice", ["low", "medium", "high"]],
  [["graphics", "renderScale"], "number", 0.5, 1.5],
  [["graphics", "sharpLow"], "boolean"],
  [["graphics", "sharpen"], "boolean"],
  [["graphics", "fpsCap"], "oneOf", [0, 30, 60, 90, 120]],
  [["graphics", "driverBody"], "boolean"],
  // Null in the web's defaults: the preset's
  [["graphics", "carMirrors"], "boolean"],
  [["graphics", "roadDetailBlur"], "boolean"],
  [["graphics", "maxVisibleCars"], "among", ["auto", 0, 20, 12, 8, 4, 5, "12", "AUTO", -4, 8.5]],
  // The port drops letters with accents, which its own field never saves
  [["profile", "code"], "among", ["VER", "ham", "a", "", "a1b2c3d4", " l e c ", "<NOR>", "Zz", "ABCD"]],
  [["profile", "color"], "among", ["#00d2be", "#CCFF00", "00D2BE", "#fff", "#00D2BEFF", "#00D2BG", "red", ""]],
  [["cameraFeel", "speedFov"], "number", 0, 1],
  [["cameraFeel", "vignette"], "number", 0, 1],
  [["cameraFeel", "radialBlur"], "number", 0, 1],
  [["cameraFeel", "shake"], "number", 0, 1],
  [["cameraFeel", "outside"], "boolean"],
  [["conditions", "timeOfDay"], "choice", TIME_OF_DAY_PRESETS],
  [["conditions", "timeScale"], "number", 0, 120],
  [["timeOfDayChosen"], "boolean"],
  [["ui", "units", "temperature"], "choice", ["c", "f"]],
  [["ui", "units", "pressure"], "choice", ["bar", "psi"]],
  [["ui", "detail"], "choice", ["simple", "advanced"]],
];

/** Written as 1e999, which JSON.parse makes Infinity (JSON.stringify can't write it) */
const TOO_BIG = 7.77e307;

/** The seats of a few cars: whole, not moved, past their limits, or no seats at all */
function seatsOf(): unknown {
  if (chance(0.1)) return value([[], { "amg-gt3": null }]);
  const part = (most: number) => (chance(0.3) ? 0 : chance(0.1) ? value([TOO_BIG, "0.1", null]) : within(-most * 1.3, most * 1.3));
  const seat = () => (chance(0.1) ? value([[]]) : { fwd: part(0.3), up: part(0.3), right: part(0.3), tiltDeg: part(20), ...(chance(0.8) ? { fovDeg: part(30) } : {}) });
  const out: Record<string, unknown> = {};
  for (const car of ["lc26", "mod:test.pontiac-1958/bonneville-58", "a car", ""])
    if (chance(0.4)) out[car] = chance(0.1) ? value([[]]) : { ...(chance(0.7) ? { cockpit: seat() } : {}), ...(chance(0.5) ? { dash: seat() } : {}), ...(chance(0.1) ? { nose: seat() } : {}) };
  return out;
}

/** Cars' own forces: whole, past their limits, or none at all */
function carForcesOf(): unknown {
  if (chance(0.1)) return value([[], null, 1]);
  const part = (most: number) => (chance(0.1) ? value([TOO_BIG, "0.1", null]) : within(-most * 0.3, most * 1.3));
  const out: Record<string, unknown> = {};
  for (const car of ["lc26", "mod:vw-scirocco-gtx/a", "a car", ""])
    if (chance(0.5)) out[car] = chance(0.1) ? value([[]]) : { ...(chance(0.9) ? { gain: part(2) } : {}), ...(chance(0.9) ? { minForce: part(0.2) } : {}) };
  return out;
}

// Without F11, which the port keeps for its full screen, and F9 and F10, its own actions
const CODES = [...Object.values(DEFAULT_KEY_BINDINGS).flat(), "Escape", "Slash", "F1", "Digit5", "ControlLeft"];

/** Keys of some actions or all: a layout's, changed here and there, now and then not keys at all */
function keysIn(): unknown {
  if (chance(0.1)) return value([[], null, "KeyW"]);
  const out: Record<string, unknown> = {};
  const share = pick([0.1, 0.5, 1]);
  const layout = pick(Object.values(KEY_LAYOUTS));
  for (const { id } of KEY_ACTIONS) {
    if (!chance(share)) continue;
    out[id] = chance(0.75) ? layout[id] : chance(0.2) ? value([["KeyW", 3, null], "KeyW"]) : Array.from({ length: Math.floor(within(0, 7)) }, () => pick(CODES));
  }
  if (chance(0.1)) out.other = ["KeyW"];
  return out;
}

/** Never too big a number, which the program reads as null: here that unbinds a button */
function padButtonsIn(): unknown {
  if (chance(0.1)) return value([[], null, 3]);
  const out: Record<string, unknown> = {};
  const share = pick([0.1, 0.5, 1, 1]);
  const layout = pick([...Object.values(PAD_LAYOUTS).map((l) => l.buttons), RETIRED_GT_STYLE_BUTTONS, RETIRED_FORMULA_STYLE_BUTTONS]);
  const changed = chance(0.5) ? 0 : 0.2;
  for (const { id } of PAD_ACTIONS)
    if (chance(share)) out[id] = chance(changed) ? value([null, 0, 7, 11, 16, 63, 64, -1, 2.5]) : layout[id];
  return out;
}

function pedalsIn(): unknown {
  if (chance(0.1)) return value([[], null]);
  const one = () => value([
    null, { kind: "button", button: Math.floor(within(0, 17)) }, { kind: "button", button: 7 }, { kind: "axis", axis: Math.floor(within(0, 4)), sign: pick([1, -1]) },
    { kind: "axis", axis: 3, sign: 1 }, { kind: "axis", axis: 3, sign: -1 }, { kind: "axis", axis: 1, sign: -1 }, { kind: "axis", axis: 3, sign: 0.5 }, { kind: "axis", axis: 64, sign: 1 },
    { kind: "axis", axis: 2 }, { kind: "lever", axis: 1, sign: 1 }, { kind: "button", button: 1.5 }, { button: 3 },
  ]);
  const out: Record<string, unknown> = {};
  for (const p of ["throttle", "brake", "clutch"]) if (chance(0.7)) out[p] = one();
  return out;
}

/** Where the HUD's groups were moved: a few of a few layouts, past their limits, not moved, or not such */
function hudPartsIn(): unknown {
  if (chance(0.1)) return value([[], null, "blade"]);
  const part = (most: number) => (chance(0.1) ? value([TOO_BIG, "3", null, 0, -0]) : within(-most, most));
  const out: Record<string, Record<string, unknown>> = {};
  for (const layout of ["blade", "trackside", "h2h", "phone", "classic", "Blade"]) {
    if (!chance(0.4)) continue;
    out[layout] = {};
    for (const id of [...HUD_PART_IDS, "middle", "Center"])
      if (chance(0.3)) out[layout][id] = chance(0.1) ? value([[], null, 3]) : chance(0.1) ? { x: 0, y: 0, scale: 1.004, hidden: false }
        : { ...(chance(0.9) ? { x: part(130) } : {}), ...(chance(0.9) ? { y: part(130) } : {}), ...(chance(0.8) ? { scale: chance(0.8) ? within(0.4, 2.2) : part(5) } : {}),
            ...(chance(0.3) ? { hidden: value([true, false]) } : {}) };
  }
  return chance(0.05) ? { ...out, blade: value([[], null]) } : out;
}

/** Moments of a forecast: a few, too many, or not such */
function nodesIn(): unknown {
  if (chance(0.1)) return value([[], null, "clear"]);
  const count = pick([0, 1, 2, 2, 5, 5, 5, 8, 9]);
  const part = (lo: number, hi: number) => (chance(0.1) ? value([TOO_BIG, "3", null]) : within(lo, hi));
  return Array.from({ length: count }, () => (chance(0.05) ? value([[], null, "clear"]) : {
    ...(chance(0.9) ? { sky: chance(0.9) ? pick(SKY_COVER_IDS) : value(["Clear"]) } : {}), ...(chance(0.8) ? { rainChance: part(-20, 130) } : {}),
    ...(chance(0.8) ? { temperatureC: part(-10, 60) } : {}), ...(chance(0.8) ? { humidityPct: part(-20, 130) } : {}),
    ...(chance(0.8) ? { windSpeedKmh: part(-20, 130) } : {}), ...(chance(0.8) ? { windDirectionOctant: part(-20, 20) } : {}),
  }));
}

/** A value for a field: often of its kind, in its range, at its ends or past them */
function fieldValue(f: Field): unknown {
  if (f[1] === "seats") return seatsOf();
  if (f[1] === "carForces") return carForcesOf();
  if (f[1] === "nodes") return nodesIn();
  if (f[1] === "hudParts") return hudPartsIn();
  if (f[1] === "keys") return keysIn();
  if (f[1] === "padButtons") return padButtonsIn();
  if (f[1] === "pedals") return pedalsIn();
  if (f[1] === "whole") return value([null, 60, 60.5, within(f[2], f[3]), f[2] - 1, f[3] + 1, -0, TOO_BIG, "60"]);
  if (f[1] === "rounded" || f[1] === "within") return value([f[2], f[3], within(f[2], f[3]), Math.round(within(f[2], f[3])), Math.round(within(f[2], f[3])), f[2] + 0.5, f[2] - 1, f[3] + 1, -0, TOO_BIG, "5"]);
  if (f[1] === "boolean") return value([true, false]);
  if (f[1] === "among") return value(f[2]);
  if (f[1] === "choice") return value([...f[2], f[2][0].toUpperCase(), ` ${f[2][0]}`]);
  if (f[1] === "oneOf") return value([...f[2], ...f[2], 45, 60.5, -30, 240, "60", TOO_BIG]);
  const [lo, hi] = [f[2], f[3]];
  return value([lo, hi, lo + (hi - lo) * within(0, 1), lo + (hi - lo) * within(0, 1), lo - 1, hi * 2 + 1, -0, Math.round(lo + (hi - lo) / 2), 1e308, -1e308, TOO_BIG, -TOO_BIG]);
}

function put(doc: Record<string, unknown>, path: string[], v: unknown): void {
  let here = doc;
  for (const key of path.slice(0, -1)) {
    if (typeof here[key] !== "object" || here[key] === null || Array.isArray(here[key])) here[key] = chance(0.97) ? {} : value([]);
    if (typeof here[key] !== "object" || here[key] === null || Array.isArray(here[key])) return;
    here = here[key] as Record<string, unknown>;
  }
  here[path[path.length - 1]] = v;
}

/** The same for an answer: no chance in it */
function place(doc: Record<string, unknown>, path: string[], v: unknown): void {
  let here = doc;
  for (const key of path.slice(0, -1)) here = (here[key] ??= {}) as Record<string, unknown>;
  here[path[path.length - 1]] = v;
}

/** A settings document: some of the fields or not, in their places or elsewhere, among others */
function documentOf(): unknown {
  const doc: Record<string, unknown> = chance(0.5) ? structuredClone(OTHER) : {};
  if (chance(0.7)) doc.camera = value(VIEWS);
  // A few fields, or a whole group's worth, or nearly all
  const share = pick([0.05, 0.2, 0.6, 0.95]);
  for (const f of FIELDS) if (chance(share)) put(doc, f[0], fieldValue(f));
  // No tuning but the old sensitivity, beside a tuning that isn't one
  if (chance(0.08)) {
    doc.padTuning = pick<unknown>([[], "x", 3, null, true, [0.2]]);
    doc.padSensitivity = pick(["smooth", "sharp", "default"]);
  }
  // Where the race's start was before (`startMode`)
  if (chance(0.2)) put(doc, ["race", "start"], pick<unknown>(["rolling", "rolling", "standing", 3]));
  // A group that isn't one
  if (chance(0.05)) doc[pick(["wheel", "padTuning", "keyboardTuning", "audio", "ui"])] = value([]);
  // The fields where they don't belong: nothing reads them there
  if (chance(0.1)) doc.ffbEnabled = true;
  if (chance(0.1)) doc.speed = "mph";
  if (chance(0.1)) doc.deadzone = 0.2;
  if (chance(0.3)) doc.library = libraryOf();
  if (chance(0.05)) return value([doc]);
  return doc;
}

/**
 * An id for the favourites and recents: kept, too long, of other characters, or not a string. Never with ":" or "/",
 * which the web drops and the program keeps (a mod's id); settings_test.cpp checks those by hand
 */
function idOf(): unknown {
  return pick<unknown>([
    "lc26", "amg-gt3", "test_pad", "rwanda_official", "a.b-c_d", "x".repeat(64), "x".repeat(65), "", " lc26", "lc 26",
    "lc26\n", "é", "Ünïcode", "a+b", 3, null, true, ["lc26"], { id: "lc26" }, `id${Math.floor(within(0, 400))}`,
    `id${Math.floor(within(0, 400))}`, `id${Math.floor(within(0, 20))}`,
  ]);
}

function idsOf(): unknown {
  if (chance(0.1)) return value([]);
  return Array.from({ length: Math.floor(chance(0.04) ? within(250, 300) : pick([within(0, 4), within(0, 20)])) }, idOf);
}

/** A `library`: lists of ids, long and short, or groups that aren't one */
function libraryOf(): unknown {
  if (chance(0.05)) return value([]);
  const group = () => {
    if (chance(0.05)) return value([]);
    const g: Record<string, unknown> = {};
    if (chance(0.8)) g.cars = idsOf();
    if (chance(0.8)) g.circuits = idsOf();
    if (chance(0.1)) g.other = idsOf();
    return g;
  };
  const lib: Record<string, unknown> = {};
  if (chance(0.85)) lib.favorites = group();
  if (chance(0.85)) lib.recent = group();
  return lib;
}

/** Its text: JSON.stringify's, or written by hand (spaces, a key twice, cut short, not JSON at all) */
function textOf(doc: unknown): string {
  const text = (JSON.stringify(doc, null, chance(0.15) ? 2 : undefined) ?? "null").replaceAll("7.77e+307", "1e999");
  const way = within(0, 1);
  if (way < 0.05) return text.slice(0, Math.floor(within(0, text.length)));
  if (way < 0.1 && text.startsWith("{") && text.length > 2) {
    // A key twice: JSON.parse keeps the last
    const again = pick(['"camera":"cockpit"', '"camera":"nose"', '"wheel":{"ffbEnabled":true}', '"ui":{"units":{"speed":"mph"}}', '"camera":null',
      '"padTuning":{"deadzone":0.2}', '"padSensitivity":"sharp"', '"audio":{"volume":0.3}', '"assistPreset":"pro"']);
    return chance(0.5) ? `{${again},${text.slice(1)}` : `${text.slice(0, -1)},${again}}`;
  }
  if (way < 0.12) return pick(["", " ", "undefined", "{", "}", "{'camera':'chase'}", "{camera:\"chase\"}", "[1,2", "nul", "{\"camera\":\"chase\",}"]);
  if (way < 0.15) return ` \n\t${text}\r\n `;
  return text;
}

/** The web's reading of a field, by its path in `PlayerSettings` (the file's names, but for padTuning and keyboardTuning) */
function readOf(s: Record<string, unknown>, path: string[]): unknown {
  let here: unknown = s;
  for (const key of path) here = (here as Record<string, unknown>)[key];
  return here;
}

// Of no save at all: of an empty one, the web takes the time of day for the player's pick
const DEFAULTS = parsePlayerSettings(undefined) as unknown as Record<string, unknown>;

/**
 * The program's one other reading: a file with no `conditions` and no `timeOfDayChosen` is its own from before it had
 * them (every save of the web's has the first), and nothing was picked
 */
function neverAsked(raw: unknown): boolean {
  return typeof raw === "object" && raw !== null && !Array.isArray(raw) && !("conditions" in raw) && typeof (raw as Record<string, unknown>).timeOfDayChosen !== "boolean";
}

/** Whether the file names a wheel type the web takes: the program keeps a chosen type apart from the default */
function typeChosen(raw: unknown): boolean {
  if (typeof raw !== "object" || raw === null || Array.isArray(raw)) return false;
  const wheel = (raw as Record<string, unknown>).wheel;
  if (typeof wheel !== "object" || wheel === null || Array.isArray(wheel)) return false;
  const type = (wheel as Record<string, unknown>).type;
  return type === "direct_drive" || type === "belt_gear";
}

/**
 * With the port's pedals, on a stick, a file that steers with the right one and says nothing of the pedals has them on
 * the left: the web needs no such rule
 */
function withPedals(raw: unknown): unknown {
  const obj = (v: unknown): v is Record<string, unknown> => typeof v === "object" && v !== null && !Array.isArray(v);
  if (!obj(raw) || !obj(raw.padTuning) || obj(raw.padTuning.pedalSources)) return raw;
  return { ...raw, padTuning: { ...raw.padTuning, pedalSources: {} } };
}

const cases: { text: string; camera: string | null; fields: Record<string, unknown> }[] = [];
for (let i = 0; i < COUNT; i++) {
  const text = textOf(documentOf());
  let raw: unknown = undefined;
  try {
    raw = JSON.parse(text);
  } catch {
    // As loadPlayerSettings: the defaults
  }
  const s = parsePlayerSettings(withPedals(raw)) as unknown as Record<string, unknown>;
  if (neverAsked(raw)) s.timeOfDayChosen = false;
  // As the program writes them, where they differ from the defaults: each field at its place, the wheel's type
  // wherever the file chose one
  const fields: Record<string, unknown> = {};
  for (const f of FIELDS) {
    const chosenType = f[0][0] === "wheel" && f[0][1] === "type";
    const v = readOf(s, f[0]);
    if (f[1] === "keys" || f[1] === "pedals" || f[1] === "padButtons") {
      // A file without buttons gets the port's own
      const theirs = f[1] === "padButtons" ? typeof (raw as Record<string, unknown> | null)?.padButtons === "object" && (raw as Record<string, unknown>).padButtons !== null && !Array.isArray((raw as Record<string, unknown>).padButtons) : JSON.stringify(v) !== JSON.stringify(readOf(DEFAULTS, f[0]));
      if (theirs) place(fields, f[0], v);
      continue;
    }
    // What the web leaves out where the file doesn't say, the program writes as it is then
    if (v === undefined) continue;
    if (chosenType ? typeChosen(raw) : !Object.is(v, readOf(DEFAULTS, f[0]))) place(fields, f[0], v);
  }
  if (JSON.stringify(s.library) !== JSON.stringify(DEFAULTS.library)) fields.library = s.library;
  cases.push({ text, camera: s.camera as string | null, fields });
}
/**
 * Runs of starring and choosing, by the web's `toggleLibraryFavorite` and `pushLibraryRecent`: the lists after every
 * 97th step and the last (all of them would make the file tens of megabytes)
 */
const libraryRuns: { steps: unknown[]; after: Record<number, ContentLibrary> }[] = [];
for (let r = 0; r < 80; r++) {
  let lib: ContentLibrary = { favorites: { cars: [], circuits: [] }, recent: { cars: [], circuits: [] } };
  // Now and then long enough to pass the favourites' most: many ids, starred one by one
  const long = r % 10 === 0;
  const pool = long ? 400 : Math.floor(pick([within(1, 5), within(5, 30), within(250, 300)]));
  const steps: unknown[] = [];
  const after: Record<number, ContentLibrary> = {};
  const count = long ? 1200 : Math.floor(pick([within(1, 20), within(200, 700)]));
  for (let n = 0; n < count; n++) {
    const kind: LibraryKind = long || chance(0.5) ? "cars" : "circuits";
    const id = () => `id${Math.floor(within(0, pool))}`;
    if (long ? chance(0.9) : chance(0.5)) {
      const ids = long ? [`id${n % pool}`] : Array.from({ length: Math.floor(pick([0, 1, 1, 1, 2, 3, 5])) }, id);
      steps.push({ toggle: kind, ids });
      lib = toggleLibraryFavorite(lib, kind, ids);
    } else {
      const one = id();
      steps.push({ recent: kind, id: one });
      lib = pushLibraryRecent(lib, kind, one);
    }
    if (n % 97 === 0 || n === count - 1) after[n] = structuredClone(lib);
  }
  libraryRuns.push({ steps, after });
}

/** [kept, chosen, the circuit's own, picked, shown, then kept, then chosen]: the Conditions panel's tiles */
const timesPicked: unknown[] = [];
for (const kept of TIME_OF_DAY_PRESETS)
  for (const chosen of [false, true]) {
    if (!chosen && kept !== DEFAULT_SESSION_CONDITIONS.timeOfDay) continue; // Never kept so
    for (const own of [undefined, ...TIME_OF_DAY_PRESETS])
      for (const picked of TIME_OF_DAY_PRESETS) {
        const saved = { ...DEFAULT_SESSION_CONDITIONS, timeOfDay: kept };
        const shown = resolveTimeOfDay(saved, chosen, own);
        const next = applyConditionsChoice(saved, chosen, shown, { ...shown, timeOfDay: picked }, own);
        timesPicked.push([kept, chosen, own ?? null, picked, shown.timeOfDay, next.conditions.timeOfDay, next.timeOfDayChosen]);
      }
  }

console.log(JSON.stringify({ libraryRuns, timesPicked, tool: `settings-reference.ts with Node ${process.versions.node}`, drivingViews: DRIVING_CAMERA_MODES, cases }));
