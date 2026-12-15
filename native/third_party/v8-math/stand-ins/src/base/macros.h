// Ours, not V8's: stands in for the V8 header of this name, with what the maths needs of it
#pragma once

#include <bit>
#include <cstdint>
#include <limits>

#define V8_INLINE inline
#define V8_WARN_UNUSED_RESULT

namespace v8::base {
using std::bit_cast;
}
