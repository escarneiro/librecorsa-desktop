/**
 * What the web version's car sound (src/lib/sim/CarAudio.ts and lc26-audio.ts) plays for scripted drives, in
 * Chromium, for tests/car_sound_test.cpp.
 *
 * The web's own code is bundled as it is and played in an OfflineAudioContext that stops every 768 frames (16 ms at
 * 48 kHz) for the next frame of telemetry, as a browser's frame loop would hand it. Math.random is replaced by
 * mulberry32 from a fixed seed (audio/sound_random.hpp has the same), so the noise and the loops' starting points are
 * the same on both sides.
 * The bundled engine loops are served as made-up loops at 48 kHz (`madeUpLoop`, the test makes the same): the real
 * ones are at 44.1 kHz, and SDL converts a rate as Chromium doesn't, which tests/sound_graph_test.cpp checks apart.
 *
 * The Bonneville's drives play its bank as its manifest has it, but with made-up files of its files' lengths
 * (`bonnevilleBank`): libvorbis is built with -ffast-math, so each build of it decodes a little differently (within
 * 2e-7 of Chromium's FFmpeg), and these drives, near the compressor's knee, turn that into up to 3e-5. Decoding the
 * Ogg files is checked apart, in tests/sound_graph_test.cpp.
 *
 * Chromium plays a sound bank's drives a little differently each time (by up to 1e-4, in high-frequency detail, in
 * some tens of steps: neither keeping every node alive nor leaving out the one-shots' `onended` changes it), so
 * those are played RUNS times and the most each step varies is stored with the drive (`spread`).
 *
 * Needs /usr/bin/chromium (or CHROMIUM; the stored ones are from 157.0.8103.38). From the repository's root:
 *   npx tsx native/tools/car-sound-reference.ts
 * ONLY="part of a name" plays those drives alone; OUT=folder writes there (both for trials).
 * Writes native/tests/car_sound_scenarios.json (the drives) and native/tests/car_sound_reference.f32: per drive, the
 * left channel of the first 128 frames after each frame of telemetry, where its changes come in; then, for a drive
 * marked `stereo`, the right channel's. In the others the right is the same (checked here).
 */

import { existsSync, readFileSync, statSync, writeFileSync } from "node:fs";
import path from "node:path";
import { build } from "esbuild";
import { chromium } from "playwright-core";
import { filesOf, loop, madeUpBank, madeUpSound, SAMPLE_RATE, shot, sweep, wav, type BankFile } from "./made-up-bank";

/** Frames of sound between two frames of telemetry */
const STEP = 768;
/** Of each step, the frames stored */
const KEPT = 128;
const SEED = 0x5eed1234;
/** Times a bank's drive is played, to measure Chromium's spread */
const RUNS = 6;
const BANK = "test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/audio/";

type Surface = "asphalt" | "kerb" | "grass" | "runoff";

/** One frame of what CarAudioEngine reads, as the native CarSoundInputs has it */
interface Frame {
  speedKmh: number;
  rpm: number;
  throttle: number;
  brake: number;
  gear: number;
  tcCut: number;
  /** The traction control cutting (the web's F1 2026 telemetry gives it; the banks' cut loops play by it) */
  tcActive: boolean;
  /** The driven wheels' mean speed (rad/s) and the torque of both, as every car of the web's tells them */
  shaftRadS: number;
  shaftNm: number;
  stalled: boolean;
  boostBar: number;
  slipRatios: number[];
  slipAnglesDeg: number[];
  loadsN: number[];
  /** What the contact rig hears: both slips together, the discs' heat, the dirt on the tyres, the place on the lap */
  combinedSlips: number[];
  brakeTempsC: number[];
  tyreDirt: number[];
  along: number;
  /** The front's share of the braking (percent), 56 if not given */
  brakeBiasPct?: number;
  suspensionMs: number[];
  surface: Surface;
  /** An electric motor's power (kW, below 0 when it charges) and speed, and that it drives alone */
  mguKw?: number;
  mguRpm?: number;
  iceOff?: boolean;
  /** What each wheel is on, where they differ, and the kerbs' level where it isn't 1 */
  wheelSurfaces?: Surface[];
  kerbVolume?: number;
  interior: boolean;
  paused: boolean;
  muted: boolean;
}

interface Drive {
  name: string;
  /**
   * scirocco: no bank, the bundled WAV loops under the synthesised voices; synth: not even those (missing);
   * madeup: a bank (`bank`: a made-up one, or the Bonneville's manifest) of made-up files; local: the bank in
   * `folder` (BANK=folder, a trial: never stored with the others)
   */
  car: "scirocco" | "synth" | "madeup" | "local";
  folder?: string;
  bank?: { manifest: Record<string, unknown>; files: BankFile[] };
  limiterRpm: number;
  physicsLimiterRpm?: number;
  /** An open car with open wheels, not a closed one */
  open?: boolean;
  /** It sounds different left and right */
  stereo?: boolean;
  frames: Frame[];
  /**
   * A bank's drive: Chromium plays it a little differently from run to run (see car_sound_test.cpp). Per step (of
   * those it varies in, by index), the most the other runs' kept frames are off the stored one
   */
  spread?: Record<number, number>;
}

const round = (x: number, places = 4) => Math.round(x * 10 ** places) / 10 ** places;
const clamp = (x: number, lo: number, hi: number) => Math.min(hi, Math.max(lo, x));
const smooth = (x: number) => {
  const t = clamp(x, 0, 1);
  return t * t * (3 - 2 * t);
};

/** Frames in each made-up engine loop */
const LOOP_FRAMES = 72000;

/**
 * The made-up engine loop for a layer (0 low, 1 mid, 2 high, 3 top, 4 overrun): a tone at 110 (layer + 1) Hz and noise
 * (the xorshift of tools/audio-reference.ts, seeded layer + 1), as float32
 */
function madeUpLoop(layer: number): Float32Array {
  const out = new Float32Array(LOOP_FRAMES);
  let s = layer + 1;
  for (let n = 0; n < LOOP_FRAMES; n++) {
    s ^= s << 13;
    s >>>= 0;
    s ^= s >>> 17;
    s ^= s << 5;
    s >>>= 0;
    const noise = (s / 4294967296) * 2 - 1;
    out[n] = 0.5 * Math.sin((2 * Math.PI * 110 * (layer + 1) * n) / SAMPLE_RATE) + 0.25 * noise;
  }
  return out;
}

const LOOP_NAMES = ["v6_low", "mid_bark", "high_roar", "top_scream", "overrun"];

/** A drive from a script: the controls at each moment, the rest worked out roughly as a car would have them */
function drive(
  name: string,
  car: Drive["car"],
  limiterRpm: number,
  seconds: number,
  at: (t: number) => Partial<Frame> & { rpm: number; speedKmh: number; throttle: number; gear: number },
  physicsLimiterRpm?: number,
  bank?: Drive["bank"],
): Drive {
  const frames: Frame[] = [];
  const count = Math.round((seconds * SAMPLE_RATE) / STEP);
  let along = 0;
  for (let k = 0; k < count; k++) {
    const t = (k * STEP) / SAMPLE_RATE;
    const f = at(t);
    const slip = f.slipRatios ?? [0.01, 0.01, 0.02 + 0.03 * f.throttle, 0.02 + 0.03 * f.throttle];
    frames.push({
      speedKmh: round(f.speedKmh, 3),
      rpm: Math.round(f.rpm),
      throttle: round(f.throttle),
      brake: round(f.brake ?? 0),
      gear: f.gear,
      tcCut: round(f.tcCut ?? 0, 3),
      tcActive: f.tcActive ?? false,
      shaftRadS: round(f.shaftRadS ?? f.speedKmh / 3.6 / 0.33, 3),
      shaftNm: Math.round(f.shaftNm ?? 2600 * f.throttle - 400),
      stalled: f.stalled ?? false,
      boostBar: round(f.boostBar ?? 1, 2),
      slipRatios: slip.map((s) => round(s)),
      slipAnglesDeg: (f.slipAnglesDeg ?? [1.5 * Math.sin(t), 1.5 * Math.sin(t), Math.sin(t), Math.sin(t)]).map((s) => round(s)),
      combinedSlips: (f.combinedSlips ?? slip.map((s, i) => Math.hypot(s / 0.1, (f.slipAnglesDeg?.[i] ?? 1) / 8))).map((s) => round(s)),
      brakeTempsC: (f.brakeTempsC ?? [380, 380, 340, 340]).map(Math.round),
      tyreDirt: (f.tyreDirt ?? [0, 0, 0, 0]).map((s) => round(s, 3)),
      along: round(f.along ?? along, 3),
      brakeBiasPct: f.brakeBiasPct,
      loadsN: (f.loadsN ?? [3600 + 400 * Math.sin(2 * t), 3600 - 400 * Math.sin(2 * t), 3000, 3000]).map(Math.round),
      suspensionMs: (f.suspensionMs ?? [0.1, -0.08, 0.06, -0.05].map((a, i) => a * Math.sin(7 * t + i))).map((s) => round(s)),
      surface: f.surface ?? (f.wheelSurfaces?.includes("kerb") ? "kerb" : "asphalt"),
      wheelSurfaces: f.wheelSurfaces,
      mguKw: f.mguKw === undefined ? undefined : round(f.mguKw, 2),
      mguRpm: f.mguRpm === undefined ? undefined : Math.round(f.mguRpm),
      iceOff: f.iceOff,
      kerbVolume: f.kerbVolume,
      interior: f.interior ?? false,
      paused: f.paused ?? false,
      muted: f.muted ?? false,
    });
    along += ((f.speedKmh / 3.6) * STEP) / SAMPLE_RATE;
  }
  return { name, car, bank, limiterRpm, physicsLimiterRpm, frames };
}

