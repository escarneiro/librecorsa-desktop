/**
 * What the web version's car sound (src/lib/sim/CarAudio.ts and lc26-audio.ts) plays for scripted drives, in
 * Chromium, for tests/car_sound_test.cpp.
 *
 * The web's own code is bundled as it is and played in an OfflineAudioContext that stops every 768 frames (16 ms at
 * 48 kHz) for the next frame of telemetry, as a browser's frame loop would hand it. Math.random is replaced by
 * mulberry32 from a fixed seed (audio/sound_random.hpp has the same), so the noise and the loops' starting points are
 * the same on both sides. Left out on both: the kerb roar and rumble and the contact rig (road roar, dampers, rattle,
 * debris), which wait for the kerbs and the panner; no frame here is on a kerb, so the kerb voices stay silent.
 * The bundled engine loops are served as made-up loops at 48 kHz (`madeUpLoop`, the test makes the same): the real
 * ones are at 44.1 kHz, and SDL converts a rate as Chromium doesn't, which tests/sound_graph_test.cpp checks apart.
 *
 * Needs /usr/bin/chromium (or CHROMIUM; the stored ones are from 157.0.8103.38). From the repository's root:
 *   npx tsx native/tools/car-sound-reference.ts
 * Writes native/tests/car_sound_scenarios.json (the drives) and native/tests/car_sound_reference.f32: per drive, the
 * left channel (the right is the same, checked here) of the first 128 frames after each frame of telemetry, where its
 * changes come in.
 */

import { readFileSync, writeFileSync } from "node:fs";
import path from "node:path";
import { build } from "esbuild";
import { chromium } from "playwright-core";

const SAMPLE_RATE = 48000;
/** Frames of sound between two frames of telemetry */
const STEP = 768;
/** Of each step, the frames stored */
const KEPT = 128;
const SEED = 0x5eed1234;
const BANK = "test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/audio/";

type Surface = "asphalt" | "grass" | "runoff";

/** One frame of what CarAudioEngine reads, as the native CarSoundInputs has it */
interface Frame {
  speedKmh: number;
  rpm: number;
  throttle: number;
  brake: number;
  gear: number;
  tcCut: number;
  stalled: boolean;
  boostBar: number;
  slipRatios: number[];
  slipAnglesDeg: number[];
  loadsN: number[];
  suspensionMs: number[];
  surface: Surface;
  interior: boolean;
  paused: boolean;
  muted: boolean;
}

interface Drive {
  name: string;
  /** scirocco: no bank, the bundled WAV loops under the synthesised voices; synth: not even those (missing) */
  car: "scirocco" | "synth" | "bonneville";
  limiterRpm: number;
  physicsLimiterRpm?: number;
  frames: Frame[];
  /** Chromium itself plays it a little differently from run to run (see car_sound_test.cpp) */
  jittery?: boolean;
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

/** A mono float32 WAV file */
function wav(samples: Float32Array): Buffer {
  const data = Buffer.from(samples.buffer, samples.byteOffset, samples.byteLength);
  const head = Buffer.alloc(44);
  head.write("RIFF", 0);
  head.writeUInt32LE(36 + data.length, 4);
  head.write("WAVEfmt ", 8);
  head.writeUInt32LE(16, 16);
  head.writeUInt16LE(3, 20);
  head.writeUInt16LE(1, 22);
  head.writeUInt32LE(SAMPLE_RATE, 24);
  head.writeUInt32LE(SAMPLE_RATE * 4, 28);
  head.writeUInt16LE(4, 32);
  head.writeUInt16LE(32, 34);
  head.write("data", 36);
  head.writeUInt32LE(data.length, 40);
  return Buffer.concat([head, data]);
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
): Drive {
  const frames: Frame[] = [];
  const count = Math.round((seconds * SAMPLE_RATE) / STEP);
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
      stalled: f.stalled ?? false,
      boostBar: round(f.boostBar ?? 1, 2),
      slipRatios: slip.map((s) => round(s)),
      slipAnglesDeg: (f.slipAnglesDeg ?? [1.5 * Math.sin(t), 1.5 * Math.sin(t), Math.sin(t), Math.sin(t)]).map((s) => round(s)),
      loadsN: (f.loadsN ?? [3600 + 400 * Math.sin(2 * t), 3600 - 400 * Math.sin(2 * t), 3000, 3000]).map(Math.round),
      suspensionMs: (f.suspensionMs ?? [0.1, -0.08, 0.06, -0.05].map((a, i) => a * Math.sin(7 * t + i))).map((s) => round(s)),
      surface: f.surface ?? "asphalt",
      interior: f.interior ?? false,
      paused: f.paused ?? false,
      muted: f.muted ?? false,
    });
  }
  // Chromium plays a sound bank a little differently from run to run (see car_sound_test.cpp)
  return { name, car, limiterRpm, physicsLimiterRpm, frames, jittery: car === "bonneville" };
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
      "bonneville",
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
    ),
  );

  // The same bank from the cockpit and back out (the views cross over), a pause and a mute in the middle, a skid
  list.push(
    drive(
      "the Bonneville's bank, inside, paused and muted",
      "bonneville",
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
      "bonneville",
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
    ),
  );
  return list;
}

