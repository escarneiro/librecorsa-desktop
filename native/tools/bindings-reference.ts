/**
 * What the web version's bindings give, for `tests/bindings_test.cpp` to compare `content/bindings` with: its layouts
 * and actions, runs of keys and buttons given to actions and taken from them, pedals moved about, the names of keys,
 * and what the bound buttons, pedals and keys then do as they are held, and the right stick that looks around. From the repository's root:
 *
 *   npx tsx native/tools/bindings-reference.ts > native/tests/bindings_reference.json
 */
import * as B from "../../src/lib/input/bindings";
import { captureWheelButton, padButtonIsGearForNeutral } from "../../src/lib/input/wheel-setup";
import { DEFAULT_WHEEL_SETTINGS, DeviceInputReader, emptyWheelButtons, newlyPressedButton, newlyPressedPadPedal, snapshotButtons, type ButtonBinding, type DeviceInputSettings, type PadLike } from "../../src/lib/input/device-input";
import { FREE_LOOK_RANGE_MAX, FREE_LOOK_RANGE_MIN, stickToLook } from "../../src/lib/input/free-look";
import { heldActionsOf, PhysicalKeys, type KeyOwner } from "../../src/lib/input/held-keys";

/** mulberry32 from a fixed seed: the runs are written out with their answers, so any repeatable chance will do */
let seed = 0x0b1dbeef;
function within(lo: number, hi: number): number {
  seed = (seed + 0x6d2b79f5) | 0;
  let t = seed;
  t = Math.imul(t ^ (t >>> 15), t | 1);
  t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
  return lo + (((t ^ (t >>> 14)) >>> 0) / 4294967296) * (hi - lo);
}
const chance = (share: number) => within(0, 1) < share;
const pick = <T>(list: readonly T[]): T => list[Math.floor(within(0, list.length))];
/** What of `now` is not as it was: whole maps at each step would make a large file */
const changes = <T extends object>(before: T, now: T) =>
  Object.fromEntries(Object.entries(now).filter(([k, v]) => JSON.stringify(v) !== JSON.stringify((before as Record<string, unknown>)[k])));
const KEYS = B.KEY_ACTIONS.map((a) => a.id);
const PADS = B.PAD_ACTIONS.map((a) => a.id);
// Never the port's own: F9 and F10 (its two actions), F11 (its full screen)
const CODES = [...new Set(Object.values(B.DEFAULT_KEY_BINDINGS).flat()), "KeyÇ", "F1", "ControlLeft", "AltLeft", "Digit5", "Escape", "Slash", "IntlBackslash"];

const keyRuns: unknown[] = [];
for (let r = 0; r < 60; r++) {
  const layout = pick(B.KEY_LAYOUT_IDS);
  let keys = B.keyLayoutBindings(layout);
  // A file may have keys shared by two actions, and up to four of them
  const shared: [string, string][] = [];
  for (let i = 0; i < 4; i++) if (chance(0.4)) shared.push([pick(KEYS), pick(CODES)]);
  for (const [a, c] of shared) if (keys[a as B.KeyAction].length < 4) keys[a as B.KeyAction].push(c);
  const steps: unknown[] = [];
  for (let i = 0; i < 30; i++) {
    const action = pick(KEYS);
    const slot = Math.floor(within(0, chance(0.2) ? 4 : B.KEY_SLOTS));
    const code = chance(0.15) ? null : pick(CODES);
    const before = structuredClone(keys);
    keys = code === null ? B.clearKey(keys, action, slot) : B.rebindKey(keys, action, slot, code);
    steps.push({ action, slot, code, changed: changes(before, keys), layout: B.matchKeyLayout(keys), ...(i % 6 === 5 ? { lookup: Object.fromEntries(B.buildKeyLookup(keys)) } : {}) });
  }
  keyRuns.push({ layout, shared, steps });
}

