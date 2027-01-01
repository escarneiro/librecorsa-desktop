/**
 * Writes `native/app/qml/settings/rows.js`: the web version's settings rows that the desktop port has, from the web's
 * own definitions (src/components/settings/defs.ts, the setup steps), so the port's Settings screen says what the
 * web's does. For each row: its control, label, hint, range and step, whether Advanced shows it, its options, the
 * text of every value a slider can take, and the saved field it changes. The field is found by writing the row in a
 * pretend settings environment and looking at what changed, so a row's place is never retyped by hand. A few rows
 * write more than one field, or read them back their own way (the assist level, the steering presets and feel, the
 * wheel's type and rotation, the force's curve, the view): those are listed with what the screen needs to do it.
 * Also the texts of the screen's cards and tabs (settings.json, setup.json). From the repository's root:
 *
 *     npx tsx native/tools/export-settings-rows.ts
 *
 * Text the port can't stand behind is changed here, each one in PORT_TEXT with its reason.
 */
import "./css-stub";
import { writeFileSync } from "node:fs";
import path from "node:path";
import {
  assistLevel,
  assistSliders,
  autoClutch,
  autoOvertake,
  autoGearbox,
  brakeHelp,
  cameraFeelRows,
  carMirrors,
  collisionGuard,
  telemetryOut,
  controllerFineTuning,
  controllerSteerAssist,
  defaultView,
  driverBody,
  mirror,
  ffbEffects,
  deltaBar,
  lapSummary,
  engineeringTelemetry,
  playerNames,
  preRaceShow,
  radar,
  hudAdvanced,
  hudSize,
  ffbFineTuning,
  ffbOn,
  ffbStrength,
  fieldOfView,
  frameRate,
  fullPodium,
  gtLikeRows,
  freeLookRows,
  headMovement,
  helmetCam,
  helmetCamStrength,
  kerbVolume,
  keyboardFeel,
  masterVolume,
  maxVisibleCars,
  menuMusic,
  mute,
  noticeSize,
  pedalHelpStrength,
  ghost,
  pitGuide,
  practiceDamage,
  pressureUnit,
  quality,
  raceEventCards,
  raceMessages,
  raceMusic,
  raceMusicOn,
  replayMusic,
  RACING_LINE_OPTION_ROWS,
  realism,
  racingLine,
  renderScale,
  roadDetailBlur,
  sharpen,
  shiftBeep,
  fpsCounter,
  sharpLow,
  speedUnit,
  spotterOn,
  spotterRadio,
  spotterVoice,
  spotterVolume,
  steerStick,
  temperatureUnit,
  throttleHelp,
  uiSoundOn,
  uiSoundSet,
  uiSoundVolume,
  wheelBrakeCurve,
  wheelSteerFilters,
} from "../../src/components/settings/defs";
import { GT_SIM_ROWS } from "../../src/components/settings/gt-sim-rows";
import { TINYPEDAL_CORE_ROWS, TINYPEDAL_EXTRA_ROWS } from "../../src/components/settings/tinypedal-rows";
import { choice, toggle, wheel, type ChoiceDef, type RowDef, type SliderDef } from "../../src/components/settings/fields";
import type { SettingsEnv } from "../../src/components/settings/env";
import { steeringFeel } from "../../src/components/menu/steps/ControllerStep";
import { DEFAULT_PLAYER_SETTINGS, type PlayerSettings } from "../../src/lib/settings/player-settings";
import { ASSIST_PRESETS, ASSIST_SLIDERS, assistPresetDetail } from "../../src/lib/sim/steering-assist";
import { CAR_WHEEL_LOCKS_DEG, WHEEL_ROTATION_PRESETS } from "../../src/lib/input/device-input";
import { ROTATION_MAX_DEG, ROTATION_MIN_DEG } from "../../src/lib/input/wheel-setup";
import { DRIVING_CAMERA_MODES } from "../../src/lib/render/camera-modes";
import { PAD_SENSITIVITY } from "../../src/lib/input/device-input";
import settingsText from "../../src/i18n/messages/en/settings.json";
import setupText from "../../src/i18n/messages/en/setup.json";
import gameText from "../../src/i18n/messages/en/game.json";
import { padButtonLabel } from "../../src/lib/input/bindings";
import { PAD_BUTTON_NAMES } from "../../src/components/menu/input-mode";