/** A sound file's frames and channels, from its Ogg pages (48 kHz only, as the made-up files are) */
function oggShape(file: string): { frames: number; channels: number } {
  const bytes = readFileSync(file);
  // The identification header: "\x01vorbis", its version, then the channels and the rate
  const id = bytes.indexOf(Buffer.from("\x01vorbis", "latin1"));
  if (id < 0) throw new Error(`${file}: not Ogg Vorbis`);
  const channels = bytes[id + 11];
  const rate = bytes.readUInt32LE(id + 12);
  if (rate !== SAMPLE_RATE) throw new Error(`${file}: ${rate} Hz, where ${SAMPLE_RATE} is wanted`);
  // The last page's granule position: the frames in the file, as libvorbisfile counts them
  const frames = Number(bytes.readBigUInt64LE(bytes.lastIndexOf(Buffer.from("OggS")) + 6));
  return { frames, channels };
}

/** The Bonneville's bank as its manifest has it, each file made up at the real one's length and channels */
function bonnevilleBank(): Drive["bank"] {
  const manifest = JSON.parse(readFileSync(`${BANK}manifest.json`, "utf8"));
  const files = filesOf(manifest).map((name, i) => ({
    name,
    ...oggShape(`${BANK}${name}`),
    tone: 70 + 23 * i,
    seed: 301 + i,
    present: true,
  }));
  return { manifest, files };
}

/** A race car's bank: loops crossfaded by the revs, a turbo, a whine, the stock one-shots, pops and rpm shots */
function raceBank(manual: boolean): Record<string, unknown> {
  return {
    sampleRate: SAMPLE_RATE,
    loopSeconds: 0.5,
    engine: {
      ext: [4000, 8000, 12000].flatMap((rpm) => [
        loop(`engine_ext_on_${rpm}.wav`, "on", "rpm", rpm),
        loop(`engine_ext_off_${rpm}.wav`, "off", "rpm", rpm),
      ]),
      int: [5000, 11000].flatMap((rpm) => [
        loop(`engine_int_on_${rpm}.wav`, "on", "rpm", rpm),
        loop(`engine_int_off_${rpm}.wav`, "off", "rpm", rpm),
      ]),
    },
    turbo: [loop("turbo_on_05.wav", "on", "boost", 0.5), loop("turbo_on_15.wav", "on", "boost", 1.5), loop("turbo_off_10.wav", "off", "boost", 1.0)],
    transmission: [
      loop("trans_on_100.wav", "on", "drivetrainSpeed", 100, { gain: [[0, 1], [300, 0.7]] }),
      loop("trans_on_220.wav", "on", "drivetrainSpeed", 220),
      loop("trans_off_150.wav", "off", "drivetrainSpeed", 150),
    ],
    oneshots: [
      shot("oneshot_gear_up.wav", "gear_up"),
      shot("oneshot_gear_down.wav", "gear_down"),
      shot("oneshot_shift_cut.wav", "shift_cut"),
      shot("oneshot_limiter.wav", "limiter"),
      shot("oneshot_blowoff.wav", "blowoff"),
      shot("oneshot_pop_1.wav", "pop_ext"),
      shot("oneshot_pop_2.wav", "pop_ext"),
      shot("oneshot_backfire_ext.wav", "backfire_ext"),
      shot("oneshot_backfire_int_stereo.wav", "backfire_int"),
    ],
    throttleCurve: { ext: [[0, 0], [0.5, 0.7], [1, 1]], int: [] },
    lift: { popMinRpm: 6000, crackleMinRpm: 6500, downshiftPopChance: 0.8 },
    limiterRetriggerS: 0.5,
    skid: { ext: { file: "skid_ext.wav", channels: 1, rms: 0.1 }, int: { file: "skid_int.wav", channels: 1, rms: 0.1 } },
    tractionControl: { file: "tc.wav", channels: 1, rms: 0.1 },
    wind: { file: "wind.wav", channels: 1, rms: 0.1 },
    tyreRolling: { file: "rolling.wav", channels: 1, rms: 0.1 },
    bodywork: { file: "bodywork.wav", channels: 1, rms: 0.1 },
    rpmShots: {
      ext: [{ file: "shot_ext.wav", channels: 1, seconds: 0.2, rpm: 10000, range: [9500, null], gain: [[9000, 0.2], [12000, 0.6]], throttle: [[0, 0.3], [1, 1]], delayS: 0.012 }],
      int: [{ file: "shot_int.wav", channels: 1, seconds: 0.2, rpm: 9000, range: [8500, 10500], gain: [[0, 0.5]], throttle: [[0, 1]] }],
    },
    ...(manual
      ? { shift: { style: "manual", clutchS: 0.3 } }
      : {
          shift: { style: "sequential", cutS: 0.07 },
          viewTone: { int: { peakHz: 220, peakDb: 5, peakQ: 1.4, shelfHz: 2500, shelfDb: -4 } },
          loadFilter: { coastHz: 700, loadHz: 7000, tauS: 0.04 },
        }),
  };
}

/** The race car's with its engine from recorded sweeps: only the files the web fetches then, without its loops' */
function sweptBank(more: Record<string, unknown>): Drive["bank"] {
  const lengths = { ext_on: 150000, ext_off: 130000, exhaust_on: 140000, exhaust_off: 120000 };
  const manifest = {
    ...raceBank(false),
    granular: {
      tracks: [
        sweep("sweep_ext_on.wav", "on", "engine", 3500, 12800, lengths.ext_on, 7),
        sweep("sweep_ext_off.wav", "off", "engine", 12800, 3200, lengths.ext_off, 11),
        sweep("sweep_exhaust_on.wav", "on", "exhaust", 3500, 12800, lengths.exhaust_on, 13),
        sweep("sweep_exhaust_off.wav", "off", "exhaust", 12800, 3200, lengths.exhaust_off, 17),
      ],
      mix: { ext: { engine: 0.4, exhaust: 0.8 }, int: { engine: 0.9 } },
      ...more,
    },
  };
  const made = madeUpBank(manifest);
  const loops = new Set(["ext", "int"].flatMap((v) => (manifest as any).engine[v].map((e: { file: string }) => e.file)));
  return {
    manifest,
    files: made.files
      .filter((f) => !loops.has(f.name))
      .map((f) => ({ ...f, frames: (lengths as Record<string, number>)[f.name.replace(/^sweep_|\.wav$/g, "")] ?? f.frames })),
  };
}

/**
 * A bank as port_ac_bank.py ports one from its FMOD events: loops at their own gains, a whine through live EQs, the
 * source's backfire, the throttle-cut shift with its blip, skid, traction control and ambient loops with their own
 * curves, and two files missing
 */
