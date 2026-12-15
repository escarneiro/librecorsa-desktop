# Vendored code

| Folder | Version | Source | Licence | Used by |
| :-- | :-- | :-- | :-- | :-- |
| `doctest/` | 2.5.3 | https://github.com/doctest/doctest | MIT | Tests only, not part of the program |
| `v8-math/` | V8 14.6.202.34 | https://github.com/v8/v8, `src/base/` | BSD 3-Clause (`LICENSE`); the functions are adapted from Sun's fdlibm (`LICENSE.fdlibm`) | `core/jsmath` |

Files are unmodified, except `v8-math/stand-ins/`, which is ours: the few lines of other V8 headers that the maths needs. To update one, replace it from the release tag and change the version here.