/** The web's CarAudio for the page, with the parts left out stubbed */
async function bundle(): Promise<string> {
  const root = process.cwd();
  const stubs: Record<string, string> = {
    "contact-acoustics": "export class ContactAcousticsRig { roarScale = 1; constructor() {} reset() {} update() {} }",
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
          b.onResolve({ filter: /(contact-acoustics|track-data)$/ }, (args) => ({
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
  const engine = new W.CarAudioEngine();
  engine.setCar({
    id: d.car,
    assetDir: d.car === "bonneville" ? "/bank/" : "/none/",
    limiterRpm: d.limiterRpm,
    physicsLimiterRpm: d.physicsLimiterRpm,
  });
  engine.init();
  // Until every file is decoded: the bank (both views) or the WAV loops
  const loaded = () => {
    if (d.car === "bonneville") {
      const bank = engine.lc26;
      return (
        engine.engineVoice === "bank" &&
        bank &&
        ["ext", "int"].every((v) => ["on", "off"].every((l) => bank.engine[v][l].voices.every((x: any) => x.buffer)))
      );
    }
    if (d.car === "synth") return engine.engineVoice === "synth" && !engine.isLoadingSamples;
    return engine.engineVoice === "samples";
  };
  for (let i = 0; i < 400 && !loaded(); i++) await new Promise((r) => setTimeout(r, 25));
  if (!loaded()) throw new Error(`${d.name}: its sounds never loaded`);
  const frame = (k: number) => {
    const f = d.frames[k];
    engine.setCameraMode(f.interior ? "cockpit" : "chase");
    engine.setPaused(f.paused);
    engine.setMuted(f.muted);
    engine.update(
      {
        speedKmh: f.speedKmh,
        rpm: f.rpm,
        throttle: f.throttle,
        brake: f.brake,
        gear: f.gear,
        engineStalled: f.stalled,
        iceOff: false,
        turboBoostBar: f.boostBar,
        mgukPowerKw: 0,
        liveTuner: { tcCutFraction: f.tcCut },
        wheelSlipRatios: f.slipRatios,
        wheelSlipAnglesDeg: f.slipAnglesDeg,
        wheelLoadsN: f.loadsN,
        suspensionVelocityMs: f.suspensionMs,
        surface: f.surface,
        wheelSurfaces: [f.surface, f.surface, f.surface, f.surface],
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
  for (let i = 0; i < length; i++) if (left[i] !== right[i]) throw new Error(`${d.name}: the channels differ at ${i}`);
  const out: number[] = [];
  for (let k = 0; k < d.frames.length; k++) for (let i = 0; i < kept; i++) out.push(left[k * step + i]);
  return out;
}

async function main() {
  const code = await bundle();
  const browser = await chromium.launch({ executablePath: process.env.CHROMIUM ?? "/usr/bin/chromium" });
  const list = drives();
  const parts: Float32Array[] = [];
  for (const d of list) {
    const page = await browser.newPage();
    // The page's files: the bank and the bundled loops from the repository; a synthesised drive finds no loops
    await page.route("http://lc.test/**", async (route) => {
      const url = new URL(route.request().url());
      let file: string | null = null;
      if (url.pathname === "/") return route.fulfill({ body: "<!doctype html><title>car sound</title>", contentType: "text/html" });
      if (url.pathname.startsWith("/bank/")) file = BANK + url.pathname.slice(6);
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
    const samples = (await page.evaluate(
      `var __name = (f) => f; (${play.toString()})(${JSON.stringify(d)}, ${SEED}, ${SAMPLE_RATE}, ${STEP}, ${KEPT})`,
    )) as number[];
    parts.push(Float32Array.from(samples));
    await page.close();
    console.error(`${d.name}: ${d.frames.length} frames`);
  }
  const version = browser.version();
  await browser.close();
  const total = parts.reduce((sum, p) => sum + p.length, 0);
  const all = new Float32Array(total);
  let at = 0;
  for (const part of parts) {
    all.set(part, at);
    at += part.length;
  }
  writeFileSync(
    "native/tests/car_sound_scenarios.json",
    `${JSON.stringify({ chromium: version, sampleRate: SAMPLE_RATE, step: STEP, kept: KEPT, seed: SEED, loopFrames: LOOP_FRAMES, drives: list })}\n`,
  );
  writeFileSync("native/tests/car_sound_reference.f32", Buffer.from(all.buffer));
  console.error(`${list.length} drives, ${total} samples, Chromium ${version}`);
}

main().catch((error) => {
  console.error(error);
  process.exit(1);
});