function portedBank(): Record<string, unknown> {
  return {
    sampleRate: SAMPLE_RATE,
    loopSeconds: 0.5,
    engine: {
      ext: [
        loop("engine_ext_on_3000.wav", "on", "rpm", 3000, { gain: [[1000, 1], [4000, 0.6], [6000, 0]], throttle: [[0, 0.4], [1, 1]] }),
        loop("engine_ext_on_6000.wav", "on", "rpm", 6000, { gain: [[3000, 0], [5000, 1], [8000, 1]], rate: [[1000, 0.3], [8000, 1.4]] }),
        loop("engine_ext_off_3000.wav", "off", "rpm", 3000, { gain: [[1000, 1], [7000, 0.3]] }),
        loop("engine_ext_off_6000.wav", "off", "rpm", 6000, { gain: [[2000, 0], [7000, 1]] }),
      ],
      int: [
        loop("engine_int_on_4000.wav", "on", "rpm", 4000, { gain: [[0, 1]] }),
        loop("engine_int_off_4000.wav", "off", "rpm", 4000, { gain: [[0, 0.8]] }),
      ],
    },
    flatEngine: true,
    rpmFloor: 600,
    throttleGain: { ext: { on: [[0, 0], [1, 1]], off: [[0, 1], [1, 0.2]] }, int: { on: [[0, 0.1], [1, 1]], off: [[0, 1], [1, 0]] } },
    turbo: [],
    transmission: [
      loop("trans_low.wav", "on", "drivetrainSpeed", 60, {
        gain: [[0, 0], [40, 1], [120, 0.2]],
        rate: [[1, 1 / 60], [250, 250 / 60]],
        eq: [
          { db: [0, -4, 3], hz: [300, 2500], slope: 0 },
          { db: [-2, 0, -70], hz: [150, 5000], slope: 2 },
        ],
      }),
      loop("trans_high.wav", "on", "drivetrainSpeed", 160, {
        gain: [[80, 0], [160, 1], [250, 1]],
        throttle: [[0, 0.5], [1, 1]],
        rpm: [[2000, 0.4], [7000, 1]],
        eq: [{ db: [2, 0, -3], hz: [500, 4000], slope: 1 }],
      }),
      loop("trans_off_missing.wav", "off", "drivetrainSpeed", 100),
    ],
    transmissionMix: { throttleGain: [[0, 0.6], [1, 1]], view: { ext: 0.8, int: 1.3 }, maxSpeed: 220 },
    oneshots: [
      shot("oneshot_gear_up_ext.wav", "gear_up_ext", { gain: 0.9, rate: 1.1 }),
      shot("oneshot_gear_down_ext.wav", "gear_down_ext", { gain: 0.8 }),
      shot("oneshot_gear_up_int.wav", "gear_up_int"),
      // (A rate without a gain is not played: the web version reads them together)
      shot("oneshot_gear_down_int.wav", "gear_down_int", { rate: 0.9 }),
      shot("oneshot_backfire_ext_1.wav", "backfire_ext", { gain: 0.7 }),
      shot("oneshot_backfire_ext_2.wav", "backfire_ext", { gain: 0.6, rate: 0.95 }),
      shot("oneshot_backfire_int.wav", "backfire_int"),
      shot("oneshot_limiter.wav", "limiter", { gain: 0.5 }),
      shot("oneshot_blowoff.wav", "blowoff"),
      shot("oneshot_pop_missing.wav", "pop_ext"),
    ],
    backfire: {
      triggerGas: 0.7,
      maxGas: 0.15,
      minRpm: 2500,
      maxRpm: 7500,
      throttleGain: { ext: [[0, 1], [0.15, 0.6]], int: [[0, 0.7]] },
      chance: { ext: 0.9 },
      pitchJitterSt: { ext: 1.5 },
    },
    shift: { style: "sequential", throttleCut: true, cutS: 0.05, blip: { level: 0.7, riseS: 0.02, holdS: 0.06, endS: 0.12 } },
    skid: { ext: { file: "skid_ext.wav", channels: 1, rms: 0.1, gain: 0.6, rate: 1.1 }, int: { file: "skid_int.wav", channels: 1, rms: 0.1, rate: 0.9 } },
    tractionControl: { file: "tc.wav", channels: 1, rms: 0.1, gain: { ext: 0.5, int: 0.8 }, rate: { ext: 1.2 }, release: [[0, 1], [0.3, 0.2], [0.6, 0]] },
    wind: { file: "wind.wav", channels: 1, rms: 0.1, gain: [[0, 0], [250, 0.8]], rate: [[0, 0.8], [250, 1.2]], view: { ext: 1, int: 0.4 } },
    tyreRolling: { file: "rolling.wav", channels: 1, rms: 0.1, gain: [[0, 0], [150, 0.5]] },
    bodywork: { file: "bodywork.wav", channels: 1, rms: 0.1, param: "bodywork", gain: [[0, 0], [1, 1]], view: { ext: 0, int: 1 } },
    lift: { popMinRpm: 4000, crackleMinRpm: 5000 },
    limiterRetriggerS: 0.6,
  };
}

/**
 * A road car's bank that leaves the rest to the web version's defaults: no lift, cut or limiter timing of its own,
 * three gear-up sounds, no blow-off or pops (so its backfire stands in), a whine at its own gains through the mix,
 * the rpm sheet's shots outside only, and the traction control at its own rate
 */
function roadBank(): Record<string, unknown> {
  return {
    sampleRate: SAMPLE_RATE,
    loopSeconds: 0.5,
    engine: {
      ext: [3000, 6000, 9000].flatMap((rpm) => [
        loop(`engine_ext_on_${rpm}.wav`, "on", "rpm", rpm),
        loop(`engine_ext_off_${rpm}.wav`, "off", "rpm", rpm),
      ]),
      int: [4000, 8000].flatMap((rpm) => [
        loop(`engine_int_on_${rpm}.wav`, "on", "rpm", rpm),
        loop(`engine_int_off_${rpm}.wav`, "off", "rpm", rpm),
      ]),
    },
    turbo: [loop("turbo_on_10.wav", "on", "boost", 1.0)],
    transmission: [
      loop("trans_on_80.wav", "on", "drivetrainSpeed", 80, { gain: [[0, 0.2], [80, 1], [200, 0.4]] }),
      loop("trans_on_180.wav", "on", "drivetrainSpeed", 180, { gain: [[60, 0], [180, 1]] }),
    ],
    transmissionMix: { throttleGain: [[0, 0.5], [1, 1]], view: { ext: 1, int: 0.6 } },
    oneshots: [
      shot("oneshot_gear_up_1.wav", "gear_up"),
      shot("oneshot_gear_up_2.wav", "gear_up"),
      shot("oneshot_gear_up_3.wav", "gear_up"),
      shot("oneshot_gear_down.wav", "gear_down"),
      shot("oneshot_shift_cut.wav", "shift_cut"),
      shot("oneshot_limiter.wav", "limiter"),
      shot("oneshot_backfire_ext.wav", "backfire_ext"),
      shot("oneshot_backfire_int.wav", "backfire_int"),
    ],
    throttleCurve: { ext: [], int: [] },
    tractionControl: { file: "tc.wav", channels: 1, rms: 0.1, gain: { ext: 0.7, int: 0.5 } },
    rpmShots: {
      ext: [
        { file: "shot_low.wav", channels: 1, seconds: 0.2, rpm: 6000, range: [5000, 7500], gain: [[0, 0.5]], throttle: [[0, 0.2], [1, 1]] },
        { file: "shot_high.wav", channels: 1, seconds: 0.2, rpm: 8500, range: [7500, null], gain: [[7000, 0.3], [9500, 0.7]], throttle: [[0, 1]] },
      ],
    },
    shift: { style: "sequential" },
  };
}

/**
 * A bank with its gearbox's and turbo's own events: turbo loops at their own gains with a blow-off, the transmission by
 * the driveshafts, the whine of the pair in gear, every pair's mesh on both flanks (the cockpit's its own), the traction
 * control and the limiter per view, and a car with no wind. `plain`: none of what is optional in those, no driveline (so
 * the pedal sets the load), one pair of gears missing a file, and the mesh in both views
 */
