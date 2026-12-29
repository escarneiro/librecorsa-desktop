/**
 * What the web version makes of mod packages' archives and lists of files, for `tests/mod_store_test.cpp` to compare
 * `content/zip_file` and `content/mod_store` with: the web's own `readZip` over small archives made here, whole and
 * broken in one place each (its answers: the entries with a hash of what is in them, or why it refuses), and its
 * `packageRoot`, `foreignContent`, `packageFileProblems`, `isArchiveJunk` and `manifestFiles` over made-up lists and
 * manifests. No package of one's own is used. From the repository's root:
 *
 *   npx tsx native/tools/mod-store-reference.ts > native/tests/mod_store_reference.json
 */
import { readFileSync } from "node:fs";
import { deflateRawSync } from "node:zlib";
import { crc32, isArchiveJunk, readZip, ZipError } from "../../src/lib/mods/zip-reader";
import { foreignContent, packageFileProblems, packageRoot } from "../../src/lib/mods/mod-store";
import { manifestFiles, validateModManifest } from "../../src/lib/mods/mod-manifest";
import { modDefinitions } from "../../src/lib/mods/mod-content";

let seed = 0x2f6e2b1;
function within(lo: number, hi: number): number {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = seed;
  t = Math.imul(t ^ (t >>> 15), t | 1);
  t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
  return lo + (((t ^ (t >>> 14)) >>> 0) / 4294967296) * (hi - lo);
}
const count = (lo: number, hi: number) => Math.floor(within(lo, hi + 1));
const chance = (share: number) => within(0, 1) < share;
const pick = <T>(list: readonly T[]): T => list[Math.floor(within(0, list.length))];

interface Made {
  name: Buffer;
  data: Buffer;
  method?: number;
  flags?: number;
  crc?: number;
  size?: number;
  compressed?: number;
  raw?: Buffer;
  localMark?: number;
  offset?: number;
  extra?: number;
}

function zip(files: Made[], end: { count?: number; disk?: number; cdSize?: number; cdOffset?: number; comment?: Buffer; after?: Buffer; before?: Buffer; mark?: number } = {}): Buffer {
  const parts: Buffer[] = [];
  const central: Buffer[] = [];
  let at = 0;
  const put = (b: Buffer) => {
    parts.push(b);
    at += b.length;
  };
  if (end.before) put(end.before);
  for (const f of files) {
    const method = f.method ?? 8;
    const raw = f.raw ?? (method === 8 ? deflateRawSync(f.data) : f.data);
    const crc = f.crc ?? crc32(f.data);
    const extra = Buffer.alloc(f.extra ?? 0);
    const offset = f.offset ?? at;
    const local = Buffer.alloc(30);
    local.writeUInt32LE(f.localMark ?? 0x04034b50, 0);
    local.writeUInt16LE(method, 8);
    local.writeUInt32LE(crc, 14);
    local.writeUInt32LE(raw.length, 18);
    local.writeUInt32LE(f.data.length, 22);
    local.writeUInt16LE(f.name.length, 26);
    local.writeUInt16LE(extra.length, 28);
    put(local);
    put(f.name);
    put(extra);
    put(raw);
    const c = Buffer.alloc(46);
    c.writeUInt32LE(end.mark ?? 0x02014b50, 0);
    c.writeUInt16LE(f.flags ?? 0, 8);
    c.writeUInt16LE(method, 10);
    c.writeUInt32LE(crc, 16);
    c.writeUInt32LE(f.compressed ?? raw.length, 20);
    c.writeUInt32LE(f.size ?? f.data.length, 24);
    c.writeUInt16LE(f.name.length, 28);
    c.writeUInt16LE(extra.length, 30);
    c.writeUInt32LE(offset, 42);
    central.push(c, f.name, extra);
  }
  const cdOffset = at;
  for (const c of central) put(c);
  const e = Buffer.alloc(22);
  e.writeUInt32LE(0x06054b50, 0);
  e.writeUInt16LE(end.disk ?? 0, 4);
  e.writeUInt16LE(end.disk ?? 0, 6);
  e.writeUInt16LE(end.count ?? files.length, 8);
  e.writeUInt16LE(end.count ?? files.length, 10);
  e.writeUInt32LE(end.cdSize ?? at - cdOffset, 12);
  e.writeUInt32LE(end.cdOffset ?? cdOffset, 16);
  e.writeUInt16LE(end.comment?.length ?? 0, 20);
  put(e);
  if (end.comment) put(end.comment);
  if (end.after) put(end.after);
  return Buffer.concat(parts);
}

const file = (name: string, data: string | Buffer, more: Partial<Made> = {}): Made => ({ name: Buffer.from(name), data: Buffer.from(data as string), ...more });
const words = (n: number) => Array.from({ length: n }, () => pick(["mod", "car ", "track", "\n", "0.5,", "é"])).join("");
const noise = (n: number) => Buffer.from(Array.from({ length: n }, () => count(0, 255)));

