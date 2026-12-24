#pragma once

#include <array>
#include <optional>

namespace lcd {

/// Facing a low sun an eye stops down: the picture gets darker and less of it glows (the web's sun-glare.ts)
class SunGlare {
public:
    /// From the camera and to the sun, both a metre long
    using Direction = std::array<double, 3>;

    /// How much the sun dazzles in the end, 0 to 1
    /// @param elevationDeg the sun's height
    /// @param cloud, rain 0 to 1
    static double dazzling(const Direction& view, const Direction& toSun, double elevationDeg, double cloud,
                           double rain);

    /// @param dazzling where the eye is getting used to
    void advance(double seconds, double dazzling);

    /// 0 to 1
    double now() const { return now_.value_or(0.0); }
    /// The exposure is multiplied by this
    double exposure() const;
    /// Light has to be this bright to glow
    double glowsFrom() const;

private:
    /// None before the first frame, which starts used to what it sees
    std::optional<double> now_;
};

} // namespace lcd
