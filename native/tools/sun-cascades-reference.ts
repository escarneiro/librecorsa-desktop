/**
 * The sun's shadow maps as Three.js's SunLightShadow lays them out for made-up cameras, for tests/sun_cascades_test.cpp:
 * from the world to each cascade's place in the shadow picture, and how far into the view it is used.
 *
 * From the repository's root:
 *   npx tsx native/tools/sun-cascades-reference.ts > native/tests/sun_cascades_reference.json
 */
import * as THREE from "three";
import { SunLight } from "three/examples/jsm/lights/SunLight.js";

let seed = 20261224;
const random = () => {
  seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0;
  return seed / 4294967296;
};
const between = (lo: number, hi: number) => lo + (hi - lo) * random();

const cases = [];
for (let c = 0; c < 60; c++) {
  const fovDeg = between(20, 100);
  const aspect = between(0.6, 3.6);
  const camera = new THREE.PerspectiveCamera(fovDeg, aspect, 0.12, 5500);
  camera.position.set(between(-3000, 3000), between(-20, 300), between(-3000, 3000));
  const lookAt = camera.position.clone().add(new THREE.Vector3(between(-1, 1), between(-0.9, 0.5), between(-1, 1)));
  camera.lookAt(lookAt);
  // As the showroom moves its picture aside
  const shiftX = c % 4 === 3 ? between(-0.2, 0.2) : 0;
  if (shiftX) camera.setViewOffset(1600, 900, -shiftX * 1600, 0, 1600, 900);
  (camera as unknown as { _reversedDepth: boolean })._reversedDepth = true;
  camera.updateProjectionMatrix();
  camera.updateMatrixWorld();
  // Low, high and straight overhead
  const elevation = c % 10 === 9 ? 89.5 : between(1, 85);
  const toSun = new THREE.Vector3().setFromSphericalCoords(1, THREE.MathUtils.degToRad(90 - elevation), between(-3, 3));
  const light = new SunLight(0xffffff, 1);
  light.position.copy(toSun).multiplyScalar(220);
  light.updateMatrixWorld();
  const shadow = light.shadow;
  const mapSize = c % 3 ? 2048 : 1024;
  shadow.mapSize.set(mapSize, mapSize);
  shadow.radius = c % 2 ? 9 : 2.5;
  shadow.camera.near = 1;
  shadow.camera.far = c % 5 ? 250 : 120;
  shadow.camera._reversedDepth = true;
  shadow.updateMatrices(light, camera);
  const inner = shadow as unknown as { _cascadeData: THREE.Vector4[]; _viewports: THREE.Vector4[] };
  cases.push({
    fieldOfView: THREE.MathUtils.degToRad(fovDeg),
    // (`setViewOffset` gives it another)
    aspect: camera.aspect,
    position: camera.position.toArray(),
    axes: [0, 1, 2].map((i) => new THREE.Vector3().setFromMatrixColumn(camera.matrixWorld, i).toArray()),
    shiftX,
    toSun: toSun.toArray(),
    mapSize,
    radius: shadow.radius,
    reach: shadow.camera.far,
    cascades: [0, 1].map((i) => ({
      look: shadow.getMatrix(i).toArray(),
      depths: inner._cascadeData[i].toArray().slice(0, 3),
      viewport: inner._viewports[i].toArray(),
    })),
  });
}
process.stdout.write(`${JSON.stringify({ madeBy: "native/tools/sun-cascades-reference.ts", cases })}\n`);