const archives: [string, Buffer][] = [];
const add = (what: string, bytes: Buffer) => archives.push([what, bytes]);
const two = () => [file("mod.json", "{}"), file("a/b.json", words(40))];
add("plain", zip(two()));
add("stored", zip([file("mod.json", "{}", { method: 0 }), file("x.bin", noise(300), { method: 0 })]));
add("no entries", zip([]));
add("empty files", zip([file("e.txt", ""), file("f.txt", "", { method: 0 })]));
add("folders", zip([file("a/", "", { method: 0 }), file("a/b.txt", "b")]));
add("extra fields", zip([file("a.txt", "abc", { extra: 9 }), file("b.txt", "bcd", { extra: 40 })]));
add("a comment", zip(two(), { comment: Buffer.from("made here") }));
add("the end mark in the comment", zip(two(), { comment: Buffer.concat([Buffer.from("x"), Buffer.from([0x50, 0x4b, 5, 6]), Buffer.alloc(30, 7)]) }));
add("bytes after the end", zip(two(), { after: Buffer.from("trailing") }));
add("bytes before the first", zip(two(), { before: Buffer.from("MZ stub") }));
add("names not UTF-8", zip([{ name: Buffer.from([0x61, 0xff, 0x62, 0xc3, 0x2e, 0x74]), data: Buffer.from("x") }]));
add("names in UTF-8", zip([file("é/Ñandú.json", "x"), file("𝔸.txt", "y")]));
add("7z", Buffer.concat([Buffer.from([0x37, 0x7a, 0xbc, 0xaf, 0x27, 0x1c]), noise(60)]));
add("rar", Buffer.concat([Buffer.from([0x52, 0x61, 0x72, 0x21, 0x1a, 0x07, 1, 0]), noise(60)]));
add("a short 7z", Buffer.from([0x37, 0x7a, 0xbc, 0xaf, 0x27, 0x1c]));
add("nothing", Buffer.alloc(0));
add("short", Buffer.from("PK"));
add("text", Buffer.from(words(80)));
add("parts", zip(two(), { disk: 1 }));
add("zip64 count", zip(two(), { count: 0xffff }));
add("zip64 size", zip(two(), { cdSize: 0xffffffff }));
add("zip64 offset", zip(two(), { cdOffset: 0xffffffff }));
add("too many", zip(two(), { count: 20001 }));
add("just not too many", zip(two(), { count: 20000 }));
add("the directory past the end", zip(two(), { cdSize: 5000 }));
add("one more than there are", zip(two(), { count: 3 }));
add("one fewer than there are", zip(two(), { count: 1 }));
add("the directory's mark", zip(two(), { mark: 0x02014b51 }));
add("encrypted", zip([file("a.txt", "abc", { flags: 1 })]));
add("another flag", zip([file("a.txt", "abc", { flags: 0x808 })]));
add("another method", zip([file("a.txt", "abc", { method: 12 })]));
add("zip64 entry", zip([file("a.txt", "abc", { size: 0xffffffff })]));
add("stored, sizes differ", zip([file("a.txt", "abc", { method: 0, size: 4 })]));
add("twice", zip([file("a.txt", "abc"), file("a.txt", "abd")]));
add("over 2 GB", zip([file("a.txt", "abc", { size: 0x7fffffff }), file("b.txt", "abc")]));
add("just 2 GB", zip([file("a.txt", "abc", { size: 0x7ffffffd }), file("b.txt", "abc")]));
add("the local mark", zip([file("a.txt", "abc", { localMark: 7 })]));
add("the offset past the directory", zip([file("a.txt", "abc", { offset: 60 })]));
add("cut short", zip([file("a.txt", "abc", { compressed: 5000 })]));
add("shorter than said", zip([file("a.txt", words(30), { size: 9000 })]));
add("longer than said", zip([file("a.txt", words(30), { size: 10 })]));
add("the checksum", zip([file("a.txt", "abc", { crc: 5 })]));
add("the checksum, stored", zip([file("a.txt", "abc", { crc: 5, method: 0 })]));
add("damaged data", zip([file("a.txt", "abc", { raw: Buffer.from([0xff, 0xff, 0xff, 0xff]) })]));
add("data cut off", zip([file("a.txt", words(200), { raw: deflateRawSync(Buffer.from(words(200))).subarray(0, 60) })]));
add("data after its end", zip([file("a.txt", "abc", { raw: Buffer.concat([deflateRawSync(Buffer.from("abc")), Buffer.from("zz")]) })]));
add("a long one", zip([file("a.bin", Buffer.alloc(700_000, "lap ")), file("b.txt", "b")]));
for (let i = 0; i < 150; i++) {
  const whole = zip(Array.from({ length: count(1, 4) }, (_, k) => file(`${k}.json`, words(count(0, 60)), { method: pick([0, 8]) })));
  if (chance(0.8)) for (let n = count(1, 2); n > 0; n--) whole[count(0, whole.length - 1)] = count(0, 255);
  add(`damaged by chance ${i}`, chance(0.15) ? whole.subarray(0, count(0, whole.length)) : whole);
}

