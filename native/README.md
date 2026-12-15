# librecorsa-desktop: native code

The native port, in development. [PLAN.md](PLAN.md) has the design, the steps and what is done.

## Building

Needs CMake 3.25 or newer, Ninja and a C++20 compiler. From this folder:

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