function gearboxBank(plain: boolean): Record<string, unknown> {
  const gears = (at: string, ratios: number[]) =>
    ratios.map((ratio, i) => ({
      drive: `mesh_${at}_${i + 1}_drive.wav`,
      coast: `mesh_${at}_${i + 1}_coast${plain && i === 1 ? "_missing" : ""}.wav`,
      shaftHz: 100 + 10 * i,
      ...(plain ? {} : { ratio }),
    }));
  return {
    sampleRate: SAMPLE_RATE,
    loopSeconds: 0.5,
    engine: {
      ext: [loop("engine_ext_on.wav", "on", "rpm", 6000, { gain: [[0, 0.25]] }), loop("engine_ext_off.wav", "off", "rpm", 6000, { gain: [[0, 0.2]] })],
      int: [loop("engine_int_on.wav", "on", "rpm", 6000, { gain: [[0, 0.25]] }), loop("engine_int_off.wav", "off", "rpm", 6000, { gain: [[0, 0.2]] })],
    },
    flatEngine: true,
    rpmFloor: 500,
    throttleCurve: { ext: [[0, 0], [1, 1]], int: [[0, 0], [1, 1]] },
    turbo: [
      loop("turbo_spool.wav", "on", "boost", 0.4, { gain: [[0, 0.1], [0.5, 0.6], [1.2, 0.3]], ...(plain ? {} : { rate: [[0, 0.6], [1.2, 1.5]], throttle: [[0, 0.3], [1, 1]] }) }),
      loop("turbo_full.wav", "on", "boost", 1.0, { gain: [[0.4, 0], [1.2, 0.7]] }),
    ],
    turboMix: { view: { ext: 0.7, int: 1.1 }, maxBoost: 1.1, bovBelow: 0.45, ...(plain ? {} : { bovThrottle: [[0, 0.9], [0.5, 0]] }) },
    transmission: [
      loop("trans_on_60.wav", "on", "drivetrainSpeed", 60),
      loop("trans_on_180.wav", "on", "drivetrainSpeed", 180),
      loop("trans_off_100.wav", "off", "drivetrainSpeed", 100),
    ],
    ...(plain ? {} : { driveline: { kmhPerRadS: 1.2, torqueRefNm: 2000, coastTorqueRefNm: 500, floor: 0.1, gain: { ext: 0.4 } } }),
    gearWhine: { file: "whine.wav", channels: 1, rms: 0.1, baseHz: 1700, teeth: [15, 18, 21, 23], ...(plain ? {} : { floor: 0.05, gain: { int: 0.5, ext: 0.15 } }) },
    gearMesh: {
      gears: gears("ext", [11.2, 8.1, 6.2, 5.0]),
      ...(plain
        ? { speedLevel: { dbPerDoubling: 4 } }
        : { speedLevel: { dbPerDoubling: 6, refHz: 130 }, floor: 0.3, gain: { ext: 0.6, int: 0.9 }, resonances: [{ hz: 700, db: 6, q: 2 }, { hz: 1900, db: -5 }], lowpassHz: 5200 }),
    },
    ...(plain ? {} : { gearMeshInt: { gears: gears("int", [11.2, 8.1, 6.2, 5.0]), gain: { int: 0.8 }, resonances: [{ hz: 400, db: 4, q: 1.3 }] } }),
    oneshots: [
      shot("oneshot_gear_up.wav", "gear_up"),
      shot("oneshot_gear_down.wav", "gear_down"),
      shot("oneshot_limiter.wav", "limiter"),
      ...(plain ? [] : [shot("oneshot_limiter_ext.wav", "limiter_ext", { gain: 0.6 })]),
      shot("oneshot_blowoff_ext.wav", "blowoff_ext", { gain: 0.8, rate: 1.1 }),
      shot("oneshot_blowoff_int.wav", "blowoff_int"),
    ],
    lift: { popMinRpm: 20000, crackleMinRpm: 20000, downshiftPopChance: 0 },
    limiterRetriggerS: 0.4,
    tractionControl: {
      file: "tc.wav",
      channels: 1,
      rms: 0.1,
      gain: { ext: 0.5, int: 0.8 },
      ...(plain ? {} : { rate: { int: 1.15 } }),
      release: [[0, 1], [0.3, 0.2], [0.6, 0]],
      views: { ext: { file: "tc_ext.wav", channels: 1, rms: 0.1 }, int: { file: "tc_int.wav", channels: 1, rms: 0.1 } },
    },
    ...(plain ? {} : { silentEvents: ["limiter", "wind"] }),
  };
}

/** Engine revs for a gear at a road speed, from a made-up gearbox */
const revs = (speedKmh: number, gear: number, ratios: number[], idle: number) =>
  Math.max(idle, (speedKmh / 3.6 / 0.3) * ratios[gear - 1] * 3.9 * (30 / Math.PI));

