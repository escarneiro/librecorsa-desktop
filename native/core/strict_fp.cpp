#include "core/strict_fp.hpp"

#include <cfloat>
#include <limits>

#if defined(__FAST_MATH__) || defined(_M_FP_FAST)
#error "Fast math changes physics results: build without -ffast-math or /fp:fast"
#endif

static_assert(std::numeric_limits<double>::is_iec559 && sizeof(double) == 8);
static_assert(FLT_EVAL_METHOD == 0, "Doubles are computed in a wider type here (x87?)");

namespace lcd {

const char* strictFpProblem() {
    // (1 + e)^2 = 1 + 2e + e^2, and e^2 is too small to fit beside the 1: rounding twice loses it, a fused
    // multiply-add keeps it. Volatile, so the sums run on the CPU rather than in the compiler.
    volatile double onePlus = 1.0 + DBL_EPSILON;
    volatile double rounded = 1.0 + 2.0 * DBL_EPSILON;
    const double a = onePlus;
    const double c = rounded;
    if (a * a - c != 0.0)
        return "multiply and add are fused into one rounding";

    volatile double smallest = DBL_MIN;
    if (smallest / 2.0 == 0.0)
        return "denormal numbers are flushed to zero";

    return nullptr;
}

} // namespace lcd
