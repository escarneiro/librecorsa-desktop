/**
 * The states of the web's career kit (`/kit/career`), with what its screens work out for each: the careers, the race
 * just run, a round left half way. For `tests/career_view_test.cpp`, and for pictures beside the kit's
 * (`--career-state FILE,ID`). From the repository's root:
 *
 *   npx tsx native/tools/career-states.ts > native/tests/career_states.json
 *
 * Every state is made as if all the ladder's cars were there: the kit's own leaves some out.
 */
import { readFileSync, rmSync, writeFileSync } from "node:fs";
import path from "node:path";
import {
  careerLedger, disciplineOutline, keepRacingTarget, multiplierPreview, pathAhead, playerSeasonStats, promotionStatus, raceBriefing, recordOutcome,
  roundAiOf, roundScoreView, runProgress, seasonOfRound, seasonScoreSoFar, seasonUpTo,
} from "../../src/components/career/career-view";
import { careerSaveText, roundConditions, seasonStandings, type CareerRun, type RoundResult, type SeasonState } from "../../src/lib/career/career-state";
import { CAREER_DISCIPLINES, seriesById, type CareerSeries } from "../../src/lib/career/ladder";
import type { KitState } from "../../src/app/kit/career/fixtures";

let clock = 1_790_000_000_000;
Date.now = () => (clock += 1000);
let chance = 1;
Math.random = () => (chance = (chance * 48271) % 2147483647) / 2147483647;

const kit = path.join(__dirname, "../../src/app/kit/career");
const copy = path.join(kit, "fixtures-whole.ts");

const ids = (list: readonly CareerSeries[]) => list.map((s) => s.id);
// From the list itself: the registry leaves out circuits that aren't open yet, and gives the Test Pad for them
const index = JSON.parse(readFileSync(path.join(__dirname, "../../public/tracks/index.json"), "utf8")) as { id: string; lengthM: number; defaultTimeOfDay?: string }[];
const lapLength = (id: string) => index.find((t) => t.id === id)?.lengthM ?? 0;
const night = (id: string) => index.find((t) => t.id === id)?.defaultTimeOfDay === "night";

function scoreOf(r: RoundResult, season: SeasonState) {
  const series = seriesById(season.seriesId)!;
  const v = roundScoreView(r, { scoring: season.scoring, gridSize: season.race.gridSize, race: season.race, series });
  return { known: v.partsKnown, parts: v.breakdown.multParts.map((p) => [p.id, p.value]), mult: v.breakdown.mult, score: v.breakdown.score, ai: roundAiOf(r, v) };
}

function seasonViews(run: CareerRun, season: SeasonState) {
  const series = seriesById(season.seriesId)!;
  const part = (s: SeasonState) => ({
    standings: seasonStandings(s).map((r) => [r.who, r.points]),
    promotion: promotionStatus(s, series),
    stats: playerSeasonStats(s.rounds, s.race.gridSize),
    soFar: seasonScoreSoFar(s, series),
  });
  return {
    now: part(season),
    until: season.rounds.map((_, i) => part(seasonUpTo(season, i))),
    rounds: season.rounds.map((r) => (r ? scoreOf(r, season) : null)),
    mult: (({ base, upTo }) => ({ base, upTo }))(multiplierPreview(season, series)),
    conditions: season.settings.circuits.map((t, i) => roundConditions(run, season.seriesId, i, night(t))),
  };
}

async function main() {
  const text = readFileSync(path.join(kit, "fixtures.ts"), "utf8");
  const whole = text.replace(/const UPCOMING = new Set\(\[[^\]]*\]\);/, "const UPCOMING = new Set<string>();");
  if (whole === text) throw new Error("the kit's list of cars left out isn't where it was");
  writeFileSync(copy, whole);
  let states: Record<string, () => KitState>;
  let content: KitState["content"];
  try {
    const made = (await import(copy)) as typeof import("../../src/app/kit/career/fixtures");
    states = made.KIT_STATES;
    content = made.FULL;
  } finally {
    rmSync(copy);
  }
  const out: Record<string, unknown> = {};
  for (const [id, make] of Object.entries(states)) {
    if (id.endsWith("-full")) continue;
    const s = make();
    const race = s.summaries.find((x) => x.kind === "race");
    out[id] = {
      save: JSON.parse(careerSaveText(s.save)),
      view: s.view,
      unfinished: s.unfinished?.runId ?? null,
      race: race ?? null,
      seasonEnd: s.summaries.some((x) => x.kind === "season"),
      base: s.retryBase ?? null,
      careers: s.save.runs.map((run) => {
        const series = run.season ? seriesById(run.season.seriesId)! : null;
        const progress = runProgress(run);
        return {
          progress: { ...progress, series: progress.series?.id ?? null },
          path: series ? Object.fromEntries(Object.entries(pathAhead(run, series, content)).map(([k, v]) => [k, typeof v === "number" ? v : Array.isArray(v) ? ids(v) : undefined])) : null,
          briefing: run.season ? raceBriefing(run.season, run, lapLength, night) : null,
          season: run.season ? seasonViews(run, run.season) : null,
          past: run.history.map((h) => {
            const then = h.archive ? seasonOfRound({ season: null, history: [h] }, h.seriesId) : null;
            return { outcome: recordOutcome(h), last: keepRacingTarget(run, content, h), season: then ? seasonViews(run, then) : null };
          }),
          last: keepRacingTarget(run, content),
          running: careerLedger(run.history).map((x) => x.running),
        };
      }),
    };
  }
  const outlines = CAREER_DISCIPLINES.map((d) => {
    const o = disciplineOutline(d, content)!;
    return { starts: ids(o.starters), top: ids(o.top), steps: o.steps };
  });
  process.stdout.write(JSON.stringify({ outlines, states: out }) + "\n");
}
void main();
