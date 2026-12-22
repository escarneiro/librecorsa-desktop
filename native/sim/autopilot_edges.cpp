#include "sim/autopilot_edges.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"

#include <cmath>
#include <limits>
#include <optional>

namespace lcd {

namespace {

/// A step this tall over one probe across the road ends it (m)
constexpr double kStepUp = 0.08;
/// Between the fine probes across the road (m)
constexpr double kFine = 0.1;
/// Kept between the road used and a lip past it (m)
constexpr double kApron = 0.6;
/// Farthest past the circuit's width that a kerb is looked for (m)
constexpr double kKerbReach = 3.0;
/// Between the pieces of the lap (m)
constexpr double kPiece = 5.0;
/// Between the coarse probes across the road, and along a kerb (m)
constexpr double kCoarse = 0.5;
constexpr double kKerbStep = 0.4;
/// Probes start this far over the centreline's height (m)
constexpr double kAbove = 1.5;

bool roadOrKerb(Surface surface) {
    return surface == Surface::Kerb || surface == Surface::Road;
}

} // namespace

std::size_t AutopilotEdges::at(double s, double length) const {
    const std::size_t n = left.size();
    return static_cast<std::size_t>(js::round((wrap(s, length) / length) * static_cast<double>(n))) % n;
}

AutopilotEdges autopilotEdges(const Track& track, Ground& ground) {
    const double length = track.length();
    const auto n = static_cast<std::size_t>(std::ceil(length / kPiece));
    const auto count = static_cast<double>(n);
    std::vector<float> inside[2] = {std::vector<float>(n), std::vector<float>(n)};
    std::vector<float> kerbs[2] = {std::vector<float>(n), std::vector<float>(n)};
    GroundHit hit;
    for (std::size_t i = 0; i < n; i++) {
        const TrackSample sample = track.sampleAt((static_cast<double>(i) * length) / count);
        const double half = sample.width / 2.0;
        const Vector3& b = sample.binormal;
        for (const int side : {-1, 1}) {
            const auto height = [&](double lateral) -> std::optional<double> {
                if (ground.at({sample.position.x + b.x * lateral, sample.position.z + b.z * lateral},
                              sample.position.y + b.y * lateral + kAbove, hit))
                    return hit.height;
                return std::nullopt;
            };
            double usable = half;
            const double limit = half + kApron + 1e-6;
            std::optional<double> before = height(0.0);
            double beforeAt = 0.0;
            // Coarse across the road, finer only where a step or a hole shows
            for (double lateral = kCoarse; before && lateral <= limit + kCoarse; lateral += kCoarse) {
                const double probe = js::min(lateral, limit);
                const double step = probe - beforeAt;
                if (step <= 1e-6)
                    break;
                const std::optional<double> h = height(side * probe);
                const bool flagged = !h || *h - *before - b.y * side * step > kStepUp;
                if (flagged) {
                    double fineBefore = *before;
                    bool stopped = false;
                    for (double fine = beforeAt + kFine; fine <= probe + 1e-6; fine += kFine) {
                        const std::optional<double> fh = height(side * fine);
                        if (!fh ? fine <= half : *fh - fineBefore - b.y * side * kFine > kStepUp) {
                            usable = js::min(half, fine - kFine - (!fh ? 0.0 : kApron));
                            stopped = true;
                            break;
                        }
                        if (!fh) {
                            stopped = true;
                            break;
                        }
                        fineBefore = *fh;
                    }
                    if (stopped)
                        break;
                }
                before = h;
                beforeAt = probe;
            }
            const std::size_t k = side < 0 ? 0 : 1;
            inside[k][i] = static_cast<float>(js::min(1.0, half - usable));

            // How far a flat kerb runs on past the width with no lip on the way. Asphalt past the width counts
            // for nothing of itself (on a street circuit it runs on to the barriers).
            double out = 0.0;
            std::optional<double> last = usable >= half ? height(side * half) : std::nullopt;
            double lastAt = 0.0;
            for (double d = kKerbStep; last && d <= kKerbReach + kKerbStep; d += kKerbStep) {
                const double probe = js::min(d, kKerbReach);
                const double step = probe - lastAt;
                if (step <= 1e-6)
                    break;
                const std::optional<double> h = height(side * (half + probe));
                const Surface probed = hit.surface;
                const bool flat = h && roadOrKerb(probed) && *h - *last - b.y * side * step <= kStepUp;
                if (!flat) {
                    double fineLast = *last;
                    bool stopped = false;
                    for (double fine = lastAt + kFine; fine <= probe + 1e-6; fine += kFine) {
                        const std::optional<double> fh = height(side * (half + fine));
                        if (!fh || !roadOrKerb(hit.surface) || *fh - fineLast - b.y * side * kFine > kStepUp) {
                            stopped = true;
                            break;
                        }
                        if (hit.surface == Surface::Kerb)
                            out = fine;
                        fineLast = *fh;
                    }
                    if (stopped)
                        break;
                }
                if (probed == Surface::Kerb)
                    out = probe;
                last = h;
                lastAt = probe;
            }
            kerbs[k][i] = static_cast<float>(out);
        }
    }

    const double piece = length / count;
    const auto hold = static_cast<int>(js::round(10.0 / piece));
    // A kerb past the width counts where it runs on for 5 m either way: not its ends, nor a gap between two
    const auto holdKerb = static_cast<int>(js::max(1.0, js::round(5.0 / piece)));
    AutopilotEdges out;
    for (auto* list : {&out.left, &out.right, &out.leftKerb, &out.rightKerb})
        list->resize(n);
    for (std::size_t i = 0; i < n; i++) {
        double left = 0.0;
        double right = 0.0;
        for (int k = -hold; k <= hold; k++) {
            const std::size_t j = around(i, k, n);
            left = js::max(left, static_cast<double>(inside[0][j]));
            right = js::max(right, static_cast<double>(inside[1][j]));
        }
        double leftKerb = std::numeric_limits<double>::infinity();
        double rightKerb = std::numeric_limits<double>::infinity();
        for (int k = -holdKerb; k <= holdKerb; k++) {
            const std::size_t j = around(i, k, n);
            leftKerb = js::min(leftKerb, static_cast<double>(kerbs[0][j]));
            rightKerb = js::min(rightKerb, static_cast<double>(kerbs[1][j]));
        }
        const double half = track.sampleAt((static_cast<double>(i) * length) / count).width / 2.0;
        out.left[i] = static_cast<float>(half - left);
        out.right[i] = static_cast<float>(half - right);
        // A lip anywhere near: none of the surface past it
        out.leftKerb[i] = static_cast<float>(left > 0.0 ? 0.0 : leftKerb);
        out.rightKerb[i] = static_cast<float>(right > 0.0 ? 0.0 : rightKerb);
    }
    return out;
}

} // namespace lcd