const source = (): B.PadPedalSource => (chance(0.5) ? { kind: "button", button: Math.floor(within(0, 17)) } : { kind: "axis", axis: Math.floor(within(0, 4)), sign: chance(0.5) ? 1 : -1 });
const padRuns: unknown[] = [];
for (let r = 0; r < 80; r++) {
  const layout = pick(B.PAD_LAYOUT_IDS);
  let buttons = { ...B.PAD_LAYOUTS[layout].buttons };
  let steer = pick(B.PAD_STEER_STICKS);
  let sources = B.withPedalSet(B.DEFAULT_PAD_PEDAL_SOURCES, B.PAD_LAYOUTS[layout].pedals, steer);
  const start = { steer, sources };
  const steps: unknown[] = [];
  for (let i = 0; i < 30; i++) {
    const way = pick(["button", "button", "clear", "pedal", "pedal", "set", "steer", "steer"]);
    const step: Record<string, unknown> = { way };
    const before = { ...buttons };
    if (way === "button") {
      const [action, button] = [pick(PADS), Math.floor(within(0, 17))];
      Object.assign(step, { action, button, onPedal: B.pedalOnButton(sources, button), gear: padButtonIsGearForNeutral(action, button, buttons) });
      buttons = B.rebindPadButton(buttons, action, button);
    } else if (way === "clear") {
      step.action = pick(PADS);
      buttons = B.clearPadButton(buttons, step.action as B.PadAction);
    } else if (way === "pedal") {
      const [pedal, to] = [pick(B.PAD_PEDALS), source()];
      const done = B.rebindPadPedal(sources, buttons, pedal, to, steer);
      Object.assign(step, { pedal, to, refused: done.kind === "bound" ? null : done.kind === "pedal" ? done.pedal : "steerStick" });
      if (done.kind === "bound") [sources, buttons] = [done.pedalSources, done.padButtons];
    } else if (way === "set") {
      const set = pick(B.PAD_PEDAL_SET_IDS);
      step.set = set;
      sources = B.withPedalSet(sources, set, steer);
      buttons = B.freePedalButtons(buttons, sources);
    } else {
      steer = steer === "left" ? "right" : "left";
      sources = B.syncPedalsForSteerStick(sources, steer);
    }
    Object.assign(step, { changed: changes(before, buttons), sources, steer, layout: B.matchPadLayout(buttons, sources, steer), set2: B.matchPedalSet(sources, steer), clicks: B.pedalStickClicks(sources) });
    steps.push(structuredClone(step));
  }
  padRuns.push({ layout, start, steps });
}

const wheelRuns: unknown[] = [];
for (let r = 0; r < 20; r++) {
  let buttons = emptyWheelButtons();
  const steps: unknown[] = [];
  for (let i = 0; i < 60; i++) {
    const before = { ...buttons };
    const action = chance(0.3) ? pick(["neutral", "shiftUp", "shiftDown"] as const) : pick(PADS);
    const button = Math.floor(within(0, 6));
    const binding: ButtonBinding = chance(0.7) ? { padId: pick(["a", "b"]), button } : { padId: pick(["a", "b"]), button: -1, hat: { axis: 9, dir: pick(["up", "right", "down", "left"]) } };
    const done = captureWheelButton(buttons, action, binding);
    if (done.kind === "bound") buttons = done.buttons;
    steps.push({ action, binding, movedFrom: done.kind === "bound" ? done.movedFrom : "gear", changed: changes(before, buttons) });
  }
  wheelRuns.push(steps);
}

