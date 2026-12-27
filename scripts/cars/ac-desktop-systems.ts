/**
 * The systems of an Assetto Corsa car that the web's simulation has no physics for, as the desktop version drives them:
 * the `desktop` object beside `profile` in a mod's physics.json. The web passes over it, so one package works in both.
 *
 * - `toeDeg`: suspensions.ini TOE_OUT. AC gives it as a change of the steering link's length (m), so what it does to the
 *   wheel depends on the link's arm: ahead of the steering axis a longer link turns the wheel's front outwards, behind it
 *   inwards. (Of the 177 cars at hand with a link and a toe at the rear, 148 have toe-in read so, as road cars do.)
 * - `brakeLock`: electronics.ini [EDL], the brake on the faster of an axle's driven wheels
 * - the controllers, each as its tables in turn (`acDeliveryControl` reads the files): `diffLockNm` (ctrl_single_lock.ini,
 *   in place of drivetrain.ini PRELOAD), `frontBrakeShare` (ctrl_ebb.ini, in place of FRONT_SHARE), `rearSteerDeg`
 *   (ctrl_4ws.ini, which moves the rear links sideways by metres), and `turningBrakeNm` (steer_brake_controller.ini, on
 *   the right rear wheel when positive)
 */
import type { DeliveryStage } from '../../src/lib/sim/f12026-car/F12026CarConfig';
import type { ModData } from '../lib/mod-data';

/** A controller's input here: the web's, and three that only these files read */
export type DesktopInput = DeliveryStage['input'] | 'steerDeg' | 'leftLoadShare' | 'rightLoadShare';
export type DesktopStage = Omit<DeliveryStage, 'input'> & { input: DesktopInput };

export interface BrakeLock {
  power: { torqueNm: number; deadZone: number; fullSpin: number };
  coast: { torqueNm: number; deadZone: number; fullSpin: number };
}

export interface DesktopSystems {
  /** Of each wheel at rest (degrees), positive with the fronts inwards */
  toeDeg?: { front: number; rear: number };
  brakeLock?: BrakeLock;
  diffLockNm?: DesktopStage[];
  frontBrakeShare?: DesktopStage[];
  /** Positive to the right */
  rearSteerDeg?: DesktopStage[];
  turningBrakeNm?: DesktopStage[];
}

/** The inputs of these files that a motor's delivery doesn't have; the steering's in degrees of the wheel, as AC has it */
export const DESKTOP_INPUTS: Readonly<Record<string, DesktopInput>> = {
  STEER_DEG: 'steerDeg',
  STEER: 'steerDeg',
  STEER_ANGLE: 'steerDeg',
  STEERING: 'steerDeg',
  LOAD_SPREAD_LF: 'leftLoadShare',
  LOAD_SPREAD_RF: 'rightLoadShare',
};

/** What a controller file gives: its stages, and what of it was left out */
export interface ReadControl {
  control: DesktopStage[];
  dropped: string[];
  readsZero: string[];
}

const DEG = 180 / Math.PI;
const round = (x: number) => Number(x.toPrecision(6));

/**
 * How far ahead of the wheel's steering axis its steering link holds it (m, negative behind), at the link's height;
 * undefined for an axle without one (a live axle, a COSMIC one)
 */
export function linkArm(mod: ModData, axle: 'FRONT' | 'REAR'): number | undefined {
  const f = 'suspensions.ini';
  const type = (mod.text(f, axle, 'TYPE') ?? '').toUpperCase().trim();
  const point = (key: string): number[] | undefined => {
    const v = mod.vec(f, axle, key);
    return v.length === 3 && v.every(Number.isFinite) ? v : undefined;
  };
  const top = type === 'DWB' ? point('WBTYRE_TOP') : type === 'STRUT' ? point('STRUT_CAR') : undefined;
  const foot = point('WBTYRE_BOTTOM');
  const link = point('WBTYRE_STEER');
  if (!top || !foot || !link || Math.abs(top[1] - foot[1]) < 1e-3) return undefined;
  const at = (link[1] - foot[1]) / (top[1] - foot[1]);
  const arm = link[2] - (foot[2] + at * (top[2] - foot[2]));
  return Math.abs(arm) >= 0.02 ? arm : undefined;
}

/** electronics.ini [EDL]; undefined for a car without one */
export function acBrakeLock(mod: ModData): BrakeLock | undefined {
  const el = (key: string) => mod.num('electronics.ini', 'EDL', key);
  if (!(el('PRESENT') > 0)) return undefined;
  const map = (side: 'POWER' | 'COAST') => {
    const or0 = (x: number) => (Number.isFinite(x) ? Math.max(0, x) : 0);
    const deadZone = or0(el(`DEAD_ZONE_${side}`));
    return { torqueNm: or0(el(`BRAKE_TORQUE_${side}`)), deadZone, fullSpin: Math.max(deadZone, or0(el(`MAX_SPIN_${side}`))) };
  };
  const lock = { power: map('POWER'), coast: map('COAST') };
  return lock.power.torqueNm > 0 || lock.coast.torqueNm > 0 ? lock : undefined;
}

/**
 * @param read a controller file's stages, with `DESKTOP_INPUTS` (`acDeliveryControl` in ac-physics-patch.ts)
 * @param skip takes what can't be carried, and why
 */
export function acDesktopSystems(mod: ModData, read: (file: string) => ReadControl, skip: (from: string, why: string) => void): DesktopSystems {
  const out: DesktopSystems = {};
  const arms = { FRONT: linkArm(mod, 'FRONT'), REAR: linkArm(mod, 'REAR') };
  const toe = (axle: 'FRONT' | 'REAR'): number => {
    const length = mod.num('suspensions.ini', axle, 'TOE_OUT');
    if (!Number.isFinite(length) || length === 0) return 0;
    const arm = arms[axle];
    if (arm === undefined || Math.abs(length) > 0.5 * Math.abs(arm)) {
      skip(`suspensions.ini [${axle}] TOE_OUT`, 'the axle has no steering link to turn its length into an angle');
      return 0;
    }
    return round(-Math.asin(length / arm) * DEG);
  };
  const toeDeg = { front: toe('FRONT'), rear: toe('REAR') };
  if (toeDeg.front !== 0 || toeDeg.rear !== 0) out.toeDeg = toeDeg;

  const control = (file: string): DesktopStage[] | undefined => {
    if (!mod.sections(file).includes('CONTROLLER_0')) return undefined;
    const { control: stages, dropped, readsZero } = read(file);
    for (const d of dropped) skip(`${file} ${d}`, 'its table is left out');
    // A table of a value nobody gives here would stand at 0 for good, and with it the whole controller
    if (readsZero.length || !stages.length) {
      skip(file, `reads ${readsZero.join(', ') || 'nothing'}, which the game doesn't have: the car goes without it`);
      return undefined;
    }
    return stages;
  };
  out.diffLockNm = control('ctrl_single_lock.ini');
  out.frontBrakeShare = control('ctrl_ebb.ini');
  const links = control('ctrl_4ws.ini');
  if (links && arms.REAR !== undefined) {
    // Both links go sideways together (positive to the right for the wheels when they hold them behind their axis)
    const k = round(-DEG / arms.REAR);
    out.rearSteerDeg = [...links, { input: 'none', combine: 'mult', lut: [[0, k], [1, k]], min: -1e6, max: 1e6 }];
  } else if (links) skip('ctrl_4ws.ini', 'the rear axle has no steering links to move');
  out.turningBrakeNm = control('steer_brake_controller.ini');
  return JSON.parse(JSON.stringify(out)) as DesktopSystems;
}
