#pragma once

#include "v4/car_config.hpp"

#include <vector>

/// A piecewise-linear table (lc-sim's `lut.rs`, the TS `Lut`): points sorted stably by x, held at the ends,
/// linear between, the segment found by halving
namespace lcd::v4 {

class Lut {
public:
    Lut() = default;
    /// At least one point, none with a NaN x (throws otherwise)
    explicit Lut(const LutPoints& points);

    double evaluate(double x) const;
    double minX() const { return xs_.front(); }
    double maxX() const { return xs_.back(); }
    /// Folded with `Math.max` from −∞
    double maxY() const;
    std::size_t size() const { return xs_.size(); }
    const std::vector<double>& xs() const { return xs_; }
    const std::vector<double>& ys() const { return ys_; }
    bool operator==(const Lut&) const = default;

private:
    std::vector<double> xs_;
    std::vector<double> ys_;
    std::vector<double> slopes_;
};

} // namespace lcd::v4
