#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <vector>

/// A car's windscreen wipers: when they run (the web's `stepWindscreenWipers`, rain-fx.ts) and what their
/// blades cross (windscreen-water.ts)
namespace lcd {

/// The driver's switch, which the rain turns
class WiperSwitch {
public:
    /// @param rain, spray how much falls, and how much is thrown up by cars ahead: 0 to 1
    void advance(double seconds, double rain, double spray);
    bool on() const { return mode_ != Mode::Off; }
    /// Of a stroke out and back: 0 parked, up to 1
    double phase() const { return phase_; }

private:
    enum class Mode { Off, Resting, Slow, Fast };
    Mode mode_ = Mode::Off;
    double phase_ = 0.0;
    /// Left to rest between two strokes
    double restSeconds_ = 0.0;
};

/// One blade, in the windscreen's plane: across it from the car's right and up from its foot
struct WiperBlade {
    /// What it turns about, as shares of the windscreen's width and height
    std::array<double, 2> pivot{};
    /// How far from there it begins and ends, as shares of the height
    double inner = 0.0;
    double outer = 0.0;
    /// How far its line goes by to the left of the pivot, looking along it: also as a share of the height
    double beside = 0.0;
    /// Where it parks, and from there to its far end. 0 points to the car's left, 90 up.
    double parkDeg = 0.0;
    double sweepDeg = 0.0;
    /// How far along that it is, at phases that are evenly apart from 0 to 1. Below 0 is on the other side of
    /// where it parks. None for one that a crank swings evenly, there and back.
    std::vector<double> swing{};

    double degreesAt(double phase) const;
    /// Where it last turned round, or parked
    double strokeFrom(double phase) const;
    /// The phases at which it turns round, in order
    std::vector<double> turns() const;
    /// Its way in a whole stroke (degrees)
    double travel() const;
};

/// Those of a car whose model doesn't tell: a road car's two, or a racing car's one. None for an open car.
/// @param carClass "gt3", "road" and so on
/// @param driverOnLeft they park towards the passenger
std::vector<WiperBlade> usualWipers(const std::string& carClass, bool driverOnLeft);

/// What a blade crossed, in metres on the glass
struct BladeArc {
    std::array<double, 2> pivot{};
    double inner = 0.0;
    double outer = 0.0;
    double beside = 0.0;
    double fromDeg = 0.0;
    double toDeg = 0.0;
};
/// How far the blade's line there is turned from the blade itself, seen from its pivot (rad)
double turnedAside(double beside, double distance);
/// Of all blades at once
using WiperSweep = std::vector<BladeArc>;

/// What the blades crossed from one phase to a later one, over the end of a stroke if that is less: a sweep
/// for each way they went
std::vector<WiperSweep> sweepsBetween(const std::vector<WiperBlade>& blades, double from, double to,
                                      double width, double height);

} // namespace lcd
