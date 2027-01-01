/**
 * What the web version's sound of the other cars (src/lib/sim/opponent-audio.ts) plays for scripted moments of traffic,
 * in Chromium, for tests/other_cars_sound_test.cpp.
 *
 * As car-sound-reference.ts plays the player's car: the web's own code in an OfflineAudioContext that stops every 768
 * frames for the next frame, Math.random by mulberry32, banks of made-up files. Its banks are loaded before the first
 * frame, as the native version has them.
 *
 * Needs /usr/bin/chromium (or CHROMIUM). From the repository's root:
 *   npx tsx native/tools/other-cars-sound-reference.ts
 * Writes native/tests/other_cars_sound.json (the frames and the banks) and .f32: for each scene the first KEPT frames
 * of each step's left channel, then the right one's. OUT=folder writes there.
 */
import { writeFileSync } from "node:fs";
import path from "node:path";
import { build } from "esbuild";
import { chromium } from "playwright-core";
import { loop, madeUpBank, madeUpSound, SAMPLE_RATE, shot, wav, type BankFile } from "./made-up-bank";

const STEP = 768;
const KEPT = 128;
const SEED = 0x0ddba11;

type Four = [number, number, number, number];
type Three = [number, number, number];

interface Car {
  id: number;
  sound: number;
  p: Three;
  v: Three;
  q: Four;
  throttle: number;
  wheels: Four;
  rpm: number;
  gear: number;
  touched: boolean;
}
interface Frame {
  on: boolean;
  inside: boolean;
  plain: boolean;
  ears: Three;
  look: Four;
  cars: Car[];
}
interface Sound {
  bank: { manifest: Record<string, unknown>; files: BankFile[] };
  limiterRpm: number;
  physicsLimiterRpm?: number;
}
interface Scene {
  name: string;
  sounds: number[];
  frames: Frame[];
}

const round = (x: number, places = 4) => Math.round(x * 10 ** places) / 10 ** places;
const list = <T extends number[]>(xs: T): T => xs.map((x) => round(x)) as T;
/** About y */
const heading = (a: number): Four => [0, Math.sin(a / 2), 0, Math.cos(a / 2)];

/** A plain race bank: loops crossfaded with their neighbours, and a skid of its own */
const plain: Sound = {
  bank: madeUpBank({
    engine: {
      ext: [
        loop("on_low", "on", "rpm", 3000),
        loop("on_mid", "on", "rpm", 5200),
        loop("on_high", "on", "rpm", 7400),
        loop("on_top", "on", "rpm", 8800),
        loop("off_low", "off", "rpm", 3200),
        loop("off_mid_stereo", "off", "rpm", 5600),
        loop("off_high", "off", "rpm", 8200),
      ],
      int: [loop("inside", "on", "rpm", 5000)],
    },
    throttleCurve: { ext: [[0, 0], [0.3, 0.5], [1, 1]], int: [] },
    skid: { ext: { file: "skid", channels: 1, rms: 0.1 } },
    oneshots: [shot("oneshot_up", "gear_up_ext")],
  }),
  limiterRpm: 9000,
  physicsLimiterRpm: 8400,
};

