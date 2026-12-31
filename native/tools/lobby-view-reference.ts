/**
 * What a room's page shows and allows in the web version, for `tests/lobby_view_test.cpp`: the drivers' names, the
 * steps of a connection, hidden codes, the rules an older host leaves out.
 *
 *   npx tsx native/tools/lobby-view-reference.ts > native/tests/lobby_view_reference.json
 */
import { netSteps } from "../../src/components/hud/gt-like/net-meter";
import { CAR_META_BY_ID } from "../../src/lib/cars/car-names";
import { maskRoomCodesInText } from "../../src/lib/net/invite-room";
import { withLobbyDefaults } from "../../src/lib/net/wire";
import { randomDriverProfile, sanitizeDriverName } from "../../src/lib/settings/player-settings";
import { mulberry32 } from "../../src/lib/audio/ui-sound";

const chance = mulberry32(1108);
const of = <T,>(list: readonly T[]) => list[Math.floor(chance() * list.length)];

const names = [
  "", "   ", "Ana", "  Ana  Souza ", "<b>Ana</b>", "A name that is much too long", "Joào Çédille", "日本語の名前がとても長いので切られます",
  "🏁🏎️ racer 🏁🏁🏁🏁🏁🏁🏁🏁🏁🏁", "tab\tand\nline", "\u00a0wide\u3000", "\u007f\u0001", "sixteen letters!!", "fifteen letters 1 ", "<>", "Driver",
].map((typed) => [typed, sanitizeDriverName(typed)]);

const made = Array.from({ length: 40 }, () => {
  const drawn: number[] = [];
  const is = randomDriverProfile(() => {
    drawn.push(chance());
    return drawn[drawn.length - 1];
  });
  return { drawn, name: is.name, code: is.code };
});

const trips = [null, 0, 69.9, 70, 119.99, 120, 179, 180, 259.9, 260, 900, NaN, Infinity];
const losses = [0, 1.99, 2, 7.99, 8, 60, NaN];
const steps = trips.flatMap((rttMs) => losses.map((lossPct) => [String(rttMs), String(lossPct), netSteps({ rttMs, lossPct })]));

const PARTS = ["K7Q2XD", "ABC", "LC-K7Q2XD", "lc-ABC", "Lc-K7Q2XD", "RWA-ABC", "rWa-K7Q2XD", "xLC-ABC", "k7q2xd", "K7Q2XDE", "_ABC", "ABC_", "ABC…", "(K7Q2XD)", "-", "Joining room", "é", ".", "9-ABC", "LC", "zz-LC-ABC"];
const masked = Array.from({ length: 300 }, () => {
  const text = Array.from({ length: 1 + Math.floor(chance() * 5) }, () => of(PARTS)).join(of(["", " ", " ", " "]));
  return [text, maskRoomCodesInText(text, ["K7Q2XD", "ABC"], true)];
});

const defaults = withLobbyDefaults({});
// The first car of each model, also where this copy of the game hasn't its files
const titles: Record<string, string> = {};
for (const car of Object.values(CAR_META_BY_ID)) titles[car.physics] ??= car.title;
process.stdout.write(JSON.stringify({ names, made, steps, masked, defaults, titles }) + "\n");
