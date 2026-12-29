/**
 * What the web version's HUD shows of the cars round the player's, for `tests/cars_about_test.cpp`: fingerprints of the
 * proximity radar (`evaluateRadar`, its arcs), the names over the cars (`OverheadNameplateProjector`, a made-up
 * picture after another, so that names stick to their places) and what `SplitGaps` writes. From the repository's root:
 *
 *   npx tsx native/tools/cars-about-reference.ts > native/tests/cars_about_reference.inc
 */
import "./css-stub";
import React from "react";
import { renderToStaticMarkup } from "react-dom/server";
import * as THREE from "three";
import { SplitGaps } from "../../src/components/hud/SplitGaps";
import { evaluateRadar, radarSideArcPath } from "../../src/components/hud/third-party-data";
import { I18nProvider } from "../../src/i18n/I18nProvider";
import { OverheadNameplateProjector, type NameplatePeerInput } from "../../src/lib/render/overhead-nameplates";
import { printFingerprints, within } from "./fingerprint";

const chance = (share: number) => within(0, 1) < share;
const pick = (n: number) => Math.floor(within(0, n));
const textOf = (s: string): number[] => [s.length, ...Array.from({ length: s.length }, (_, i) => s.charCodeAt(i))];

function radar(): number[] {
  const blips = Array.from({ length: pick(7) }, () => {
    const beside = chance(0.5);
    const reach = beside ? 9 : 32;
    return { x: chance(0.03) ? 0 : within(-reach, reach), z: chance(0.03) ? 0 : within(-reach, reach), yaw: 0, color: "" };
  });
  // One as far to the side as another
  if (blips.length > 1 && chance(0.1)) blips[1] = { ...blips[0], z: blips[0].z * within(-1.2, 1.2) };
  const out = evaluateRadar(blips);
  const numbers = [out.blips.length, out.opacity];
  for (const b of out.blips) numbers.push(blips.indexOf(b.blip as (typeof blips)[number]), b.dist, b.opacity, b.overlapLevel, b.side);
  for (const [side, car] of [[-1, out.leftCar], [1, out.rightCar]] as const) {
    numbers.push(car ? out.blips.indexOf(car) : -1);
    if (car) numbers.push(...textOf(radarSideArcPath(side, car)));
  }
  return numbers;
}

let projector: OverheadNameplateProjector;
const camera = new THREE.PerspectiveCamera(50, 16 / 9, 0.05, 4000);
let peers: NameplatePeerInput[] = [];
let standings: { driverCode: string; teamColorHex: string; isPlayer: boolean; bestLapMs: number | null }[] = [];
function names(i: number): number[] {
  if (i % 50 === 0) {
    projector = new OverheadNameplateProjector();
    const spread = chance(0.5) ? 40 : 200;
    peers = Array.from({ length: 1 + pick(24) }, (_, n) => ({
      peerId: String(n).padStart(3, "0"),
      driverCode: "ABCDEFGHIJKLMNOPQRSTUVWXYZ".slice(0, 1 + pick(chance(0.2) ? 26 : 10)) + String(n),
      teamColorHex: "",
      isAiPeer: true,
      position: { x: within(-spread, spread), y: within(-2, 2), z: within(-spread, spread) },
    }));
    standings = peers.map((p) => ({ driverCode: p.driverCode, teamColorHex: "", isPlayer: false, bestLapMs: chance(0.3) ? null : 60000 + pick(8) }));
    standings.splice(pick(standings.length + 1), 0, { driverCode: "YOU", teamColorHex: "", isPlayer: true, bestLapMs: chance(0.5) ? 60000 : null });
  }
  for (const p of peers) {
    (p.position as { x: number }).x += within(-0.5, 0.5);
    (p.position as { z: number }).z += within(-0.5, 0.5);
  }
  const at = [within(-3, 3), within(0.5, 4), within(-3, 3)];
  const to = [within(-20, 20), within(-1, 2), within(8, 30)];
  const fov = within(25, 90);
  const w = 600 + pick(1400);
  const h = 400 + pick(700);
  const race = chance(0.8);
  camera.fov = fov;
  camera.aspect = w / h;
  camera.updateProjectionMatrix();
  camera.position.set(at[0], at[1], at[2]);
  camera.lookAt(to[0], to[1], to[2]);
  const shown = projector.project(peers, camera, w, h, { race: race ? ({ standings } as never) : null });
  // The picture's matrices are worked out otherwise here: alike to far under a pixel, not to the last bit
  const round = (v: number) => Math.round(v * 1000) / 1000;
  return [shown.length, ...shown.flatMap((e) => [Number(e.peerId), round(e.x), round(e.y), round(e.opacity), e.rank ?? 0, e.fastestLap ? 1 : 0])];
}

function splits(i: number): number[] {
  // React takes its time
  if (i % 10 !== 0) return [];
  const side = (code: string) =>
    chance(0.1)
      ? undefined
      : {
          driverCode: code,
          teamColorHex: "#fff",
          gapS: chance(0.8) ? within(0, 12) : within(0, 300),
          changeS: chance(0.2) ? undefined : chance(0.3) ? (pick(5) - 2) * 0.05 : within(-0.3, 0.3),
        };
  const ahead = side("AAA");
  const behind = side("BBB");
  const html = renderToStaticMarkup(
    React.createElement(I18nProvider, null, React.createElement(SplitGaps, { splits: { ahead, behind }, variant: "panel" })),
  );
  // Each side's own words, and which way it goes by its colour
  const lines = html.split('class="flex items-center gap-2').slice(1);
  return [
    lines.length,
    ...lines.flatMap((line) => {
      const words = line.replace(/<svg.*?<\/svg>/g, "").match(/>[^<>]+</g)!.map((m) => m.slice(1, -1));
      const way = line.includes("lc-gain") ? 1 : line.includes("lc-loss") ? -1 : 0;
      return [way, ...textOf(words.join("|"))];
    }),
  ];
}

printFingerprints("cars-about-reference.ts", 20000, { radar, names, splits });