/** One in its source's own mix: heard from behind and from ahead, its gearbox through the throttle, with backfires */
const event: Sound = {
  bank: madeUpBank({
    engine: {
      ext: [
        loop("a_on", "on", "rpm", 2500, { gain: [[1500, 1], [4000, 0.7], [5500, 0]] }),
        loop("b_on", "on", "rpm", 6000, { gain: [[3500, 0], [5500, 0.8], [9000, 1]], throttle: [[0, 0.2], [1, 1]] }),
        loop("c_off", "off", "rpm", 4000, { gain: [[1000, 0.9], [9000, 0.6]], rate: [[1000, 0.4], [9000, 1.9]] }),
      ],
      int: [loop("inside", "on", "rpm", 5000)],
    },
    engineFront: [
      loop("front_on", "on", "rpm", 4500, { gain: [[1000, 0.8], [9000, 1]] }),
      loop("front_off", "off", "rpm", 4200, { gain: [[1000, 0.8], [9000, 0.7]] }),
    ],
    throttleGainFront: { on: [[0, 0.1], [1, 0.9]], off: [[0, 0.6], [1, 0]] },
    cone: { rear: [[0, 1], [90, 0.6], [180, 0.1]], front: [[0, 0], [90, 0.5], [180, 1]], lowpassHz: [[0, 20000], [180, 6000]] },
    throttleGain: { ext: { on: [[0, 0.15], [1, 1]], off: [[0, 0.8], [1, 0.05]] } },
    rpmFloor: 900,
    shift: { style: "sequential", throttleCut: true, cutS: 0.08, blip: { level: 0.7, riseS: 0.03, holdS: 0.09, endS: 0.16 } },
    oneshots: [
      shot("oneshot_up1", "gear_up_ext", { gain: 0.5, rate: 1.1 }),
      shot("oneshot_up2", "gear_up_ext"),
      shot("oneshot_down_stereo", "gear_down_ext", { gain: 0.7 }),
      shot("oneshot_fire1", "backfire_ext", { gain: 0.8 }),
      shot("oneshot_fire2", "backfire_ext", { gain: 0.6, rate: 0.9 }),
    ],
    backfire: {
      triggerGas: 0.7,
      maxGas: 0.2,
      minRpm: 3000,
      maxRpm: 9000,
      throttleGain: { ext: [[0, 0.9], [0.2, 0.4]], int: [] },
      chance: { ext: 0.8 },
      pitchJitterSt: { ext: 1.5 },
    },
  }),
  limiterRpm: 8000,
};

/** The least that a bank may be: no skid (noise in its place), no curve; of a car with a formula car's revs */
const bare: Sound = {
  bank: madeUpBank({
    engine: { ext: [loop("one", "on", "rpm", 7000), loop("two", "on", "rpm", 11000), loop("lift", "off", "rpm", 9000)], int: [loop("inside", "on", "rpm", 5000)] },
  }),
  limiterRpm: 12000,
};
const SOUNDS = [plain, event, bare];

/** Six gears by the speed (m/s): the revs and the gear */
const gearbox = (speed: number, most: number) => {
  const gear = Math.min(6, 1 + Math.floor(speed / 11));
  return { gear, rpm: Math.round(most * Math.min(1, 0.35 + (0.65 * speed) / (11 * gear))) };
};
const wheels = (speed: number, slip = 0): Four => {
  const rpm = (speed / 0.34) * (30 / Math.PI);
  return list([rpm, rpm, rpm * (1 + slip), rpm * (1 + slip)]);
};
const frames = (seconds: number, at: (t: number, k: number) => Frame): Frame[] => Array.from({ length: Math.round((seconds * SAMPLE_RATE) / STEP) }, (_, k) => at((k * STEP) / SAMPLE_RATE, k));