const OUT = path.join(__dirname, "../app/qml/settings/rows.js");

/** Rows and texts the port says otherwise, and why */
const PORT_TEXT: Record<string, { hint?: string | null; details?: Record<string, string>; off?: string; options?: string[]; added?: { id: string; label: string; detail: string; before: string }[]; labels?: Record<string, string>; def?: string; why: string }> = {
  assistLevel: {
    details: { beginner: "Full TC & ABS, racing line" },
    why: "the port leaves the controller's steering assist as it was set",
  },
  racingLineFollowsGrip: {
    hint: "Adjusts the line and the HUD's gear hint and braking cue to current grip: earlier in the wet, with more fuel, or on cold or worn tyres. Does not affect the car or AI.",
    why: "the port's HUD names no target speed: only some layouts have the hint and the cue",
  },
  steerStick: { hint: "Stick pedals move to the other stick, and looking around is off while the right one steers", why: "the port's row says it once, whichever stick steers" },
  // SettingsScreen says the key the player chose
  muted: { hint: null, why: "the key may be another" },
  sharpLow: { hint: "Renders Low preset at Medium resolution", why: "the port has no automatic quality" },
  // The port plays these through SDL's force feedback, as every other force
  ffbSlip: { hint: null, why: "the port plays it on any wheel, not only through WebHID" },
  ffbShift: { hint: null, why: "the port plays it on any wheel, not only through WebHID" },
  // SettingsScreen says what the chosen one does
  realism: { hint: null, why: "it changes with the choice, and rows are written once" },
  practiceDamage: { hint: null, why: "it changes with the choice, and rows are written once" },
  // The fourth is made in the browser, for when its files do not load
  uiSoundSet: { options: ["felt", "desk", "marimba"], why: "the port has the recorded sets only" },
  virtualMirror: {
    hint: "The rear-view strip at the top of the screen. Auto keeps it for drives with other cars; Always shows it in every view near the car. The mirrors on the car itself are a separate setting: Car mirrors (3D), under Display > Graphics.",
    why: "the port has no split screen or headset",
  },
  carMirrors: {
    hint: "The mirrors on the car itself: wing mirrors and the interior mirror. Off, their glass is dark and the graphics card has less to draw. The rear-view strip at the top of the screen is a separate setting: Virtual mirror (HUD), under Display > HUD.",
    why: "the port runs on no phone",
  },
  "gtLike.startCamera": {
    hint: "Orbits your car on the grid while it waits after qualifying, returning to your driving view before the lights.",
    why: "without qualifying the lights begin at once, in the web too: there is no wait to film",
  },
  "gtLike.order": {
    hint: "Shows your position and nearby cars with gaps, gap bars and trend arrows.",
    why: "online comes with milestone 11",
  },
  "tinyPedal.gear": {
    hint: "Gear, speed, shift warning and RPM bar.",
    why: "no car here has a battery",
  },
  "tinyPedal.onboard": {
    hint: "TC, ABS, brake bias, migration and engine map.",
    why: "no car here has a battery or moving wings",
  },
  "gtSim.cluster": {
    hint: "Gear, revs, speed, fuel, pedals and driver aids.",
    why: "no car here has a battery",
  },
  noticeSize: {
    hint: "Compact shows the notices (track limits, penalties, wrong way, low fuel) as one slim line, without the detail line.",
    why: "the port has no flags yet, which the web names",
  },
  raceMessages: {
    hint: "Penalties only hides the off-track notice, and calls that end without one. Penalties, warnings and disqualifications always show.",
    why: "the port has no flags yet, which the web names",
  },
  // With none saved the port starts behind the car
  camera: {
    options: [...DRIVING_CAMERA_MODES],
    added: [{ id: "hood", label: "Hood", detail: "Ahead of the windscreen", before: "nose" }],
    labels: { nose: "Bumper" },
    details: { nose: "Low at the front of the car" },
    def: "chase",
    why: "the port has a hood view of its own",
  },
};

