# librecorsa-desktop: native code

The native port, in development. [PLAN.md](PLAN.md) has the design, the steps and what is done.

## Building

Needs CMake 3.25 or newer, Ninja, a C++20 compiler, Qt 6.5 or newer (with Qt Quick and its Controls), SDL 3,
the Vulkan headers and loader, and `glslangValidator`. Without Qt, SDL and Vulkan, configure with `-DLCD_BUILD_APP=OFF`: that leaves the
parts that need neither, and their tests. From this folder:

```sh
cmake --workflow --preset default   # configure, build and test
```

| Preset | What it is for |
| :-- | :-- |
| `default` | The system's own compiler, on any platform |
| `gcc`, `clang` | That compiler, with warnings as errors |
| `asan` | Memory errors and undefined behaviour (Clang) |
| `tsan` | Data races between threads (Clang) |

Each builds in `build/<preset>/`. Run `gcc`, `clang` and `asan` before committing.

## Running

```sh
build/default/app/librecorsa-desktop
```

It needs a graphics card with Vulkan 1.3, and shows two triangles under a small panel for now. The panel has live bars
for each controller plugged in: wheels (so far the Logitech G29), gamepads, where the left stick steers and the right
one is the throttle (up) and the brake (down), and the plain axes of anything else. "Play tone" plays a quiet test tone
and counts gaps in the sound; `--tone` starts with it on. "Test force feedback" makes a wheel pull gently right, then
left, after three seconds; any key or click stops it. `--timings` prints the frame rate and how long the graphics card
takes for a frame, every second.

`--validate` checks our use of Vulkan while it runs, and `--self-test` does so while it uses the panel and resizes, closes
and reopens the window, then says PASS or FAIL. Both need the Khronos validation layer. After a change to `render/` or `app/`, run the
self-test on each window system there is:

```sh
QT_QPA_PLATFORM=wayland build/gcc/app/librecorsa-desktop --self-test
QT_QPA_PLATFORM=xcb build/gcc/app/librecorsa-desktop --self-test
```

Under `asan` it ends with a report of some hundred leaked bytes, allocated by OpenSSL, Qt and libraries that were
unloaded before the check. Look for `lcd::` in it: that would be ours.