function scenes(): Scene[] {
  const still = { on: true, inside: false, plain: false, ears: [0, 1.2, 0] as Three, look: heading(0) };
  // Round the listener and by it: throttle, gears, a slide, wheelspin, a lock-up, touches
  const passes = (sound: number) =>
    frames(4, (t) => {
      const speed = 18 + 30 * Math.abs(Math.sin(0.9 * t));
      const x = -70 + 42 * t;
      const slide = t > 1.4 && t < 2 ? 0.25 : 0;
      const car: Car = {
        id: 5,
        sound,
        p: list([x, 0.4, -9 + 4 * Math.sin(1.3 * t)]),
        v: list([speed, 0, 3 * Math.cos(t)]),
        q: list(heading(Math.PI / 2 + slide)),
        throttle: round(Math.sin(2.6 * t) > -0.2 ? 1 : 0.05),
        wheels: t > 2.5 && t < 2.8 ? list([0, 0, 100, 100]) : wheels(speed, t < 0.4 ? 0.5 : 0),
        ...gearbox(speed, 7600),
        touched: (t > 1 && t < 1.1) || (t > 1.2 && t < 1.25) || (t > 1.6 && t < 1.7) || (t > 3 && t < 3.3),
      };
      return { ...still, look: list(heading(0.7 * t)), cars: [car] };
    });
  // Twelve of all kinds round a circle, two far away, heard from a car among them: in and out of it, on another
  // camera, on Low, with the sound off and on again
  const crowd = frames(4.5, (t) => {
    const mine = 0.3 + 0.35 * t;
    const at = (a: number, r: number): Three => [r * Math.sin(a), 0, r * Math.cos(a)];
    const cars: Car[] = Array.from({ length: 12 }, (_, i) => {
      const speed = 28 + 4 * ((i * 5) % 7);
      const r = 120 + 3 * (i % 3);
      const a = i * 0.21 - 0.7 + (speed / r) * t;
      const far = i >= 10 ? 500 : 0;
      return {
        id: 100 + 7 * i,
        sound: i % 3,
        p: list([at(a, r)[0] + far, 0.3 * i, at(a, r)[2]]) as Three,
        v: list([speed * Math.cos(a), 0, -speed * Math.sin(a)]) as Three,
        q: list(heading(a + Math.PI / 2)),
        throttle: round(0.5 + 0.5 * Math.sin(2 * t + i)),
        wheels: wheels(speed, i === 4 ? 0.3 : 0),
        ...(i % 3 === 2 && i < 6 ? { rpm: 0, gear: 0 } : gearbox(speed + 6 * Math.sin(t + i), 8000)),
        touched: i < 3 && t > 0.8 && t < 1.2,
      };
    });
    const cut = t > 2 && t < 2.8;
    return {
      on: !(t > 3.9 && t < 4.1),
      inside: t > 0.7 && t < 2,
      plain: t > 3.2 && t < 3.7,
      ears: cut ? [40, 12, 90] : list([at(mine, 118)[0], 1.1, at(mine, 118)[2]]),
      look: cut ? list([0.0871557, 0.5, 0, 0.8615]) : list(heading(mine + Math.PI / 2 + Math.PI)),
      cars: t > 3 ? cars.slice(3).reverse() : cars,
    };
  });
  // One voice for car after car, each with another bank
  const swaps = frames(2.4, (t) => {
    const i = Math.floor(t / 0.4);
    const speed = 12 + 9 * i;
    return {
      ...still,
      ears: [0, 1.2, 0] as Three,
      cars: [{ id: i, sound: i % 3, p: list([6 - 2 * i, 0, 10 - 30 * (t - 0.4 * i)]) as Three, v: [0, 0, -30] as Three, q: heading(Math.PI), throttle: i % 2, wheels: wheels(speed), rpm: i === 5 ? 0 : 5000 + 300 * i, gear: 3, touched: false }],
    };
  });
  return [
    { name: "a race car goes by", sounds: [0, 1, 2], frames: passes(0) },
    { name: "a car with a front and backfires goes by", sounds: [0, 1, 2], frames: passes(1) },
    { name: "a car with the least of banks goes by", sounds: [0, 1, 2], frames: passes(2) },
    { name: "twelve cars about", sounds: [0, 1, 2], frames: crowd },
    { name: "one after another", sounds: [0, 1, 2], frames: swaps },
  ];
}