/** The fields of the saved settings, flattened: "wheel.ffbGain" */
function flat(value: unknown, at = "", out: Record<string, unknown> = {}): Record<string, unknown> {
  if (value !== null && typeof value === "object" && !Array.isArray(value)) {
    for (const [k, v] of Object.entries(value)) flat(v, at ? `${at}.${k}` : k, out);
  } else {
    out[at] = value;
  }
  return out;
}

function envOf(settings: PlayerSettings, written?: (next: PlayerSettings) => void): SettingsEnv {
  return {
    settings,
    update: (fn) => written?.(fn(settings)),
    rumble: true,
    onToggleRumble: () => {},
    carId: "test.pontiac-1958/bonneville-58",
    vehicleModel: "vw-scirocco-gtx",
  } as unknown as SettingsEnv;
}
const DEFAULT_ENV = envOf(DEFAULT_PLAYER_SETTINGS);
const textOf = (v: unknown) => (typeof v === "function" ? v(DEFAULT_ENV) : v) ?? null;

/** The fields a row's write changes when it writes `value` over `base` */
function changes(row: RowDef, value: unknown, base: PlayerSettings): Record<string, unknown> {
  let next: PlayerSettings | null = null;
  (row.write as (env: SettingsEnv, v: unknown) => void)(envOf(base, (n) => (next = n)), value);
  if (!next) throw new Error(`${row.id} wrote nothing`);
  const before = flat(base);
  const after = flat(next);
  return Object.fromEntries(Object.entries(after).filter(([k, v]) => !Object.is(before[k], v)));
}

/**
 * The fields a row writes, and with what, whatever they were: written over the defaults and over settings with the
 * aids moved, so a field written with its default value shows too. A field written with a value that depends on what
 * was there (Sim keeps auto clutch as it was) is left out: the write keeps it
 */
function writes(row: RowDef, value: unknown): Record<string, unknown> {
  const bases: PlayerSettings[] = [
    DEFAULT_PLAYER_SETTINGS,
    { ...DEFAULT_PLAYER_SETTINGS, assistPreset: "pro", autoClutch: false, gamepadAssist: false, racingLine: false },
    { ...DEFAULT_PLAYER_SETTINGS, assistPreset: "assisted", autoClutch: false },
  ];
  const seen = bases.map((b) => ({ base: flat(b), changed: changes(row, value, b) }));
  const out: Record<string, unknown> = {};
  for (const key of new Set(seen.flatMap((s) => Object.keys(s.changed)))) {
    // After the write, in each base
    const after = seen.map((s) => (key in s.changed ? s.changed[key] : s.base[key]));
    if (after.every((v) => Object.is(v, after[0]))) out[key] = after[0];
  }
  return out;
}

/** The one field a plain row writes: written with a value other than its default */
function keyOf(row: RowDef): string {
  const now = row.read(DEFAULT_ENV);
  let other: unknown;
  if (row.kind === "toggle") other = !now;
  else if (row.kind === "slider") other = (now as number) === row.min ? row.min + row.step : row.min;
  else other = optionsOf(row).find((o) => o.id !== now)!.id;
  const changed = Object.keys(changes(row, other, DEFAULT_PLAYER_SETTINGS));
  if (changed.length !== 1) throw new Error(`${row.id} writes ${changed.join(", ")}: not a plain row`);
  return changed[0];
}

const optionsOf = (row: ChoiceDef) => (typeof row.options === "function" ? row.options(DEFAULT_ENV) : row.options);
const maxOf = (row: SliderDef) => (typeof row.max === "function" ? row.max(DEFAULT_ENV) : row.max);