function drives(): Drive[] {
  const list: Drive[] = [];
  const scirocco = [3.45, 2.1, 1.43, 1.03, 0.81];

  // Away from a standstill up through the gears, a lift and hard braking: the WAV loops, the sub-harmonic, the turbo
  // and axle whine, the wind and a squeal as the brakes bite
  list.push(
    drive("the Scirocco away, up the gears and braking", "scirocco", 6800, 6, (t) => {
      const speed = t < 0.4 ? 0 : t < 4.2 ? 165 * smooth((t - 0.4) / 3.8) : 165 - 120 * smooth((t - 4.2) / 1.6);
      const gear = t < 1.4 ? 1 : t < 2.3 ? 2 : t < 3.2 ? 3 : t < 4.8 ? 4 : 3;
      const throttle = t < 0.4 ? 0 : t < 4.2 ? (t % 0.9 < 0.1 && t > 1.3 ? 0.2 : 1) : 0;
      const brake = t > 4.3 ? 0.85 : 0;
      const slip = brake > 0 ? [-0.09, -0.09, -0.05, -0.05] : [0.01, 0.01, 0.06, 0.06];
      return {
        speedKmh: speed,
        rpm: Math.min(6900, revs(speed, gear, scirocco, 900)),
        throttle,
        brake,
        gear,
        slipRatios: slip,
        slipAnglesDeg: [3 * Math.sin(t), 3 * Math.sin(t), 2 * Math.sin(t), 2 * Math.sin(t)],
      };
    }),
  );

  // Off the road onto the grass and the run-off, sliding, the traction control cutting, then a stall
  list.push(
    drive("the Scirocco off the road, sliding and stalling", "scirocco", 6800, 5, (t) => {
      const speed = t < 3.5 ? 95 - 20 * t : Math.max(0, 25 - 20 * (t - 3.5));
      const surface: Surface = t < 0.8 ? "asphalt" : t < 2.2 ? "grass" : t < 3.4 ? "runoff" : "asphalt";
      const stalled = t > 4.1;
      return {
        speedKmh: speed,
        rpm: stalled ? 0 : Math.max(850, revs(speed, 2, scirocco, 850)),
        throttle: t < 2.5 ? 0.7 : 0,
        brake: t > 2.6 ? 0.4 : 0,
        gear: 2,
        tcCut: t > 0.9 && t < 2.0 ? 0.3 + 0.2 * Math.sin(9 * t) : 0,
        stalled,
        surface,
        slipRatios: [0.12, 0.12, 0.2, 0.2],
        slipAnglesDeg: [9, 9, 12, 12].map((a) => a * Math.sin(1.7 * t)),
        loadsN: [4200, 2600, 3900, 2400],
      };
    }),
  );

  // The bank's loops missing: the synthesised voices alone, louder
  list.push(
    drive("the synthesised engine alone", "synth", 6800, 3, (t) => {
      const speed = 40 + 30 * t;
      return { speedKmh: speed, rpm: revs(speed, 2, scirocco, 900), throttle: t < 2 ? 1 : 0, gear: 2, boostBar: 1 + 0.6 * smooth(t / 2) };
    }),
  );

  // The Bonneville's own bank: a sweep up its range on and off the throttle, from outside
  const bonneville = [2.5, 1.5, 1.0];
  list.push(
    drive(
      "the Bonneville's bank, a sweep from outside",
      "madeup",
      5100,
      6,
      (t) => {
        const gear = t < 2.6 ? 1 : t < 4.5 ? 2 : 3;
        const speed = 8 + 26 * t;
        const lift = (t > 1.6 && t < 2.1) || t > 5.2;
        return {
          speedKmh: speed,
          rpm: Math.min(5150, revs(speed, gear, bonneville, 600)),
          throttle: lift ? 0 : t < 0.3 ? 0.2 : 1,
          gear,
        };
      },
      5100,
      bonnevilleBank(),
    ),
  );

  // The same bank from the cockpit and back out (the views cross over), a pause and a mute in the middle, a skid
  list.push(
    drive(
      "the Bonneville's bank, inside, paused and muted",
      "madeup",
      5100,
      6,
      (t) => {
        const speed = 60 + 10 * Math.sin(t);
        return {
          speedKmh: speed,
          rpm: 1800 + 1500 * smooth((t % 2) / 1.4),
          throttle: 0.5 + 0.5 * Math.sin(2.3 * t),
          gear: 2,
          interior: (t > 0.5 && t < 2.4) || t > 4.6,
          paused: t > 2.6 && t < 3.1,
          muted: t > 3.5 && t < 3.9,
          slipRatios: t > 4 ? [0.3, 0.3, 0.35, 0.35] : undefined,
          slipAnglesDeg: t > 4 ? [10, 10, 14, 14] : undefined,
        };
      },
      5100,
      bonnevilleBank(),
    ),
  );

  // An engine that revs to 13,000 on the loops, so their two highest layers play too, with boost
  list.push(
    drive("a high-revving engine on the loops", "scirocco", 13000, 5, (t) => {
      const gear = Math.min(6, 1 + Math.floor(t / 0.7));
      const speed = 30 + 52 * t;
      const lift = t % 0.7 > 0.62 || (t > 4.2 && t < 4.5);
      return {
        speedKmh: speed,
        // Up from 7,000 to past 13,000 in each gear
        rpm: Math.min(13400, 7000 + 6800 * ((t % 0.7) / 0.62)),
        throttle: lift ? 0 : 1,
        gear,
        boostBar: 1 + 1.4 * smooth(t / 1.5),
      };
    }),
  );

  // The Bonneville's bank on a car whose own limiter is higher, so its revs are scaled down to the bank's; the
  // traction control cutting, then a stall with the throttle still pressed
  list.push(
    drive(
      "the Bonneville's bank on a quicker engine, stalling",
      "madeup",
      5100,
      5,
      (t) => {
        const stalled = t > 3.8;
        const speed = stalled ? Math.max(0, 70 - 40 * (t - 3.8)) : 20 + 13 * t;
        const gear = t < 1.8 ? 1 : 2;
        return {
          speedKmh: speed,
          rpm: stalled ? 0 : Math.min(6300, revs(speed, gear, bonneville, 700) * 1.2),
          throttle: t > 2.9 && t < 3.3 ? 0 : 0.9,
          gear,
          tcCut: t > 1.0 && t < 2.6 ? 0.25 + 0.2 * Math.sin(7 * t) : 0,
          stalled,
          slipRatios: [0.02, 0.02, 0.15, 0.15],
        };
      },
      6200,
      bonnevilleBank(),
    ),
  );
  // A race car's bank up the gears to the limiter, pops on the lifts and the down-shifts' blips, the turbo's
  // blow-off, the rpm sheet's shots outside and in the cockpit, a skid and the traction control's cut
  const race = [3.0, 2.3, 1.85, 1.55, 1.32, 1.15];
  list.push(
    drive(
      "a race car's bank, every part of it",
      "madeup",
      12500,
      9,
      (t) => {
        const gear = t < 4.2 ? Math.min(6, 1 + Math.floor(t / 0.8)) : t < 5.0 ? 5 : t < 5.6 ? 4 : t < 6.2 ? 3 : 4;
        const speed = t < 4.2 ? 40 + 55 * t : 270 - 22 * (t - 4.2);
        const lift = (t > 1.5 && t < 1.75) || (t > 4.2 && t < 6.3) || (t > 7.6 && t < 7.9);
        const onLimiter = t > 3.5 && t < 4.2;
        return {
          speedKmh: speed,
          rpm: onLimiter ? 12520 : Math.min(12520, revs(speed, gear, race, 1500) * 0.9),
          throttle: lift ? 0 : 1,
          gear,
          boostBar: 1 + 1.3 * smooth(t / 1.2),
          tcActive: t > 2.4 && t < 3.0,
          interior: t > 5.2 && t < 7.2,
          slipAnglesDeg: t > 6.6 && t < 7.6 ? [11, 11, 14, 14] : undefined,
          slipRatios: t > 6.6 && t < 7.6 ? [0.2, 0.2, 0.3, 0.3] : undefined,
          suspensionMs: [0.4, -0.3, 0.35, -0.2].map((a, i) => a * Math.sin(11 * t + i)),
        };
      },
      undefined,
      madeUpBank(raceBank(false)),
    ),
  );

  // The same bank on a manual gearbox: the clutch on each up-shift, crackle on the overrun, a pause and a mute
  // with the rpm sheet's shots sounding, a stall
  list.push(
    drive(
      "a race car's bank on a manual gearbox, paused, muted, stalling",
      "madeup",
      12500,
      7,
      (t) => {
        const gear = t < 3 ? 1 + Math.floor(t / 1.0) : 3;
        const speed = t < 3 ? 60 + 50 * t : Math.max(0, 210 - 70 * (t - 3));
        const stalled = t > 6.2;
        return {
          speedKmh: speed,
          rpm: stalled ? 0 : Math.min(12520, revs(speed, gear, race, 1500)),
          throttle: t < 3 ? (t % 1 > 0.85 ? 0 : 1) : t > 4.4 && t < 4.6 ? 1 : 0,
          gear,
          boostBar: 1.6,
          stalled,
          paused: t > 1.9 && t < 2.3,
          muted: t > 3.4 && t < 3.7,
          interior: t > 2.5 && t < 4.5,
        };
      },
      undefined,
      madeUpBank(raceBank(true)),
    ),
  );

  // A bank ported from FMOD events: its loops' own gains, the whine through live EQs, the throttle cut and blip on
  // each shift, the source's backfire on each lift, the traction control's cut and release, its own skid, wind,
  // tyres and bodywork, two files missing
  list.push(
    drive(
      "a bank ported from its events, every part of it",
      "madeup",
      7000,
      8,
      (t) => {
        const gear = t < 3.2 ? 1 + Math.floor(t / 0.8) : t < 4.6 ? 4 - Math.floor((t - 3.2) / 0.5) : 2 + Math.floor((t - 4.6) / 1.2);
        const speed = t < 3.2 ? 30 + 50 * t : t < 4.6 ? 190 - 60 * (t - 3.2) : 106 + 30 * (t - 4.6);
        const lift = (t > 1.3 && t < 1.6) || (t > 3.2 && t < 4.6) || (t > 6.4 && t < 6.7);
        return {
          speedKmh: speed,
          rpm: Math.min(7020, revs(speed, Math.max(1, gear), [3.2, 2.2, 1.6, 1.25, 1.0], 900)),
          throttle: lift ? 0.05 : t > 5.6 && t < 6.0 ? 0.5 : 1,
          gear: t > 6.0 && t < 6.15 ? 0 : Math.max(1, gear),
          boostBar: 1 + 1.1 * smooth(t / 1.5),
          tcActive: (t > 0.6 && t < 1.1) || (t > 5.0 && t < 5.2),
          interior: (t > 2.0 && t < 3.6) || t > 6.8,
          slipAnglesDeg: t > 4.8 && t < 5.8 ? [12, 12, 15, 15] : undefined,
          slipRatios: t > 4.8 && t < 5.8 ? [0.25, 0.25, 0.3, 0.3] : undefined,
          suspensionMs: [0.5, -0.4, 0.45, -0.3].map((a, i) => a * Math.sin(9 * t + i)),
        };
      },
      undefined,
      madeUpBank(portedBank()),
    ),
  );

  // An engine from its recorded sweeps, its silent ones waiting or turning with the crank: up the gears, held revs,
  // lifts, in the cockpit and out, revs below and above any recorded, a stall
  for (const lockstep of [false, true])
    list.push(
      drive(
        `an engine from its recorded sweeps${lockstep ? ", all in step" : ""}`,
        "madeup",
        12500,
        8,
        (t) => {
          const gear = t < 3.2 ? Math.min(4, 1 + Math.floor(t / 0.8)) : t < 4.0 ? 4 : 3;
          const speed = t < 3.2 ? 40 + 55 * t : 216 - 18 * (t - 3.2);
          const stalled = t > 7.5;
          return {
            speedKmh: speed,
            rpm: stalled ? 0 : t < 0.3 ? 2500 : t > 4.4 && t < 5.4 ? 8000 : t > 6.4 && t < 7 ? 13400 : Math.min(12520, revs(speed, gear, [3.0, 2.3, 1.85, 1.55], 1500)),
            throttle: (t > 1.5 && t < 1.75) || (t > 3.4 && t < 4.2) ? 0 : t > 5 && t < 5.4 ? 0.4 : 1,
            gear,
            boostBar: 1 + 1.3 * smooth(t / 1.2),
            interior: (t > 2 && t < 3.6) || (t > 5.2 && t < 6),
            stalled,
          };
        },
        undefined,
        sweptBank(lockstep ? { lockstep, trigger: 0.05, window: 0.02 } : {}),
      ),
    );

  // A road car's bank on the defaults: up the gears, a long time on the limiter (it sounds again by the default
  // retrigger), a lift past the default pop and crackle revs, a down-shift that pops at those revs, a pause just
  // after, a down-shift on the throttle, neutral, a lifted down-shift too low to pop, the traction control and the
  // cockpit while shifting quickly up and down on the throttle (three gear-up sounds, never one twice running)
  list.push(
    drive(
      "a road car's bank on the web's defaults",
      "madeup",
      9500,
      10,
      (t) => {
        const gear =
          t < 3 ? 1 + Math.floor(t / 0.75) : t < 5 ? 4 : t < 6.2 ? 3 : t < 6.6 ? 2 : t < 6.9 ? 0 : t < 7.5 ? 2 : t < 8 ? 1 : 1 + (Math.floor((t - 8) / 0.25) % 2);
        const rpm =
          t < 3
            ? 4500 + 5000 * ((t % 0.75) / 0.75)
            : t < 4.6
              ? 9520
              : t < 5
                ? 9400 - 1000 * (t - 4.6)
                : t < 6.2
                  ? 9300 - 800 * (t - 5)
                  : t < 6.6
                    ? 8600 - 500 * (t - 6.2)
                    : t < 6.9
                      ? 3000
                      : t < 7.5
                        ? 6200 - 1000 * (t - 6.9)
                        : t < 8
                          ? 6500 - 800 * (t - 7.5)
                          : t < 9
                            ? 6100 + 3000 * (t - 8)
                            : 6500 + 2500 * (t - 9);
        const speed = t < 3 ? 30 + 40 * t : t < 4.6 ? 150 + 6 * (t - 3) : t < 8 ? 160 - 30 * (t - 4.6) : 58 + 25 * (t - 8);
        return {
          speedKmh: speed,
          rpm,
          throttle: t < 4.6 ? 1 : t < 5.8 ? 0 : t < 6.9 ? 0.6 : t < 8 ? 0 : 1,
          gear,
          boostBar: 1.5,
          paused: t > 5.62 && t < 5.8,
          tcActive: t > 8.2 && t < 8.8,
          interior: t > 8.5 && t < 9.5,
        };
      },
      undefined,
      madeUpBank(roadBank()),
    ),
  );

  // The gearbox's and the turbo's own events: a launch with the clutch slipping (the revs far over the driveshafts'),
  // up the gears onto the limiter in both views, lifts whose boost falls through the blow-off, the overrun, neutral and
  // reverse, the traction control's cut outside and in the cockpit, a stall with boost
  const box = [2.9, 2.1, 1.6, 1.3];
  for (const plain of [false, true])
    list.push(
      drive(
        plain ? "a bank of a gearbox's own events, on their defaults" : "a bank of a gearbox's and a turbo's own events",
        "madeup",
        8000,
        9,
        (t) => {
          const gear = t < 1.6 ? 1 : t < 2.6 ? 2 : t < 3.6 ? 3 : t < 5 ? 4 : t < 5.6 ? 3 : t < 6 ? 2 : t < 6.4 ? 0 : t < 7 ? -1 : 2;
          const speed = t < 5 ? 45 * t : t < 6 ? 225 - 130 * (t - 5) : t < 7 ? 20 : 60 + 20 * (t - 7);
          const lift = (t > 2.4 && t < 2.8) || (t > 5 && t < 6.2) || (t > 7.6 && t < 7.9);
          const stalled = t > 8.6;
          const limiter = (t > 1.2 && t < 1.6) || (t > 4.2 && t < 5);
          return {
            speedKmh: speed,
            rpm: stalled ? 0 : limiter ? 8000 : t < 0.8 ? 5200 : Math.min(8000, revs(speed, Math.max(1, gear), box, 900)),
            throttle: lift ? 0 : t > 6.4 && t < 7 ? 0.3 : t > 3 && t < 3.4 ? 0.55 : 1,
            gear,
            // (The wheels spinning in top gear, past the loops' last speed)
            shaftRadS: t > 4.2 && t < 4.6 ? 300 : t >= 4.6 && t < 5 ? 345 : undefined,
            shaftNm: lift ? -350 : t > 7 ? 900 * Math.sin(5 * t) : 1700 - 200 * t,
            boostBar: lift || stalled ? 1.1 : 1 + 1.25 * smooth((t % 2.6) / 0.9),
            stalled,
            tcActive: (t > 0.3 && t < 0.7) || (t > 4.4 && t < 4.7),
            interior: (t > 4 && t < 5.8) || t > 7.5,
          };
        },
        undefined,
        madeUpBank(gearboxBank(plain)),
      ),
    );

  // The kerbs, left, right and both, a wheel or two of a side; quick returns and slow ones, in the air, from outside
  // and inside, a pause, and faster and faster over them. Their own sound is off (`kerbVolume` 0): the port makes
  // another; what else the car does there is compared
  const K: Surface = "kerb";
  const A: Surface = "asphalt";
  const kerbs = drive("the kerbs on either side", "synth", 6800, 9, (t) => {
    const speed = t < 0.3 ? 10 : t < 5 ? 60 + 25 * t : 185 + 40 * (t - 5);
    const on: Surface[] =
      t < 0.3 ? [K, K, K, K]
      : t < 0.6 ? [A, A, A, A]
      : t < 1.0 ? [K, A, A, A]
      : t < 1.3 ? [K, A, K, A]
      : t < 1.36 ? [A, A, A, A]
      : t < 1.7 ? [K, A, K, A]
      : t < 2.0 ? [A, A, A, A]
      : t < 2.6 ? [A, K, A, K]
      : t < 2.9 ? [A, A, A, K]
      : t < 3.2 ? [A, "grass", A, "grass"]
      : t < 4.6 ? [K, K, K, K]
      : t < 5.0 ? [A, A, A, A]
      : t % 1 < 0.6 ? [A, K, A, K]
      : [A, A, A, A];
    return {
      speedKmh: speed,
      rpm: revs(speed, 3, scirocco, 900),
      throttle: 0.6,
      gear: 3,
      wheelSurfaces: on,
      loadsN: t > 2.2 && t < 2.35 ? [3000, 100, 3000, 100] : [3000, 3000, 3000, 3000],
      interior: t > 3.6 && t < 6.5,
      paused: t > 4.0 && t < 4.2,
      kerbVolume: 0,
    };
  });
  list.push(kerbs);
  const wide = drive("the kerbs, faster", "scirocco", 6800, 3, (t) => ({
    speedKmh: 100 + 45 * t,
    rpm: revs(100 + 45 * t, 4, scirocco, 900),
    throttle: 1,
    gear: 4,
    wheelSurfaces: t % 0.7 < 0.4 ? [K, A, K, A] : [A, A, A, K],
    kerbVolume: 0,
  }));
  list.push(wide);

  // What the contact rig plays: bumps and hard knocks, dirty tyres, light and hard braking on cool, warm and burning
  // discs, wheels locked and spinning, a jump along the lap, a pause, inside and outside, in a closed car and an open one
  for (const open of [false, true]) {
    const rig = drive(open ? "bumps, stones and brakes in an open car" : "bumps, stones and brakes", "synth", 6800, 9, (t) => {
      const speed = t < 0.5 ? 0 : t < 3 ? 80 * (t - 0.5) : Math.max(2, 200 - 33 * (t - 3));
      const knock = t % 1.3 < 0.05 ? 3 : 0.25;
      return {
        speedKmh: speed,
        rpm: revs(speed, 3, scirocco, 900),
        throttle: t < 3 ? 0.7 : 0,
        brake: t < 3 ? 0 : t < 4 ? 0.12 : t < 5 ? 0.3 : t < 5.5 ? 0.9 : t < 7.5 ? 0.18 : 0.02,
        gear: 3,
        wheelSurfaces: t > 1.6 && t < 1.9 ? ["grass", "asphalt", "runoff", "asphalt"] : undefined,
        slipRatios: t > 5 && t < 5.5 ? [-1, -0.6, -0.1, -0.1] : t > 1 && t < 1.4 ? [0, 0, 0.8, 0.7] : [0.01, 0.01, 0.03, 0.03],
        combinedSlips: t > 5 && t < 5.5 ? [6, 4, 1, 1] : undefined,
        suspensionMs: [1, -0.8, 1.4, -0.6].map((a, i) => a * knock * Math.sin(40 * t + 1.7 * i)),
        brakeTempsC: [150, 160, 120, 130].map((c, i) => c + Math.max(0, t - 3) * (i < 2 ? 130 : 95)),
        tyreDirt: t < 2 ? [0, 0, 0.3 * t, 0.02] : [0.9 - 0.12 * t, 0.4, 0.7 - 0.1 * t, 1.2 - 0.2 * t].map((d) => clamp(d, 0, 1)),
        along: t < 6.4 ? 1000 + 20 * t : 3000 + 10 * t,
        brakeBiasPct: t < 4.5 ? undefined : open ? 90 : 48,
        interior: t > 2.4 && t < 4.4,
        paused: t > 7 && t < 7.2,
      };
    });
    rig.open = open || undefined;
    list.push(rig);
  }

  // An electric motor: driving, charging under the brakes and at full throttle, at rest, alone out of the pits, its
  // speed the engine's or its own, from outside and inside; then over the synthesised voices
  const electric = (t: number) => ({
    speedKmh: 40 + 25 * t,
    rpm: t > 3 && t < 4 ? 0 : 3000 + 700 * t,
    throttle: t > 1.5 && t < 2.5 ? 0 : 1,
    brake: t > 1.5 && t < 2.5 ? 0.6 : 0,
    gear: 3,
    mguKw: t < 0.5 ? 0 : t < 1.5 ? 60 * (t - 0.5) : t < 2.5 ? -190 : t < 3 ? 0.4 : t < 4 ? 45 : t < 5 ? 260 : -60 * (t - 5),
    interior: t > 1 && t < 4.5,
  });
  const motorBank = {
    sampleRate: SAMPLE_RATE,
    loopSeconds: 0.5,
    engine: {
      ext: [loop("engine_ext_on.wav", "on", "rpm", 6000, { gain: [[0, 0.1]] }), loop("engine_ext_off.wav", "off", "rpm", 6000, { gain: [[0, 0.1]] })],
      int: [loop("engine_int_on.wav", "on", "rpm", 6000, { gain: [[0, 0.1]] }), loop("engine_int_off.wav", "off", "rpm", 6000, { gain: [[0, 0.1]] })],
    },
    oneshots: [],
    lift: { popMinRpm: 20000, crackleMinRpm: 20000, downshiftPopChance: 0 },
    mgu: { file: "mgu.wav", channels: 1, rms: 0.1, baseRpm: 5000, fullKw: 200, gain: { int: 0.8, ext: 0.35 } },
  };
  list.push(
    drive("a bank with an electric motor", "madeup", 8000, 6, (t) => ({
      ...electric(t),
      iceOff: t > 3 && t < 4,
      mguRpm: t < 2 ? undefined : t < 5 ? 900 + 5200 * (t - 2) : 400,
    }), undefined, madeUpBank(motorBank)),
    drive("an electric motor without a bank", "synth", 8000, 4, (t) => ({ ...electric(t), rpm: 3000 + 700 * t })),
  );

  // BANK=folder (with OUT, LIMITER): a bank of one's own, through the gears and down again, lifts, the limiter,
  // a skid and the cockpit
  if (process.env.BANK) {
    const limiter = Number(process.env.LIMITER ?? 7000);
    const road = [3.45, 2.1, 1.43, 1.03, 0.81];
    const electricToo = "mgu" in JSON.parse(readFileSync(`${path.resolve(process.env.BANK)}/manifest.json`, "utf8"));
    const own = drive("a bank of one's own", "local", limiter, 9, (t) => {
      const gear = t < 4.5 ? 1 + Math.min(4, Math.floor(t / 0.9)) : t < 6.5 ? 5 - Math.floor((t - 4.5) / 0.5) : 2;
      const speed = t < 4.5 ? 20 + 38 * t : Math.max(30, 191 - 45 * (t - 4.5));
      const lift = (t > 2.6 && t < 2.9) || (t > 4.5 && t < 6.5);
      return {
        speedKmh: speed,
        rpm: t > 3.8 && t < 4.5 ? limiter : Math.min(limiter, revs(speed, Math.max(1, gear), road, 900)),
        throttle: lift ? 0 : 1,
        gear: Math.max(1, gear),
        interior: t > 3.0 && t < 6.0,
        mguKw: electricToo ? (lift ? -170 : t > 7.5 ? 0 : 40) : undefined,
        slipAnglesDeg: t > 7 && t < 8.2 ? [11, 11, 14, 14] : undefined,
        slipRatios: t > 7 && t < 8.2 ? [0.2, 0.2, 0.3, 0.3] : undefined,
      };
    });
    own.folder = path.resolve(process.env.BANK);
    // (Its files' names, to wait for those there to be decoded)
    const manifest = JSON.parse(readFileSync(`${own.folder}/manifest.json`, "utf8"));
    // Loops in stereo
    if (/"channels":2/.test(JSON.stringify(manifest))) own.stereo = true;
    own.bank = {
      manifest,
      files: filesOf(manifest).map((name) => ({ name, frames: 0, channels: 1, tone: 0, seed: 0, present: existsSync(`${own.folder}/${name}`), bytes: existsSync(`${own.folder}/${name}`) ? statSync(`${own.folder}/${name}`).size : 0 })),
    };
    if (!process.env.OUT) throw new Error("BANK wants OUT: a bank of one's own is never stored with the others");
    list.push(own);
  }
  return list;
}