async function bundle(): Promise<string> {
  const root = process.cwd();
  const result = await build({
    stdin: {
      contents: `import * as THREE from "three"; import { OpponentAudio } from "@/lib/sim/opponent-audio"; Object.assign(window, { THREE, OpponentAudio });`,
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
  });
  return result.outputFiles[0].text;
}

/** In the page: plays one scene and returns the kept frames of the left channel, then the right */
async function play(scene: Scene, sounds: { limiterRpm: number; physicsLimiterRpm?: number }[], seed: number, sampleRate: number, step: number, kept: number): Promise<number[]> {
  const W = window as unknown as { THREE: any; OpponentAudio: new () => any };
  // (Before the chance below: it draws on it for its name)
  const camera = new W.THREE.PerspectiveCamera();
  let a = seed;
  Math.random = () => {
    a = (a + 0x6d2b79f5) | 0;
    let t = Math.imul(a ^ (a >>> 15), 1 | a);
    t = (t + Math.imul(t ^ (t >>> 7), 61 | t)) ^ t;
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
  const length = scene.frames.length * step;
  const ctx = new OfflineAudioContext(2, length, sampleRate);
  Object.defineProperty(ctx, "state", { get: () => "running" });
  // Every node is kept and no `onended` runs: see car-sound-reference.ts
  const alive: AudioNode[] = [];
  for (const make of ["createBufferSource", "createGain", "createBiquadFilter", "createOscillator", "createPanner"] as const) {
    const original = (ctx as any)[make].bind(ctx);
    (ctx as any)[make] = (...args: unknown[]) => {
      const node = original(...args);
      alive.push(node);
      if ("onended" in node) Object.defineProperty(node, "onended", { set() {}, get: () => null });
      return node;
    };
  }
  const audio = new W.OpponentAudio();
  audio.rebuild(ctx, ctx.destination);
  const banks = sounds.map((_, i) => audio.bankFor(`/${i}/`));
  for (let i = 0; i < 400 && banks.some((b) => b.state !== "ready"); i++) await new Promise((r) => setTimeout(r, 25));
  if (banks.some((b) => b.state !== "ready")) throw new Error(`${scene.name}: its banks never loaded`);
  const frame = (k: number) => {
    const f = scene.frames[k];
    camera.position.set(...f.ears);
    camera.quaternion.set(...f.look);
    audio.update({
      context: ctx,
      output: ctx.destination,
      active: f.on,
      camera,
      cameraMode: f.inside ? "cockpit" : "chase",
      peers: f.cars.map((c) => ({
        peerId: String(c.id),
        sound: c.sound,
        position: new W.THREE.Vector3(...c.p),
        linearVelocity: new W.THREE.Vector3(...c.v),
        quaternion: new W.THREE.Quaternion(...c.q),
        throttle: c.throttle,
        wheelRPMs: c.wheels,
        rpm: c.rpm,
        gear: c.gear,
        contact: c.touched,
      })),
      soundFor: (p: any) => ({ id: "x", assetDir: `/${p.sound}/`, ...sounds[p.sound] }),
      dt: step / sampleRate,
      lowQuality: f.plain,
    });
  };
  frame(0);
  for (let k = 1; k < scene.frames.length; k++) {
    void ctx.suspend((k * step) / sampleRate).then(() => {
      frame(k);
      void ctx.resume();
    });
  }
  const rendered = await ctx.startRendering();
  const out: number[] = [];
  for (const c of [0, 1]) {
    const data = rendered.getChannelData(c);
    for (let k = 0; k < scene.frames.length; k++) for (let i = 0; i < kept; i++) out.push(data[k * step + i]);
  }
  return out;
}

async function main() {
  const code = await bundle();
  const browser = await chromium.launch({ executablePath: process.env.CHROMIUM ?? "/usr/bin/chromium" });
  const all = scenes();
  const parts = await Promise.all(
    all.map(async (scene) => {
      const page = await browser.newPage();
      await page.route("http://lc.test/**", async (route) => {
        const url = new URL(route.request().url());
        if (url.pathname === "/") return route.fulfill({ body: "<!doctype html><title>other cars</title>", contentType: "text/html" });
        const [, which, name] = url.pathname.split("/");
        const bank = SOUNDS[Number(which)]?.bank;
        if (!bank) return route.fulfill({ status: 404, body: "" });
        if (name === "manifest.json") return route.fulfill({ json: bank.manifest });
        const file = bank.files.find((f) => f.name === name);
        return file ? route.fulfill({ body: wav(madeUpSound(file), file.channels) }) : route.fulfill({ status: 404, body: "" });
      });
      await page.goto("http://lc.test/");
      await page.addScriptTag({ content: code });
      const limits = SOUNDS.map(({ limiterRpm, physicsLimiterRpm }) => ({ limiterRpm, physicsLimiterRpm }));
      const run = () => page.evaluate(`var __name = (f) => f; (${play.toString()})(${JSON.stringify(scene)}, ${JSON.stringify(limits)}, ${SEED}, ${SAMPLE_RATE}, ${STEP}, ${KEPT})`) as Promise<number[]>;
      const samples = Float32Array.from(await run());
      // Chromium against itself
      let varies = 0;
      const again = Float32Array.from(await run());
      for (let i = 0; i < samples.length; i++) varies = Math.max(varies, Math.abs(again[i] - samples[i]));
      console.error(`${scene.name}: ${scene.frames.length} frames, loudest ${samples.reduce((m, x) => Math.max(m, Math.abs(x)), 0)}, varies by ${varies}`);
      return samples;
    }),
  );
  const version = browser.version();
  await browser.close();
  const out = process.env.OUT ?? "native/tests";
  writeFileSync(`${out}/other_cars_sound.json`, `${JSON.stringify({ chromium: version, sampleRate: SAMPLE_RATE, step: STEP, kept: KEPT, seed: SEED, sounds: SOUNDS, scenes: all })}\n`);
  writeFileSync(`${out}/other_cars_sound.f32`, Buffer.concat(parts.map((p) => Buffer.from(p.buffer))));
}

main().catch((error) => {
  console.error(error);
  process.exit(1);
});
