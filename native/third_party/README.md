# Vendored code

| Folder | Version | Source | Licence | Used by |
| :-- | :-- | :-- | :-- | :-- |
| `doctest/` | 2.5.3 | https://github.com/doctest/doctest | MIT | Tests only, not part of the program |
| `basisu/` | 1.50.0.2 | https://github.com/BinomialLLC/basis_universal, `transcoder/` | Apache 2.0 (`LICENSE`) | `content/ktx2`. The version whose WebAssembly build Three.js 0.187.0 ships; only the tables of the formats we use |
| `core-math/` | commit 441f0ee7 (2026-12-22) | https://gitlab.inria.fr/core-math/core-math, `src/binary64/` | MIT (`LICENSE`) | `core/exact_math`: the correctly rounded functions of physics V4 (milestone 14), twelve of them |
| `v8-math/` | V8 14.6.202.34 | https://github.com/v8/v8, `src/base/` | BSD 3-Clause (`LICENSE`); the functions are adapted from Sun's fdlibm (`LICENSE.fdlibm`) | `core/jsmath` |

Shaders in `render/shaders/` are ours, but hold formulas and one table ported from others:

| Files | From | Licence |
| :-- | :-- | :-- |
| `model.frag`, `sky.glsl`, `filter_cube.comp`, `reflection_table.comp` | Three.js 0.187.0 (https://github.com/mrdoob/three.js): MeshPhysicalMaterial, Sky, PMREMGenerator, DFGLUTData | MIT, Copyright (c) 2010-2026 three.js authors |
| `tone_map.frag` | Polyphony Digital's reference code, through `src/lib/render/gt7-curve.ts` | MIT; notice in `CREDITS.md` |

Code in `audio/` is ours, but ported line by line from Chromium, so that the web version's car sounds as it does in
Chrome:

| Files | From | Licence |
| :-- | :-- | :-- |
| `audio/param.cpp`, `nodes.cpp`, `sound_graph.cpp`, `compressor.cpp` | Chromium 157.0.8103.38 (https://chromium.googlesource.com/chromium/src), `third_party/blink/renderer/modules/webaudio/` and `platform/audio/`: the AudioParam time line, biquad, oscillator, buffer source, gain and dynamics compressor | BSD 3-Clause, The Chromium Authors and Google Inc.; the notices are in `audio/LICENSE.chromium` and at the top of `compressor.cpp` |

The vendored folders' files are unmodified, except `v8-math/stand-ins/`, which is ours: the few lines of other V8 headers that the maths needs, and `basisu/zstd/zstd.h`, ours too: it takes the system's Zstandard. To update one, replace it from the release tag and change the version here.
