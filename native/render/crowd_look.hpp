#pragma once

#include "content/crowd.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace lcd {

/// How many of a circuit's people are drawn (`TIERS` in the web's crowds.ts)
enum class CrowdDetail { None, Medium, High };

/// A person as crowd.vert takes them
struct SeenSpectator {
    /// Their feet, and how they are turned
    std::array<float, 4> stands;
    /// Seed, kind, size, flashes
    std::array<float, 4> look;
    /// The shirt's colour, and the trousers
    std::array<float, 4> dress;
};

/// A corner of the figure they all are
struct FigureCorner {
    std::array<float, 3> at;
    std::array<float, 3> normal;
    /// Which part of the body it is on, and what that wears
    std::array<float, 2> rig;
};
struct Figure {
    std::vector<FigureCorner> corners;
    std::vector<std::uint16_t> indices;
};
/// The web's `buildFigureGeometry`: twelve boxes without their bottoms, and a flash
Figure crowdFigure();

/// Whom of a circuit's people a frame shows: those around the camera, looked for a few times a second
class CrowdPick {
public:
    /// At most
    static constexpr std::size_t kMost = 9000;

    explicit CrowdPick(const Crowd& crowd);

    /// @param milliseconds a clock's
    /// @param forward where the camera looks, one long
    /// @param flashes whether it is night enough for them
    /// @returns whether they were looked for again
    bool update(double milliseconds, const Vector3& eye, const Vector3& forward, CrowdDetail detail,
                bool flashes);
    std::span<const SeenSpectator> seen() const { return seen_; }
    /// There may be any at all
    bool empty() const { return people_.empty(); }
    std::size_t size() const { return people_.size(); }

private:
    struct Last {
        double at = 0.0;
        Vector3 eye;
        Vector3 forward;
        CrowdDetail detail = CrowdDetail::None;
        bool flashes = false;
    };
    void pick(const Last& now);

    std::vector<SeenSpectator> people_;
    std::vector<float> keep_;
    std::optional<Last> last_;
    std::vector<SeenSpectator> seen_;
};

} // namespace lcd
