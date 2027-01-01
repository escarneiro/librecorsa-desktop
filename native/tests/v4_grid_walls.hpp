#pragma once

// The reference's barriers in the 4 m grid upstream's LCTW carries them in, answering `near` as its
// `TrackWallQuery` does (the world's tests and the computer's plans)
#include "tests/v4_reference.hpp"
#include "v4/car_state.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <vector>

namespace lcd::v4test {

/// The reference's barriers, in its 4 m grid: `near` as upstream's `TrackWallQuery` answers
class GridWalls final : public v4::WallQuery {
public:
    explicit GridWalls(const Json& w)
        : minX_(w["minX"].get<double>()), minZ_(w["minZ"].get<double>()), nx_(w["nx"].get<std::uint32_t>()),
          nz_(w["nz"].get<std::uint32_t>()) {
        for (const Json& x : w["segments"])
            segments_.push_back(x.get<float>());
        for (const Json& x : w["cellStart"])
            cellStart_.push_back(x.get<std::uint32_t>());
        for (const Json& x : w["cellSegs"])
            cellSegs_.push_back(x.get<std::uint32_t>());
    }
    std::span<const float> segments() const override { return segments_; }
    std::size_t near(double x, double z, double radius, std::span<int> out) const override {
        if (segments_.empty())
            return 0;
        const double r2 = radius * radius;
        const auto cell = [](double v, double lo, std::uint32_t n) {
            return std::min(static_cast<double>(n) - 1.0, std::max(0.0, std::floor((v - lo) / 4.0)));
        };
        const double cx0 = cell(x - radius, minX_, nx_);
        const double cx1 = cell(x + radius, minX_, nx_);
        const double cz0 = cell(z - radius, minZ_, nz_);
        const double cz1 = cell(z + radius, minZ_, nz_);
        if (std::isnan(cx0) || std::isnan(cx1) || std::isnan(cz0) || std::isnan(cz1))
            return 0;
        std::size_t count = 0;
        for (auto cz = static_cast<std::size_t>(cz0); cz <= static_cast<std::size_t>(cz1); cz++) {
            for (auto cx = static_cast<std::size_t>(cx0); cx <= static_cast<std::size_t>(cx1); cx++) {
                const std::size_t c = cz * nx_ + cx;
                for (std::size_t k = cellStart_[c]; k < cellStart_[c + 1]; k++) {
                    const std::size_t i = cellSegs_[k];
                    const std::size_t o = i * 6;
                    const double ax = segments_[o];
                    const double az = segments_[o + 1];
                    const double dx = static_cast<double>(segments_[o + 2]) - ax;
                    const double dz = static_cast<double>(segments_[o + 3]) - az;
                    const double len2 = dx * dx + dz * dz;
                    const double t =
                        len2 > 0.0 ? std::min(1.0, std::max(0.0, ((x - ax) * dx + (z - az) * dz) / len2))
                                   : 0.0;
                    const double ex = ax + t * dx - x;
                    const double ez = az + t * dz - z;
                    if (ex * ex + ez * ez > r2)
                        continue;
                    const int id = static_cast<int>(i);
                    if (std::find(out.begin(), out.begin() + static_cast<std::ptrdiff_t>(count), id) !=
                        out.begin() + static_cast<std::ptrdiff_t>(count))
                        continue;
                    if (count >= out.size())
                        return count;
                    out[count++] = id;
                }
            }
        }
        return count;
    }

private:
    std::vector<float> segments_;
    double minX_;
    double minZ_;
    std::uint32_t nx_;
    std::uint32_t nz_;
    std::vector<std::uint32_t> cellStart_;
    std::vector<std::uint32_t> cellSegs_;
};

} // namespace lcd::v4test