/** The web's CarAudio for the page, its circuit's surfaces stubbed */
async function bundle(): Promise<string> {
  const root = process.cwd();
  const stubs: Record<string, string> = {
    "track-data": "export const getActiveSurfaceTable = () => ({ kerb: { bumpLengthM: 0.65 } });",
  };
  const result = await build({
    stdin: {
      contents: `import { CarAudioEngine } from "@/lib/sim/CarAudio"; (window as any).CarAudioEngine = CarAudioEngine;`,
      resolveDir: root,
      loader: "ts",
    },
    bundle: true,
    write: false,
    format: "iife",
    platform: "browser",
    tsconfig: path.join(root, "tsconfig.json"),
    banner: { js: "var process = { env: {} };" },
    logLevel: "error",
    plugins: [
      {
        name: "stubs",
        setup(b) {
          b.onResolve({ filter: /track-data$/ }, (args) => ({
            path: args.path.replace(/.*\//, ""),
            namespace: "stub",
          }));
          b.onLoad({ filter: /.*/, namespace: "stub" }, (args) => ({ contents: stubs[args.path], loader: "ts" }));
        },
      },
    ],
  });
  return result.outputFiles[0].text;
}

/** In the page: plays one drive and returns the left channel's kept frames */
async function play(d: Drive, seed: number, sampleRate: number, step: number, kept: number): Promise<number[]> {
  // mulberry32, as audio/sound_random.hpp
  let a = seed;
  Math.random = () => {
    a = (a + 0x6d2b79f5) | 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
  const length = d.frames.length * step;
  const ctx = new OfflineAudioContext(2, length, sampleRate);
  // The engine checks it plays only while its context runs: an offline one stopped for the next frame counts
  Object.defineProperty(ctx, "state", { get: () => "running" });
  (window as unknown as { AudioContext: unknown }).AudioContext = function () {
    return ctx;
  };
  const W = window as unknown as { CarAudioEngine: new () => Record<string, any> };
  // Chromium plays a drive the same each time only if the page's thread never takes the graph's lock while the
  // offline context renders: freeing a node once nothing holds it (garbage collection) takes it, and so do the
  // one-shots' `onended` disconnects, and a quantum starting meanwhile puts off its new connections. So every node
  // made is kept, and `onended` is not run: an ended source and a gain with nothing playing into it are silent
  // either way
  const alive: AudioNode[] = [];
  for (const make of ["createBufferSource", "createGain", "createBiquadFilter", "createOscillator", "createConstantSource", "createStereoPanner"] as const) {
    const original = (ctx as any)[make].bind(ctx);
    (ctx as any)[make] = (...args: unknown[]) => {
      const node = original(...args);
      alive.push(node);
      if ("onended" in node) Object.defineProperty(node, "onended", { set() {}, get: () => null });
      return node;
    };
  }
  // Files decoded so far: a made-up bank is loaded once every file it has is
  let decodes = 0;
  const decode = ctx.decodeAudioData.bind(ctx);
  const bytesOf = new Map<AudioBuffer, number>();
  ctx.decodeAudioData = ((data: ArrayBuffer, bytes = data.byteLength) =>
    decode(data).then((b) => {
      bytesOf.set(b, bytes);
      decodes++;
      return b;
    })) as typeof ctx.decodeAudioData;
  const engine = new W.CarAudioEngine();
  engine.setCar({
    id: d.car,
    assetDir: d.car === "madeup" || d.car === "local" ? "/bank/" : "/none/",
    limiterRpm: d.limiterRpm,
    physicsLimiterRpm: d.physicsLimiterRpm,
    // The game's own cars have it in their bank here
    popTuning: (d.bank?.manifest as { popTuning?: object } | undefined)?.popTuning,
  });
  engine.init();
  // Until every file is decoded: the bank (both views) or the WAV loops
  let seen = 0;
  let since = 0;
  const loaded = () => {
    if (d.car === "madeup" || d.car === "local") {
      const wanted = d.bank!.files.filter((f) => f.present).length;
      if (d.car === "madeup") return engine.engineVoice === "bank" && engine.lc26 && decodes === wanted;
      // (One of one's own may use a file twice: until no more come. With recorded sweeps its loops are never fetched)
      const swept = d.bank!.files.some((f) => f.present && f.name.startsWith("sweep_"));
      if (decodes !== seen) [seen, since] = [decodes, performance.now()];
      return engine.engineVoice === "bank" && engine.lc26 && (decodes >= wanted || (swept && decodes > 0)) && performance.now() - since > 1000;
    }
    if (d.car === "synth") return engine.engineVoice === "synth" && !engine.isLoadingSamples;
    return engine.engineVoice === "samples";
  };
  for (let i = 0; i < 400 && !loaded(); i++) await new Promise((r) => setTimeout(r, 25));
  if (!loaded()) throw new Error(`${d.name}: its sounds never loaded (${engine.engineVoice}, ${decodes} decoded)`);
  // A role's one-shots in the manifest's order (the web lists them as their decodes end, which may differ from run
  // to run): told apart by their lengths, each made-up file's its own
  if (d.car === "madeup") {
    const order = new Map(d.bank!.files.map((f) => [f.frames, (d.bank!.manifest.oneshots as { file: string }[]).findIndex((o) => o.file === f.name)]));
    for (const list of engine.lc26.oneshots.values()) list.sort((a: AudioBuffer, b: AudioBuffer) => order.get(a.length)! - order.get(b.length)!);
  }
  // (One of one's own: by their files' sizes)
  if (d.car === "local") {
    const order = new Map((d.bank!.files as (BankFile & { bytes?: number })[]).map((f) => [f.bytes, (d.bank!.manifest.oneshots as { file: string }[]).findIndex((o) => o.file === f.name)]));
    for (const list of engine.lc26.oneshots.values()) list.sort((a: AudioBuffer, b: AudioBuffer) => order.get(bytesOf.get(a))! - order.get(bytesOf.get(b))!);
  }
  const frame = (k: number) => {
    const f = d.frames[k];
    engine.setCameraMode(f.interior ? "cockpit" : "chase");
    engine.setPaused(f.paused);
    engine.setMuted(f.muted);
    engine.setKerbVolume(f.kerbVolume ?? 1);
    engine.update(
      {
        speedKmh: f.speedKmh,
        rpm: f.rpm,
        throttle: f.throttle,
        brake: f.brake,
        gear: f.gear,
        engineStalled: f.stalled,
        iceOff: f.iceOff ?? false,
        turboBoostBar: f.boostBar,
        mgukPowerKw: f.mguKw ?? 0,
        mguRpm: f.mguRpm,
        liveTuner: { tcCutFraction: f.tcCut, brakeBiasPct: f.brakeBiasPct },
        f12026: { tcActive: f.tcActive, carId: d.open ? "f12026-car" : "vw-scirocco-gtx" },
        tireSlipRatio: f.combinedSlips,
        brakeTempsC: f.brakeTempsC,
        tireDirtyLevel: f.tyreDirt,
        trackDistanceM: f.along,
        driveshaftRadS: f.shaftRadS,
        driveshaftTorqueNm: f.shaftNm,
        wheelSlipRatios: f.slipRatios,
        wheelSlipAnglesDeg: f.slipAnglesDeg,
        wheelLoadsN: f.loadsN,
        suspensionVelocityMs: f.suspensionMs,
        surface: f.surface,
        wheelSurfaces: f.wheelSurfaces ?? [f.surface, f.surface, f.surface, f.surface],
      },
      step / sampleRate,
    );
  };
  frame(0);
  for (let k = 1; k < d.frames.length; k++) {
    void ctx.suspend((k * step) / sampleRate).then(() => {
      frame(k);
      void ctx.resume();
    });
  }
  const rendered = await ctx.startRendering();
  const left = rendered.getChannelData(0);
  const right = rendered.getChannelData(1);
  if (!d.stereo) for (let i = 0; i < length; i++) if (left[i] !== right[i]) throw new Error(`${d.name}: the channels differ at ${i}`);
  const out: number[] = [];
  for (let k = 0; k < d.frames.length; k++) for (let i = 0; i < kept; i++) out.push(left[k * step + i]);
  if (d.stereo) for (let k = 0; k < d.frames.length; k++) for (let i = 0; i < kept; i++) out.push(right[k * step + i]);
  return out;
}

async function main() {
  const code = await bundle();
  const browser = await chromium.launch({
    executablePath: process.env.CHROMIUM ?? "/usr/bin/chromium",
    // Worklets (the recorded sweeps') are for safe pages only
    args: ["--unsafely-treat-insecure-origin-as-secure=http://lc.test"],
  });
  const list = drives().filter((d) => !process.env.ONLY || d.name.includes(process.env.ONLY));
  const parts: Float32Array[] = [];
  const record = async (d: Drive, index: number) => {
    const page = await browser.newPage();
    // The page's files: the bank and the bundled loops from the repository; a synthesised drive finds no loops
    await page.route("http://lc.test/**", async (route) => {
      const url = new URL(route.request().url());
      let file: string | null = null;
      if (url.pathname === "/") return route.fulfill({ body: "<!doctype html><title>car sound</title>", contentType: "text/html" });
      if (url.pathname === "/bank/manifest.json" && d.bank && !d.folder) return route.fulfill({ json: d.bank.manifest });
      if (url.pathname.startsWith("/bank/") && d.bank && !d.folder) {
        const made = d.bank.files.find((f) => f.name === url.pathname.slice(6));
        if (!made?.present) return route.fulfill({ status: 404, body: "" });
        return route.fulfill({ body: wav(madeUpSound(made), made.channels) });
      }
      if (url.pathname.startsWith("/bank/")) file = (d.folder ? `${d.folder}/` : BANK) + url.pathname.slice(6);
      const layer = LOOP_NAMES.findIndex((name) => url.pathname === `/audio/f1_real_${name}.wav`);
      if (layer >= 0 && d.car === "scirocco") return route.fulfill({ body: wav(madeUpLoop(layer)) });
      if (!file) return route.fulfill({ status: 404, body: "" });
      try {
        return route.fulfill({ body: readFileSync(file) });
      } catch {
        return route.fulfill({ status: 404, body: "" });
      }
    });
    await page.goto("http://lc.test/");
    await page.addScriptTag({ content: code });
    const once = async () =>
      (await page.evaluate(
        `var __name = (f) => f; (${play.toString()})(${JSON.stringify(d)}, ${SEED}, ${SAMPLE_RATE}, ${STEP}, ${KEPT})`,
      )) as number[];
    const samples = Float32Array.from(await once());
    // A bank's drive again, to measure how much Chromium varies in each step
    if (d.car === "madeup" || d.car === "local") {
      const spread: Record<number, number> = {};
      for (let run = 1; run < RUNS; run++) {
        const again = Float32Array.from(await once());
        for (let i = 0; i < samples.length; i++) {
          const off = Math.abs(again[i] - samples[i]);
          const step = Math.floor(i / KEPT) % d.frames.length;
          if (off > (spread[step] ?? 0)) spread[step] = off;
        }
      }
      d.spread = spread;
    }
    parts[index] = samples;
    await page.close();
    console.error(`${d.name}: ${d.frames.length} frames, ${Object.keys(d.spread ?? {}).length} steps vary`);
  };
  // Four drives at a time, each on a page of its own
  let next = 0;
  await Promise.all(
    Array.from({ length: 4 }, async () => {
      while (next < list.length) {
        const index = next++;
        await record(list[index], index);
      }
    }),
  );
  const version = browser.version();
  await browser.close();
  const total = parts.reduce((sum, p) => sum + p.length, 0);
  const all = new Float32Array(total);
  let at = 0;
  for (const part of parts) {
    all.set(part, at);
    at += part.length;
  }
  // (OUT: another folder, for a trial)
  const out = process.env.OUT ?? "native/tests";
  writeFileSync(
    `${out}/car_sound_scenarios.json`,
    `${JSON.stringify({ chromium: version, sampleRate: SAMPLE_RATE, step: STEP, kept: KEPT, seed: SEED, loopFrames: LOOP_FRAMES, drives: list })}\n`,
  );
  writeFileSync(`${out}/car_sound_reference.f32`, Buffer.from(all.buffer));
  console.error(`${list.length} drives, ${total} samples, Chromium ${version}`);
}

main().catch((error) => {
  console.error(error);
  process.exit(1);
});
