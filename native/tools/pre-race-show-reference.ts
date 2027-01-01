/**
 * The web's show before a career's round, for tests/pre_race_show_test.cpp: its scenes and where a press goes
 * (`show-timeline.ts`), the circuit as it is drawn (`circuit-stage.ts`), and the show and its cameras from frame to
 * frame (`PreRaceShowDirector`).
 *
 * In a checkout of upstream's main with this folder and `native/tests` copied into it, from the repository's root:
 *   npx tsx native/tools/pre-race-show-reference.ts > native/tests/pre_race_show_reference.json
 */
import { readFileSync } from "node:fs";
import * as THREE from "three";
import { PreRaceShowDirector, type ShowCars, type ShowFrame, type ShowGridRow } from "../../src/lib/render/pre-race-show";
import { circuitStageModel, projectStage, type StageView, stageSectors, stageYaw, wallShade } from "../../src/lib/show/circuit-stage";
import type { ShowContext } from "../../src/lib/show/show-context";
import { aerialCut, buildShowTimeline, gridPairs, nextStopS, sceneAt, type ShowKind, type ShowMarkers } from "../../src/lib/show/show-timeline";
import { seededRng } from "../../src/lib/sim/ai-tuning";
import { getActiveTrackData, type RawTrackJson, setActiveTrack, TURN_METADATA } from "../../src/lib/track-data";

const rnd = seededRng(916);
const within = (a: number, b: number) => a + rnd() * (b - a);
const whole = (a: number, b: number) => Math.floor(within(a, b + 1));
const xyz = (v: THREE.Vector3) => [v.x, v.y, v.z];
const none = -1000;
const brief = (x: number) => Math.round(x * 1000) / 1000;
/** JSON has no infinity */
const end = (s: number) => (Number.isFinite(s) ? s : none);

const KINDS: ShowKind[] = ["race", "qualifying", "grid", "test"];
const SCENES = ["title", "circuit", "aerial", "tyres", "gridIntro", "gridPair", "field", "car", "ready"];

const marksOf = (i: number): ShowMarkers | undefined =>
  i % 3 === 0 ? undefined : { tyresAtS: within(5, 60), gridAtS: within(15, 70), climaxS: within(20, 120) };
const timelines = Array.from({ length: 160 }, (_, i) => {
  const [kind, cars, marks] = [i % 4, i < 60 ? i >> 2 : whole(-1, 40), marksOf(i)];
  const plan = buildShowTimeline(KINDS[kind], cars, marks);
  const pairs = plan.scenes.filter((s) => s.id === "gridPair").length;
  const at = Array.from({ length: 12 }, (_, k) => {
    const t = k < 4 ? plan.scenes[k % plan.scenes.length].startS : within(-1, plan.readyAtS + 5);
    const mine = rnd() < 0.3 ? null : whole(0, Math.max(0, pairs - 1));
    const found = sceneAt(plan, t);
    return [t, mine ?? -1, found.index, found.localS, found.progress, nextStopS(plan, t, mine)];
  });
  return {
    kind, cars, marks: marks ? [marks.tyresAtS, marks.gridAtS, marks.climaxS] : null,
    scenes: plan.scenes.map((s) => [SCENES.indexOf(s.id), s.startS, end(s.endS), s.pair ?? -1]),
    ready: plan.readyAtS, music: plan.musicFromS, pair: plan.pairS, at,
  };
});
const cuts = Array.from({ length: 60 }, () => {
  const [scene, local] = [within(1, 40), within(-1, 41)];
  const cut = aerialCut(scene, local);
  return [scene, local, cut.shot, cut.shotS, cut.cutS];
});
const pairs = Array.from({ length: 8 }, (_, n) => gridPairs(Array.from({ length: n }, (_, i) => i)));

