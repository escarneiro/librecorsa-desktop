#pragma once

#include "core/vector3.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace lcd {

/// Something that may stand between a camera and what it looks at
struct SightTriangle {
    /// x, y and z of each corner, in the world
    std::array<float, 9> corners;
    /// Seen from behind too. Otherwise a look from there passes it, as it isn't drawn.
    bool twoSided = false;
};

/// Whether anything is in the way between two places of a circuit, without asking all of its triangles: they
/// are filed in a level grid, and a look asks only those of the cells it crosses (the web's
/// segment-occluder.ts)
class SightLines {
public:
    explicit SightLines(std::vector<SightTriangle> triangles);

    /// @param direction of length 1
    /// @param far how far to look (m)
    bool blocked(const Vector3& from, const Vector3& direction, double far) const;

    struct Hit {
        double distance;
        /// Of its front side
        Vector3 normal;
        /// Met from behind, where it isn't drawn
        bool unseen;
    };
    /// The nearest triangle there, from whichever side
    std::optional<Hit> nearest(const Vector3& from, const Vector3& direction, double far) const;

private:
    template <typename Visit>
    void walk(const Vector3& from, const Vector3& direction, double far, Visit&& visit) const;

    std::vector<SightTriangle> triangles_;
    double lowX_ = 0.0;
    double lowZ_ = 0.0;
    std::int64_t columns_ = 0;
    std::int64_t rows_ = 0;
    /// Cell c has items_[starts_[c]] up to items_[starts_[c + 1]]
    std::vector<std::uint32_t> starts_;
    std::vector<std::uint32_t> items_;
};

} // namespace lcd
