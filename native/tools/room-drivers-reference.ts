/**
 * The laps that a room's computer drivers get in a qualifying in which they don't drive, by the web version's own
 * `room-ai-qualifying.ts`, for tests/room_drivers_test.cpp. In a checkout of upstream's main with this folder copied into
 * it, from the repository's root:
 *
 *   npx tsx native/tools/room-drivers-reference.ts > native/tests/room_drivers_reference.json
 */
import { roomAiQualifyingTimes } from "../../src/lib/sim/room-ai-qualifying";
import { roomAiSkillOf } from "../../src/lib/sim/room-ai-roster";
import { aiSkillModifiers } from "../../src/lib/sim/ai-tuning";
import type { RoomAiDriver } from "../../src/lib/net/wire";

const out: unknown[] = [];
const sessions = ["q1", "session_7f3a", "", "2026-12-31T10:00", "race_zzzzzzzzzzzz"];
for (const [i, session] of sessions.entries())
  for (const count of [1, 2, 6])
    for (const [skill, usual] of [[undefined, 83123], [100, 61000], [0, 75000], [55, 512345], [140, 90001], [-3, 90001]] as const) {
      const roster = Array.from({ length: count }, (_, k): RoomAiDriver => ({ id: `bot_${k + 1}`, name: "", code: "", color: "" }));
      const level = roomAiSkillOf(skill === undefined ? {} : { aiSkill: skill });
      const mods = aiSkillModifiers(level);
      const pace = (own: number) => Math.min(1.035, (1 - (1 - own) * mods.spread) * mods.paceMult);
      out.push({ session, count, skill, level, usual: usual + i, laps: Object.fromEntries(roomAiQualifyingTimes(roster, usual + i, 1, pace, session)) });
    }
console.log(JSON.stringify(out));