const FOLDERS = ["", "pack/", "pack/", "Pack/", "other/", "pack/data/", "pack/ui/", "pack/ui/full/", "pack/ui/full/more/", "data/", "ui/", "ui/gp/", "./", "../", "a:b/"];
const NAMES = ["mod.json", "mod.json", "mod.json", "x.glb", "X.GLB", "body.kn5", "data.acd", "car.ini", "ui_track.json", "models.ini", "MODELS_gp.ini",
  "track.xml", "track.acc", "track.ac", "Track.AC", "in.zip", "in.7z", "in.RAR", "a.txt", "A.txt", "run.exe", "noending", ".glb", "readme.md", "s.ogg",
  ".DS_Store", "Thumbs.db", "THUMBS.DB", "x.json.exe", "q?.json", "é.json", "É.json"];

async function main() {
  const zips = [];
  for (const [what, bytes] of archives) {
    let answer: unknown;
    try {
      const entries = await readZip(new Blob([bytes as Uint8Array<ArrayBuffer>]));
      const read = [];
      for (const e of entries) {
        try {
          read.push([e.path, e.size, String(crc32(await e.read()))]);
        } catch (err) {
          read.push([e.path, e.size, (err as Error).message]);
        }
      }
      answer = { entries: read };
    } catch (err) {
      if (!(err instanceof ZipError)) throw err;
      answer = { error: err.message, format: err.format ?? "" };
    }
    zips.push({ what, bytes: bytes.toString("base64"), answer });
  }
  /** Other games' folders, whole or with one file away */
  const GAMES = [
    ["car/data.acd", "car/body.kn5", "car/skins/a/x.dds"], ["car/data/car.ini", "car/body.KN5"], ["data/car.ini", "body.kn5"], ["car/data/car.ini", "body.kn5"],
    ["t/map.kn5", "t/ui/ui_track.json"], ["t/models_gp.ini", "t/ui/gp/ui_track.json"], ["t/models.ini", "t/ui/gp/more/ui_track.json"], ["map.kn5", "ui/ui_track.json"],
    ["t/remodels.ini", "t/ui/ui_track.json"], ["t/map.kn5", "t/uix/ui_track.json"], ["s/a.xml", "s/a.acc"], ["s/a.xml", "s/A.ac"], ["s/a.xml", "s/b.acc"], ["s/a.xml", "a.ac"],
    ["p/in.zip"], ["p/in.zip", "p/body.kn5", "p/data.acd"], ["t/map.kn5", "t/data.acd", "t/ui/ui_track.json"], ["s/a.xml", "s/a.ac", "x.rar"],
  ];
  const games = GAMES.flatMap((paths) => [paths, ...paths.map((_, i) => paths.filter((_, k) => k !== i))]);
  const answers = (paths: string[]) => ({ paths, root: packageRoot(paths), foreign: foreignContent(paths) ?? "", problems: packageFileProblems(paths) });
  const lists = games.map(answers).concat(Array.from({ length: 1500 }, () => {
    const only = chance(0.5) ? pick(FOLDERS) : null;
    const paths = [...new Set(Array.from({ length: count(0, 6) }, () => (only !== null && chance(0.9) ? only : pick(FOLDERS)) + pick(NAMES)))];
    return answers(paths);
  }));
  const junk = ["__MACOSX/a", "p/__MACOSX/a", "p__MACOSX/a", "__MACOSX", "a/.DS_Store", ".DS_Store", "x.DS_Store", ".DS_Store/a", "Thumbs.db", "a/thumbs.DB", "mythumbs.db", "__macosx/a", "a.ds_store", "mod.json"].map((p) => [p, isArchiveJunk(p)]);
  const bonneville = JSON.parse(readFileSync(new URL("../../test-content/cars/pontiac-bonneville-1958/mod.json", import.meta.url), "utf8"));
  const car = bonneville.cars[0];
  const swatch = ["#ccff00", "#000000"];
  const manifests = [
    bonneville,
    { ...bonneville, cars: [{ ...car, model: "deep/er/car.glb", skins: [{ id: "one", name: "One", swatch, files: ["carpaint.webp", "glass.webp"] }, { id: "two", name: "Two", swatch, dir: "liveries/two", files: ["carpaint.webp"] }] }] },
    { ...bonneville, cars: [{ ...car, model: "car.glb", skins: [{ id: "one", name: "One", swatch, files: ["carpaint.webp"] }] }] },
  ].flatMap((m) => {
    const checked = validateModManifest(m, modDefinitions());
    if (!checked.ok) console.error(checked.errors);
    return checked.ok ? [{ text: JSON.stringify(m), files: manifestFiles(checked.manifest) }] : [];
  });
  process.stdout.write(JSON.stringify({ zips, lists, junk, manifests }));
}
void main();
