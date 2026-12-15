# librecorsa-desktop: native code

The native port, in development. [PLAN.md](PLAN.md) has the design, the steps and what is done.

## Building

Needs CMake 3.25 or newer, Ninja, a C++20 compiler, Qt 6.5 or newer and the Vulkan headers and loader. Without Qt and
Vulkan, configure with `-DLCD_BUILD_APP=OFF`: that leaves the parts that need neither, and their tests. From this folder:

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

It needs a graphics card with Vulkan 1.3, and shows an empty dark blue window for now.

`--validate` checks our use of Vulkan while it runs, and `--self-test` does so while it resizes, closes and reopens the
window, then says PASS or FAIL. Both need the Khronos validation layer. After a change to `render/` or `app/`, run the
self-test on each window system there is:

```sh
QT_QPA_PLATFORM=wayland build/gcc/app/librecorsa-desktop --self-test
QT_QPA_PLATFORM=xcb build/gcc/app/librecorsa-desktop --self-test
```

Under `asan` it ends with a report of some 300 leaked bytes in an "unknown module". Those are from system libraries that
were unloaded before the check, not from our code.
