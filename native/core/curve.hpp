#pragma once

#include <vector>

namespace lcd {

struct CurvePoint {
    double x = 0.0;
    double y = 0.0;
};
using CurvePoints = std::vector<CurvePoint>;

/// A table of points with straight lines between them, level beyond its ends (the web's `Lut`)
class Curve {
public:
    /// At least one point, in any order
    explicit Curve(CurvePoints points);

    double at(double x) const;
    double highest() const;

private:
    CurvePoints points_;
    /// Of the line from each point to the next
    std::vector<double> slopes_;
};

} // namespace lcd
