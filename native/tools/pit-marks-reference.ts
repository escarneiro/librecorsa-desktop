/**
 * What the web paints in the pit lane for the player, for tests/pit_marks_look_test.cpp: the way into the box
 * (`pit-guide-visual.ts`) and the box (`pit-box-visual.ts`), on the Test Pad with the made-up pit lanes of
 * tests/pit_road_reference.json, over a made-up ground and without one.
 *
 * Run on upstream's code, from the root of a checkout of its main with this file in its `native/tools/`:
 *
 *   npx tsx native/tools/pit-marks-reference.ts > native/tests/pit_marks_reference.json
 */
import { readFileSync } from "node:fs";
import * as THREE from "three";
import { createPitBoxVisual } from "../../src/lib/render/pit-box-visual";
import { createPitGuideVisual } from "../../src/lib/render/pit-guide-visual";
import type { GroundQuery } from "../../src/lib/sim/f12026-car/TrackColliderQuery";
import { pitBoxIndex } from "../../src/lib/sim/pit/ai-pit";
import { getActiveTrackData, type RawTrackJson, setActiveTrack } from "../../src/lib/track-data";
import type { PitPhase, PitTelemetry } from "../../src/types/f1";

const pits = JSON.parse(readFileSync("native/tests/pit_road_reference.json", "utf8")).circuits as { pitLane: unknown; pitboxes?: number }[];

/** As `MadeUpGround` in the test: near the road, sloping, and none in places */
const heightAt = (x: number, z: number) => (Math.sin(x * 0.05 + z * 0.03) > 0.9 ? null : 0.1 * Math.sin(x * 0.013 + z * 0.021) + 0.02 * x * 0.3 + 0.004 * z * Math.sin(x));
const ground = {
  query(x: number, z: number, _from: number, hit: { height: number }) {
    const y = heightAt(x, z);
    if (y === null) return false;
    hit.height = y;
    return true;
  },
} as unknown as GroundQuery;

const circuits = [0, 1, 4, 10, 11].map((k) => {
  const raw = JSON.parse(readFileSync("test-content/tracks/test_pad/track_data.json", "utf8"));
  raw.pitLane = pits[k].pitLane;
  if (pits[k].pitboxes !== undefined) raw.metadata.pitboxes = pits[k].pitboxes;
  setActiveTrack(`pit_${k}`, raw as RawTrackJson);
  const track = getActiveTrackData(1200);
  const lane = track.pitLane!;
  const box = lane.boxes[pitBoxIndex(lane, 0, 1)];
  const guides = [ground, null].map((on) => {
    const visual = createPitGuideVisual(track);
    visual.update({ wanted: true, lane, box, line: "gt3", ground: on });
    const g = (visual.group.children[0] as THREE.Mesh).geometry;
    return { seated: on !== null, positions: Array.from(g.getAttribute("position").array), colours: Array.from(g.getAttribute("color").array) };
  });
  // On the ground, on none, and where the ground ends beside the middle of the box
  const boxes = ["ground", "none", "part"].map((on) => {
    const visual = createPitBoxVisual(box);
    if (on !== "none") visual.seatOnGround((x, z) => (on === "part" && x + z > box.x + box.z + 1 ? null : heightAt(x, z)));
    visual.group.updateMatrixWorld(true);
    /** Each painted part's corners on the ground: its four, near left, near right, far left, far right */
    const parts: number[][] = [];
    const sign: number[][] = [];
    visual.group.traverse((o) => {
      const mesh = o as THREE.Mesh;
      if (!mesh.isMesh) return;
      const at = mesh.geometry.getAttribute("position");
      const corners = Array.from({ length: at.count }, (_, i) => new THREE.Vector3().fromBufferAttribute(at, i).applyMatrix4(mesh.matrixWorld).toArray());
      if (at.count === 4) parts.push([...corners[0], ...corners[1], ...corners[2], ...corners[3]]);
      else sign.push([...new THREE.Box3().setFromObject(mesh, true).min.toArray(), ...new THREE.Box3().setFromObject(mesh, true).max.toArray()]);
    });
    const looks = (["track", "approach", "lane", "box", "servicing", "released"] as PitPhase[]).flatMap((phase) =>
      [0, 0.3, 7.9].map((t) => {
        const pit = { phase, damage: 0, strategy: { boxRequested: phase === "track" && t > 0, nextCompound: "soft", repairDamage: true } } as unknown as PitTelemetry;
        visual.update(pit, true, t);
        const meshes: THREE.Mesh[] = [];
        visual.group.traverse((o) => (o as THREE.Mesh).isMesh && meshes.push(o as THREE.Mesh));
        const flat = meshes.filter((m) => m.geometry.getAttribute("position").count === 4).map((m) => m.material as THREE.MeshBasicMaterial);
        const lit = meshes[meshes.length - 1].material as THREE.MeshStandardMaterial;
        return visual.group.visible ? { phase, t, asked: phase === "track" && t > 0, paint: [...flat[0].color.toArray(), flat[0].opacity], fill: flat[4].opacity, sign: lit.emissive.toArray().map((c) => c * lit.emissiveIntensity) } : { phase, t, asked: false };
      })
    );
    return { on, parts, sign, looks };
  });
  return { pits: k, guides, boxes };
});
process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/pit-marks-reference.ts", circuits })}\n`);