// A gamepad, now and then unplugged, or a wheel with it, its buttons and triggers pressed at random
const deviceRuns: unknown[] = [];
for (let r = 0; r < 40; r++) {
  const reader = new DeviceInputReader();
  let buttons = { ...B.PAD_LAYOUTS[pick(B.PAD_LAYOUT_IDS)].buttons };
  for (let i = 0; i < 4; i++) buttons = B.rebindPadButton(buttons, pick(PADS), pick([6, 7, Math.floor(within(0, 17))]));
  const steerStick = pick(B.PAD_STEER_STICKS);
  const sources = { throttle: source(), brake: source(), clutch: chance(0.5) ? source() : null };
  const wheelButtons = emptyWheelButtons();
  for (let i = 0; i < 12; i++) wheelButtons[pick(PADS)] = { padId: "wheel", button: Math.floor(within(0, 8)) };
  const deadzone = within(0, 0.3);
  const settings = {
    wheel: { ...DEFAULT_WHEEL_SETTINGS, steer: { padId: "wheel", axis: 0, center: 0, invert: false }, buttons: wheelButtons },
    padButtons: buttons,
    padTuning: { steerStick, pedalSources: sources, stickPedalDeadzone: deadzone },
  } as unknown as DeviceInputSettings;
  const down = Array.from({ length: 17 }, () => false);
  const onWheel = Array.from({ length: 8 }, () => false);
  let [axes, left, right, pad, wheel] = [[0, 0, 0, 0], 0, 0, true, false];
  const frames: unknown[] = [];
  for (let i = 0; i < 120; i++) {
    for (let b = 0; b < 17; b++) if (chance(0.05)) down[b] = !down[b];
    for (let b = 0; b < 8; b++) if (chance(0.06)) onWheel[b] = !onWheel[b];
    if (chance(0.4)) left = chance(0.3) ? 0 : chance(0.5) ? within(0.08, 0.3) : within(0, 1);
    if (chance(0.4)) right = chance(0.3) ? 0 : chance(0.5) ? within(0.08, 0.3) : within(0, 1);
    axes = axes.map((a) => (chance(0.3) ? (chance(0.2) ? 0 : within(-1, 1)) : a));
    if (chance(0.04)) pad = !pad;
    if (chance(0.03)) wheel = !wheel;
    const pads: PadLike[] = [];
    if (wheel) pads.push({ id: "wheel", mapping: "", axes: [0], buttons: onWheel.map((d) => ({ pressed: d, value: d ? 1 : 0 })) } as unknown as PadLike);
    if (pad) pads.push({ id: "pad", mapping: "standard", axes, buttons: down.map((d, b) => (b === 6 ? { pressed: left > 0, value: left } : b === 7 ? { pressed: right > 0, value: right } : { pressed: d, value: d ? 1 : 0 })) } as unknown as PadLike);
    const f = reader.read(pads, settings, 1 / 60);
    frames.push({
      pad: pad ? { axes, left, right, down: down.flatMap((d, b) => (d ? [b] : [])) } : null,
      wheel: wheel ? onWheel.flatMap((d, b) => (d ? [b] : [])) : null,
      held: [...(f.held ?? [])].sort(),
      pressed: [...f.pressed].sort(),
      pedals: wheel ? null : [f.throttle, f.brake, f.clutch],
    });
  }
  deviceRuns.push({ buttons, sources, deadzone, wheelButtons: Object.fromEntries(Object.entries(wheelButtons).map(([a, b]) => [a, b?.button ?? null])), frames });
}

// Keys going down and up under the drive, a menu and the seat's panel
const holdRuns: unknown[] = [];
for (let r = 0; r < 30; r++) {
  const keys = B.keyLayoutBindings(pick(B.KEY_LAYOUT_IDS));
  keys.clutch = [pick(["Enter", "KeyX", "AltLeft"])];
  const lookup = B.buildKeyLookup(keys);
  const codes = [...B.KEY_ACTIONS.filter((a) => ["throttle", "brake", "steerLeft", "steerRight", "shiftUp", "throttleHalf", "brakeHalf", "handbrake", "headlightFlash", "camera"].includes(a.id)).flatMap((a) => keys[a.id]), "Enter", "Space", "KeyR", "KeyX", "AltLeft", "MetaLeft", "Backspace", "ArrowUp"];
  const tracker = new PhysicalKeys();
  const steps: unknown[] = [];
  for (let i = 0; i < 80; i++) {
    const [way, code, owner] = [pick(["down", "down", "down", "repeat", "up", "up", chance(0.2) ? "clear" : "up"]), pick(codes), pick(["drive", "drive", "menu", "seatPanel"] as const satisfies readonly KeyOwner[])];
    const alt = chance(0.15);
    if (way === "clear") tracker.clear();
    else if (way === "up") tracker.keyUp(code);
    else tracker.keyDown({ code, repeat: way === "repeat", altKey: alt, metaKey: false }, owner);
    const held = heldActionsOf(tracker.restorable(lookup), lookup);
    steps.push({ way, code, owner, alt, held: [...held.actions, ...(held.gearUpHeld ? ["shiftUp"] : [])].sort() });
  }
  holdRuns.push({ keys, steps });
}