const HILLY = JSON.parse(readFileSync("native/tests/hilly_track.json", "utf8"));
const PAD = JSON.parse(readFileSync("test-content/tracks/test_pad/track_data.json", "utf8"));
const TRACKS: Record<string, unknown> = {
  pad: PAD,
  hilly: HILLY,
  climb: { ...HILLY, metadata: { ...HILLY.metadata, pointToPoint: { finishS: 2100, endS: 2500, startS: 6000 } } },
};

const turned = (q: THREE.Quaternion) => [q.x, q.y, q.z, q.w];
const frames = 450;
const circuits = Object.entries(TRACKS).map(([name, data]) => {
  setActiveTrack("test_pad", data as RawTrackJson);
  const track = getActiveTrackData();
  const model = circuitStageModel(track.samples, track.totalLengthM, TURN_METADATA, !track.pointToPoint)!;
  const stage = {
    radius: model.radius, rise: model.elevationM, closed: model.closed,
    points: model.points.map((p) => [p.x, p.y, p.z, p.s, p.u, p.sector]),
    turns: model.turns.map((t) => [t.number, t.at]),
    sectors: stageSectors(model).map((s) => [s.sector, s.start, s.mid]),
    seen: Array.from({ length: 60 }, () => {
      const t = within(0, 40);
      const view: StageView = {
        yaw: stageYaw(model, t), pitch: within(0.3, 1.5), width: within(300, 2000), height: within(300, 1400), centreX: within(0, 900), centreY: within(0, 700), fill: within(0.5, 1),
      };
      const at = [within(-900, 900), within(-60, 60), within(-900, 900)];
      const out = projectStage(model, view, at[0], at[1], at[2], { x: 0, y: 0, depth: 0 });
      const [a, b] = [whole(0, model.points.length - 1), whole(0, model.points.length - 1)];
      return [t, view.yaw, view.pitch, view.width, view.height, view.centreX, view.centreY, view.fill, ...at, out.x, out.y, out.depth, a, b, wallShade(model.points[a], model.points[b], view.yaw)];
    }),
  };

  // Rounds one after another, whatever the drive and the player do in them
  const shows = Array.from({ length: 16 }, (_, n) => {
    let jump = none;
    let ended = 0;
    const director = new PreRaceShowDirector(track, () => ended++, (t) => (jump = t));
    const camera = new THREE.PerspectiveCamera(50, 1.78);
    const size = whole(0, 14);
    const mine = size > 0 && rnd() < 0.9 ? whole(0, size - 1) : -1;
    const grid: ShowGridRow[] = Array.from({ length: size }, (_, i) => ({ code: `C${i}`, color: "#fff", isPlayer: i === mine, lapMs: null }));
    const slots = track.spawnGrid;
    const places = grid.map((_, i) => {
      const slot = slots[i % Math.max(1, slots.length)];
      return rnd() < 0.15 || !slot ? null : new THREE.Vector3(slot.position[0] + within(-1, 1), slot.position[1], slot.position[2] + within(-1, 1) - i);
    });
    const turn = new THREE.Quaternion().setFromEuler(new THREE.Euler(within(-0.1, 0.1), within(-3, 3), within(-0.1, 0.1), "YXZ"));
    const at = new THREE.Vector3(within(-500, 500), within(0, 20), within(-500, 500));
    const wheel = new THREE.Vector3((rnd() < 0.5 ? 1 : -1) * 0.8, 0.3, 1.4).applyQuaternion(turn).add(at);
    const cars: ShowCars = {
      player: n % 9 === 8 ? null : { position: at, quaternion: turn }, frontWheel: n % 7 === 6 ? null : wheel,
      carOf: (code) => places[Number(code.slice(1))], fogDensity: rnd() < 0.5 ? 0.00035 : within(0, 0.003), still: false,
    };
    const marks = marksOf(n);
    const markers = marks && { tyresAtS: Math.min(30, marks.tyresAtS), gridAtS: Math.min(40, marks.gridAtS), climaxS: Math.min(60, marks.climaxS) };
    // Every other one is left to play
    const calm = n % 8 < 4;
    const eager = calm ? 0.1 : rnd();
    let now = 0;
    let round = { series: 0, index: 0, test: n % 4 === 3, drivers: whole(1, 14) };
    const contextOf = (r: typeof round) =>
      ({ seriesId: `s${r.series}`, roundIndex: r.index, test: r.test ? {} : undefined, drivers: Object.fromEntries(Array.from({ length: r.drivers }, (_, i) => [`D${i}`, {}])) }) as unknown as ShowContext;
    const steps: unknown[] = [];
    // [what, ...]: the test does the same
    for (let i = 0; i < frames; i++) {
      const before: unknown[] = [];
      if (i === 5 || rnd() < (calm ? 0.0005 : 0.004)) {
        if (rnd() < 0.5) round = { ...round, index: round.index + whole(0, 1), test: rnd() < 0.1 ? !round.test : round.test };
        const gone = i !== 5 && rnd() < 0.2;
        const told = rnd() < 0.5;
        director.arm(gone ? null : contextOf(round), told ? markers : undefined);
        before.push(["arm", gone ? null : [round.series, round.index, Number(round.test), round.drivers], Number(told)]);
      }
      const dt = rnd() < 0.05 ? 0 : brief(rnd() < 0.05 ? within(0.2, 0.4) : within(0.1, 0.25));
      now = brief(now + dt + (rnd() < 0.02 ? 1 : 0));
      if (rnd() < 0.02 * eager || (rnd() < 0.3 && before.length)) {
        const what = ["press", "press", "press", "next", "skip", "start"][whole(0, 5)];
        if (what === "press") director.press(now * 1000);
        else if (what === "next") director.next();
        else if (what === "skip") director.skip();
        else director.startNow();
        before.push([what]);
        if (what === "press" && rnd() < 0.3) {
          director.press(now * 1000 + 200);
          before.push(["again"]);
        }
      }
      const practice = round.test ? (rnd() < 0.8 ? "standing" : "moving") : undefined;
      const frame: ShowFrame = {
        dt, allowed: rnd() > 0.003 || calm, suppressed: rnd() < 0.002 && !calm, qualifying: n % 4 === 1 && i % 225 < 30, atLights: i % 225 > 45, practice,
        grid: i % 225 > 45 ? grid : [], playerS: brief(within(0, track.totalLengthM)), musicS: n % 3 === 1 && i % 50 > 4 ? director.timeS() + within(-1, 1.5) : null, musicExpected: n % 3 === 1,
      };
      director.update(frame);
      const ui = director.getSnapshot();
      const placed = director.placeCamera(camera, cars);
      const ahead = new THREE.Vector3();
      camera.getWorldDirection(ahead);
      const look = (director as unknown as { look: THREE.Vector3 }).look;
      steps.push([
        before, now, [frame.dt, Number(frame.allowed), Number(frame.suppressed), Number(frame.qualifying), Number(frame.atLights), practice ? (practice === "standing" ? 1 : 2) : 0, frame.playerS, frame.musicS ?? none, Number(frame.musicExpected)],
        [Number(director.playing), director.timeS(), director.playing ? ui.sceneIndex : -1, ui.pair ?? -1, ui.epoch, Number(director.wantsGrid), Number(director.gridShowNext), ended, jump],
        placed && i % 4 === 0 ? [...xyz(camera.position), ...xyz(look), camera.fov] : placed ? 1 : 0,
      ]);
    }
    return {
      mine, places: places.map((p) => (p ? xyz(p) : null)), player: cars.player && [...xyz(at), ...turned(turn)], wheel: cars.frontWheel && xyz(wheel),
      haze: cars.fogDensity, marks: markers ? [markers.tyresAtS, markers.gridAtS, markers.climaxS] : null, steps,
    };
  });
  return { name, stage, shows };
});

process.stdout.write(JSON.stringify({ timelines, cuts, pairs, circuits }));
