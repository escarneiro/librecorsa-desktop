/**
 * A replay clip's size, bits, lengths and file name as the web version has them (`replay-clip/clip-codec.ts`), for
 * `tests/clip_plan_test.cpp`. From the repository's root:
 *
 *   npx tsx native/tools/clip-reference.ts > native/tests/clip_reference.json
 */
import { clipBitrate, clipBytes, CLIP_AUDIO_BITRATE, clipLengthOptions, clipMaxSeconds, clipSize } from "../../src/lib/replay-clip/clip-codec";
import { clipFrameCount } from "../../src/lib/replay-clip/clip-sink";

const heights = [1, 200, 360, 361, 450, 720, 768, 899, 1050, 1080, 1200, 1440, 2160];
const sizes = heights.map((shown) => {
  const { width, height } = clipSize(shown, 1080);
  return { shown, width, height, bits: clipBitrate(width, height, 60) };
});
const audio = { bitrate: CLIP_AUDIO_BITRATE } as never;
const rooms: object[] = [];
for (const bitrate of [1_000_000, 9_953_280]) for (const room of [0, 1e5, 5e6, 1.3e8, 1e9, 1e13]) for (const sound of [false, true]) {
  const format = { bitrate, audio: sound ? audio : null };
  rooms.push({ bits: bitrate, room, sound, longest: clipMaxSeconds(format, room, false), bytes: clipBytes(format, 37.5) });
}
const lengths: object[] = [];
for (const available of [0, 0.4, 0.99, 1, 7.3, 14.4, 14.5, 14.6, 15, 15.6, 29.4, 30.5, 31, 59.7, 200.2, 599.6, 700, 1200])
  for (const most of [1, 12, 15, 40, 1200]) lengths.push({ available, most, offered: clipLengthOptions(available, most).map((o) => [o.s, o.whole]) });
const pictures = [[0, 0], [1, 1.001], [3.2, 18.2], [10, 40.0083], [0.05, 1200]].map(([start, end]) => ({ start, end, count: clipFrameCount(start, end, 60) }));
console.log(JSON.stringify({ sizes, rooms, lengths, pictures }));