/** A slider's values from its start, step by step, as the web's slider snaps them, with their text */
function stepsOf(row: SliderDef): { values: number[]; labels: string[] } {
  const values: number[] = [];
  const labels: string[] = [];
  const max = maxOf(row);
  const count = Math.round((max - row.min) / row.step);
  for (let i = 0; i <= count; i++) {
    const v = Number((row.min + i * row.step).toFixed(6));
    values.push(v);
    labels.push(row.format ? row.format(v, DEFAULT_ENV) : String(v));
  }
  return { values, labels };
}

/** A row as the screen draws it; `key` for a plain row, `special` for one the screen writes its own way */
function described(row: RowDef, special?: string) {
  const own = PORT_TEXT[row.id];
  const out: Record<string, unknown> = {
    id: row.id,
    kind: row.kind,
    label: row.label,
    hint: own && "hint" in own ? own.hint : textOf(row.hint),
    advanced: Boolean(row.advanced),
  };
  if (own?.off) out.off = own.off;
  if (special) out.special = special;
  else out.key = keyOf(row);
  out.def = own?.def ?? row.read(DEFAULT_ENV);
  if (row.kind === "slider") {
    Object.assign(out, { min: row.min, max: maxOf(row), step: row.step, ...stepsOf(row) });
    if (row.mark !== undefined) out.mark = row.mark;
  }
  if (row.kind !== "toggle" && row.kind !== "slider") {
    out.options = optionsOf(row).filter((o) => !own?.options || own.options.includes(o.id)).flatMap((o) => [
      ...(own?.added ?? []).filter((a) => a.before === o.id).map(({ id, label, detail }) => ({ id, label, detail })),
      {
        id: o.id,
        label: own?.labels?.[o.id] ?? o.label,
        ...(own?.details?.[o.id] ?? o.detail ? { detail: own?.details?.[o.id] ?? o.detail } : {}),
      },
    ]);
    // (With options left out, as many across as there are)
    if (row.columns !== undefined && !own?.options) out.columns = textOf(row.columns);
  }
  return out;
}

const rows: Record<string, unknown> = {};
const add = (row: RowDef, special?: string) => {
  if (rows[row.id]) throw new Error(`${row.id} twice`);
  rows[row.id] = described(row, special);
};