const looks = Array.from({ length: 2000 }, () => {
  const near = chance(0.3) ? 0.2 : 1;
  const [x, y] = [chance(0.1) ? 0 : within(-near, near), chance(0.1) ? 0 : within(-near, near)];
  const [range, invertY] = [chance(0.3) ? 1 : within(FREE_LOOK_RANGE_MIN - 0.2, FREE_LOOK_RANGE_MAX + 0.2), chance(0.3)];
  const to = stickToLook(x, y, { range, invertY }, { yawRad: 0, pitchRad: 0 });
  return [x, y, range, invertY, to.yawRad, to.pitchRad];
});

// A gamepad worked while the settings wait for a button, or for a pedal's place
const captureRuns: unknown[] = [];
for (let r = 0; r < 60; r++) {
  const down = Array.from({ length: 17 }, () => chance(0.1));
  let axes = [0, 0, 0, 0].map(() => (chance(0.3) ? within(-1, 1) : 0));
  let [left, right] = [0, chance(0.2) ? 1 : 0];
  const padNow = (): PadLike =>
    ({ id: "pad", mapping: "standard", axes: [...axes], buttons: down.map((d, b) => (b === 6 ? { pressed: left > 30 / 255, value: left } : b === 7 ? { pressed: right > 30 / 255, value: right } : { pressed: d, value: d ? 1 : 0 })) }) as unknown as PadLike;
  const rest = snapshotButtons([padNow()]);
  let before = rest;
  const frames: unknown[] = [];
  const frame = (now: PadLike) => ({ axes: now.axes, left, right, down: down.flatMap((d, b) => (d ? [b] : [])) });
  const first = frame(padNow());
  for (let i = 0; i < 60; i++) {
    for (let b = 0; b < 17; b++) if (chance(0.02)) down[b] = !down[b];
    if (chance(0.1)) left = chance(0.5) ? 0 : within(0, 1);
    if (chance(0.1)) right = chance(0.5) ? 0 : within(0, 1);
    axes = axes.map((a) => (chance(0.3) ? (chance(0.3) ? 0 : within(-1, 1)) : a));
    const now = padNow();
    frames.push({ ...frame(now), button: newlyPressedButton(before, [now])?.button ?? null, pedal: newlyPressedPadPedal(rest, before, [now]) });
    before = snapshotButtons([now]);
  }
  captureRuns.push({ first, frames });
}

const names = [...new Set([...CODES, "Numpad5", "NumpadEnter", "ShiftRight", "ControlRight", "AltRight", "CapsLock", "Comma", "BracketLeft", "BracketRight", "Minus", "Equal", "Backquote", "Insert", "IntlRo", "IntlYen", "Delete", "F1", ""])].map((c) => [c, B.keyLabel(c)]);

console.log(
  JSON.stringify({
    tool: "bindings-reference.ts",
    keyActions: KEYS,
    padActions: PADS,
    keyLayouts: B.KEY_LAYOUTS,
    padLayouts: Object.fromEntries(B.PAD_LAYOUT_IDS.map((id) => [id, { label: B.PAD_LAYOUTS[id].label, pedals: B.PAD_LAYOUTS[id].pedals, buttons: B.PAD_LAYOUTS[id].buttons }])),
    keyRuns,
    padRuns,
    wheelRuns,
    deviceRuns,
    holdRuns,
    looks,
    captureRuns,
    names,
  }),
);
