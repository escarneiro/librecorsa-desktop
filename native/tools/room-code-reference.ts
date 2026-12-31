/**
 * A room's code and its password's key as the web version makes them. For `tests/room_connection_test.cpp`. From the
 * repository's root:
 *
 *   npx tsx native/tools/room-code-reference.ts > native/tests/room_code_reference.json
 */
import { CUSTOM_ROOM_CODE_RE, normalizeRoomCode, roomKeyFor } from "../../src/lib/net/room-key";
import { parseSocketBase } from "../../src/lib/net/online-config";

const typed = ["abc123", " LC-abc123 ", "RWA-XYZ", "lc-", "LC-LC-AB", "a b-c_d!e2f3g4", "", "é1ß", "ﬁx9", "ABCDEFGHI", "rwa-lc-77", "\ufeffQ2", "12", "ABC", "-"];
const passwords = ["", "secret", "Secret", "Sécret", "Se\u0301cret", " ", "🏎️".repeat(70), "x".repeat(64), "x".repeat(65), "パスワード"];
const addresses = ["https://a.example/api", "http://localhost:8787/api/", " wss://a.example/x// ", "a.example", "", "https://", "https:///x", "ws://b", "ftp://a", "HTTP://a"];

async function main() {
  const out = {
    codes: typed.map((t) => [t, normalizeRoomCode(t), CUSTOM_ROOM_CODE_RE.test(normalizeRoomCode(t))]),
    keys: await Promise.all(passwords.flatMap((p) => ["LC-abc12", "ABC12", "ZZ"].map(async (c) => [c, p, await roomKeyFor(c, p)]))),
    addresses: addresses.map((a) => [a, parseSocketBase(a) ?? ""]),
  };
  console.log(JSON.stringify(out));
}
void main();