// Driving
add(assistLevel, "assistLevel");
const levelWrites = Object.fromEntries(
  optionsOf(assistLevel).map((o) => [o.id, writes(assistLevel, o.id)]),
);
for (const row of [racingLine, ...RACING_LINE_OPTION_ROWS, ghost, pitGuide, autoGearbox, autoClutch, autoOvertake, controllerSteerAssist, throttleHelp, brakeHelp, pedalHelpStrength, realism, practiceDamage]) add(row);
for (const row of [...assistSliders("keyboard"), ...assistSliders("controller")]) add(row);
// Controls
for (const row of keyboardFeel) add(row);
add(steeringFeel(setupText.steeringFeel.feel), "padSensitivity");
add(steerStick);
for (const row of freeLookRows) add(row);
const PAD_ROWS = ["steeringRate", "deadzone", "outerDeadzone", "linearity", "throttleGamma", "brakeGamma", "stickPedalDeadzone"];
for (const id of PAD_ROWS) add(controllerFineTuning.find((r) => r.id === id)!);
// The wheel step's own rows (WheelStep.tsx: wheelTypeRow, invertRow), made as it makes them
add(
  choice("tiles", {
    id: "wheelType",
    label: setupText.wheel.type,
    columns: 2,
    options: [
      { id: "direct_drive", label: setupText.wheel.directDrive, detail: setupText.wheel.directDriveDetail },
      { id: "belt_gear", label: setupText.wheel.beltGear, detail: setupText.wheel.beltGearDetail },
    ],
    ...wheel("type"),
  }),
);
for (const row of [...wheelSteerFilters, wheelBrakeCurve]) add(row);
// Force feedback
add(ffbOn);
add(ffbStrength);
add(toggle({ id: "ffbInvert", label: setupText.forces.invert, hint: setupText.forces.invertHint, ...wheel("ffbInvert") }));
for (const row of ffbEffects) add(row);
for (const row of ffbFineTuning) add(row, row.id === "ffbCurve" ? "ffbCurve" : undefined);
add(collisionGuard);
// The Profile pane's telemetry card (its port row is the pane's own: the port's, in SettingsScreen.qml)
add(telemetryOut);
// Display, audio
add(defaultView, "camera");
// 0 in the port's settings is the car's own
add(fieldOfView, "fieldOfView");
for (const row of [headMovement, helmetCam, helmetCamStrength]) add(row);
add(driverBody);
add(carMirrors);
add(mirror);
add(speedUnit);
add(temperatureUnit);
add(pressureUnit);
// The HUD's
add(hudSize);
add(radar);
add(playerNames);
add(hudAdvanced.find((row) => row.id === "splitGaps")!);
add(deltaBar);
add(lapSummary);
add(engineeringTelemetry);
add(hudAdvanced.find((row) => row.id === "inputTrace")!);
add(fpsCounter);
add(shiftBeep);
add(hudAdvanced.find((row) => row.id === "mapMode")!);
add(noticeSize);
add(raceMessages);
add(preRaceShow);
add(fullPodium);
for (const row of gtLikeRows) add(row);
for (const row of GT_SIM_ROWS) add(row);
// No car here has a battery
for (const row of [...TINYPEDAL_CORE_ROWS, ...TINYPEDAL_EXTRA_ROWS]) if (row.id !== "tinyPedal.electricMotor") add(row);
add(raceEventCards);
add(hudAdvanced.find((row) => row.id === "towerGaps")!);
add(hudAdvanced.find((row) => row.id === "mfdAutoCollapse")!);
for (const row of [quality, sharpLow, sharpen]) add(row);
// Their options are words, the settings numbers
add(renderScale, "renderScale");
add(frameRate, "fpsCap");
add(roadDetailBlur);
// What Auto stands for changes with the preset: SettingsScreen says it
add(maxVisibleCars);
for (const row of cameraFeelRows) add(row);
for (const row of [masterVolume, kerbVolume, mute, uiSoundOn, uiSoundSet, uiSoundVolume, spotterVolume, spotterOn, spotterVoice, spotterRadio, menuMusic, raceMusicOn, raceMusic, replayMusic]) add(row);

// What the assist levels write besides the preset (auto clutch on below Sim), the presets' sliders, the feels'
const special = {
  // The port has no device setting for the controller's assist: that field is left out
  assistLevels: Object.fromEntries(
    Object.entries(levelWrites).map(([id, w]) => [
      id,
      Object.fromEntries(Object.entries(w).filter(([k]) => ["assistPreset", "autoClutch", "racingLine"].includes(k))),
    ]),
  ),
  assistSliders: ASSIST_SLIDERS.map((s) => ({ key: s.key, step: s.step })),
  steeringPresets: [
    ...ASSIST_PRESETS.map((p) => ({ id: p.id, label: p.label, detail: assistPresetDetail(p.tuning), tuning: p.tuning })),
  ],
  padSensitivity: PAD_SENSITIVITY,
  wheelRotations: [...WHEEL_ROTATION_PRESETS],
  rotationMin: ROTATION_MIN_DEG,
  rotationMax: ROTATION_MAX_DEG,
};

