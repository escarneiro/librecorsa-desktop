// Sound banks made up for the reference tools (car-sound-reference.ts, other-cars-sound-reference.ts): their manifests'
// pieces, and files of a tone and noise that the tests make again by themselves (tests/made_up_sound.hpp)

export const SAMPLE_RATE = 48000;

/** A made-up bank's file: a tone and xorshift noise (`madeUpSound`), or missing (the server answers 404) */
export interface BankFile {
  name: string;
  frames: number;
  channels: number;
  tone: number;
  seed: number;
  present: boolean;
}

/** A made-up bank's file: a tone at `tone` Hz and xorshift noise seeded `seed`, the same in each channel */
export function madeUpSound(file: BankFile): Float32Array {
  const out = new Float32Array(file.frames);
  let s = file.seed;
  for (let n = 0; n < file.frames; n++) {
    s ^= s << 13;
    s >>>= 0;
    s ^= s >>> 17;
    s ^= s << 5;
    s >>>= 0;
    const noise = (s / 4294967296) * 2 - 1;
    out[n] = 0.5 * Math.sin((2 * Math.PI * file.tone * n) / SAMPLE_RATE) + 0.25 * noise;
  }
  return out;
}

/** A float32 WAV file of `channels` copies of `samples` */
export function wav(samples: Float32Array, channels = 1): Buffer {
  const frames = new Float32Array(samples.length * channels);
  for (let n = 0; n < samples.length; n++) for (let c = 0; c < channels; c++) frames[n * channels + c] = samples[n];
  const data = Buffer.from(frames.buffer, frames.byteOffset, frames.byteLength);
  const head = Buffer.alloc(44);
  head.write("RIFF", 0);
  head.writeUInt32LE(36 + data.length, 4);
  head.write("WAVEfmt ", 8);
  head.writeUInt32LE(16, 16);
  head.writeUInt16LE(3, 20);
  head.writeUInt16LE(channels, 22);
  head.writeUInt32LE(SAMPLE_RATE, 24);
  head.writeUInt32LE(SAMPLE_RATE * 4 * channels, 28);
  head.writeUInt16LE(4 * channels, 32);
  head.writeUInt16LE(32, 34);
  head.write("data", 36);
  head.writeUInt32LE(data.length, 40);
  return Buffer.concat([head, data]);
}

/** Every file a manifest names (as SoundBankManifest::files has them: sorted, once each) */
export function filesOf(m: Record<string, any>): string[] {
  const names: string[] = [];
  for (const view of ["ext", "int"]) for (const e of m.engine?.[view] ?? []) names.push(e.file);
  for (const e of m.granular?.tracks ?? []) names.push(e.file);
  for (const key of ["turbo", "transmission", "engineFront", "oneshots"]) for (const e of m[key] ?? []) names.push(e.file);
  for (const view of ["ext", "int"]) for (const e of m.rpmShots?.[view] ?? []) names.push(e.file);
  for (const view of ["ext", "int"]) if (m.skid?.[view]) names.push(m.skid[view].file);
  if (m.tractionControl?.views) names.push(m.tractionControl.views.ext.file, m.tractionControl.views.int.file);
  else if (m.tractionControl) names.push(m.tractionControl.file);
  for (const key of ["wind", "tyreRolling", "bodywork", "gearWhine", "mgu"]) if (m[key]) names.push(m[key].file);
  for (const key of ["gearMesh", "gearMeshInt"]) for (const e of m[key]?.gears ?? []) names.push(e.drive, e.coast);
  return [...new Set(names)].sort();
}

/**
 * A made-up bank's files: one-shots short, loops longer, each of its own length (the page tells the one-shots
 * apart by it), stereo where the name says so, missing where it says so
 */
export function madeUpBank(manifest: Record<string, any>): { manifest: Record<string, unknown>; files: BankFile[] } {
  const files = filesOf(manifest).map((name, i) => ({
    name,
    frames: (/^(oneshot|shot)_/.test(name) ? 7200 : 26000) + 1999 * i,
    channels: name.includes("stereo") ? 2 : 1,
    tone: 90 + 37 * i,
    seed: 101 + i,
    present: !name.includes("missing"),
  }));
  return { manifest, files };
}

/** A sweep of a `granular` bank: its cycles' places, from revs to revs and a little uneven, in a file of `frames` */
export function sweep(file: string, layer: "on" | "off", source: string, from: number, to: number, frames: number, seed: number) {
  const grains = [40];
  let s = seed;
  for (;;) {
    const at = grains[grains.length - 1];
    s = (Math.imul(s, 1103515245) + 12345) >>> 0;
    const rpm = (from + ((to - from) * at) / frames) * (1 + 0.012 * ((s >>> 16) / 65536 - 0.5));
    const next = at + (120 * SAMPLE_RATE) / rpm;
    if (next > frames - 8) break;
    grains.push(Math.round(next * 100) / 100);
  }
  return { file, layer, source, samples: frames, grains };
}

export const loop = (file: string, layer: "on" | "off", key: string, at: number, more: Record<string, unknown> = {}) => ({
  file,
  layer,
  [key]: at,
  channels: 1,
  rms: 0.1,
  ...more,
});
export const shot = (file: string, role: string, more: Record<string, unknown> = {}) => ({
  file,
  role,
  channels: file.includes("stereo") ? 2 : 1,
  seconds: 0.2,
  peak: 0.8,
  ...more,
});