const texts = {
  screen: settingsText.screen,
  field: settingsText.field,
  values: settingsText.values,
  driving: settingsText.driving,
  sharpLowOff: settingsText.rows.sharpLow.off,
  cockpitFovDeg: settingsText.rows.cockpitFovDeg,
  helmetCam: { offLocked: settingsText.rows.helmetCam.offLocked, off: settingsText.rows.helmetCamStrength.off },
  audio: {
    sound: settingsText.audio.sound,
    interfaceSound: settingsText.audio.interfaceSound,
    interfaceSoundOff: settingsText.rows.uiSound.off,
    cockpitCues: settingsText.audio.cockpitCues,
    spotterOff: settingsText.rows.spotter.off,
    music: settingsText.audio.music,
    menuTracks: settingsText.audio.menuTracks,
    raceTracks: settingsText.audio.raceTracks,
    resultsTracks: settingsText.audio.resultsTracks,
    raceMusicOff: settingsText.rows.raceMusic.off,
  },
  // The port has no time trial yet
  maxVisibleCars: settingsText.rows.maxVisibleCars.options,
  profile: settingsText.profile.driver,
  realism: { casual: gameText.realism.casualDetail, standard: gameText.realism.standardDetail, full: gameText.realism.fullDetail },
  practiceDamage: { ...settingsText.rows.practiceDamage.hints, off: settingsText.rows.practiceDamage.hints.off.replace(" or time trial", "") },
  steeringPreset: settingsText.rows.steeringPreset,
  steeringFeel: setupText.steeringFeel,
  keyboard: { feel: setupText.keyboard.feel },
  fineTuning: { title: setupText.fineTuning.title },
  wheel: {
    ...setupText.wheel,
    rotationHint: setupText.wheel.rotationHint
      .replace("{f1}", String(CAR_WHEEL_LOCKS_DEG.lc26))
      .replace("{gt3}", String(CAR_WHEEL_LOCKS_DEG["amg-gt3"]))
      .replace("{road}", String(CAR_WHEEL_LOCKS_DEG.liana)),
  },
  display: {
    camera: {
      ...Object.fromEntries(
        (["title", "adjustSeat", "adjustSeatHint", "adjustSeatOff", "adjust", "resetSeats", "resetSeatsOff", "resetSeatsButton",
          "resetSeatsTitle", "resetSeatsConfirm", "resetSeatsBody", "freeCamera", "freeCameraHint", "tvCamera"] as const).map((k) => [k, settingsText.display.camera[k]]),
      ),
      speedTitle: settingsText.display.camera.speedTitle,
      // No headset or three screens in the port
      speedDescription: settingsText.display.camera.speedDescription.replace(", in VR, and on three screens", ""),
    },
    interface: settingsText.display.interface,
    hud: { title: settingsText.display.hud.title, gtLikeTitle: settingsText.display.hud.gtLikeTitle, gtLikeDescription: settingsText.display.hud.gtLikeDescription },
    gtSim: { title: settingsText.display.gtSim.title },
    tinyPedal: { ...settingsText.display.tinyPedal, extraDescription: "Optional engineering widgets for G-force, tyre pressures, wheel load, suspension and pit stops." },
    graphics: { title: settingsText.display.graphics.title },
  },
  pedals: setupText.pedals,
  calibration: setupText.calibration,
  inputCheck: setupText.inputCheck,
  tuning: setupText.tuning,
  forces: setupText.forces,
  carForce: { ...setupText.perCar, gainHint: settingsText.rows.ffbGain.hintOwn, minForceHint: settingsText.rows.ffbMinForce.hintOwn },
  freeLook: { title: setupText.freeLook.title, offStickPedals: settingsText.rows.freeLook.offStickPedals, offSteerStick: settingsText.rows.freeLook.offSteerStick, off: settingsText.rows.freeLookRange.off },
  // The bindings' cards
  keyBindings: setupText.keyBindings,
  fixedKeys: setupText.fixedKeys,
  padButtons: setupText.padButtons,
  wheelButtons: setupText.wheelButtons,
  keyActions: {
    ...gameText.keyActions,
    // The port's own two
    usage: "Computer use",
    odometer: "Odometer",
  },
  padActions: gameText.padActions,
  padLayouts: gameText.padLayouts,
  padPedals: gameText.pedals,
  padButtonNames: PAD_BUTTON_NAMES,
  // Those that every family calls the same: the D-pad's
  padButtonLabels: Array.from({ length: 17 }, (_, b) => padButtonLabel(b)),
};

const header = `// Written by native/tools/export-settings-rows.ts from the web version's settings rows: don't edit by hand
.pragma library
`;
writeFileSync(
  OUT,
  `${header}
var rows = ${JSON.stringify(rows, null, 1)};

var special = ${JSON.stringify(special, null, 1)};

var texts = ${JSON.stringify(texts, null, 1)};
`,
);
console.log(`${Object.keys(rows).length} rows in ${path.relative(process.cwd(), OUT)}`);
