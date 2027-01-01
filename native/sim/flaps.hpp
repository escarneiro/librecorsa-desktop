#pragma once

#include "sim/car_data.hpp"
#include "sim/track_data.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <vector>

/// The wings' flaps that a driver opens on the straights (DRS), and where (the web's `updateDrs` and
/// `straight-mode-zones.ts`). Places are shares of the lap.
namespace lcd {

/// From `start` on to `end`, over the line when that is the smaller one
struct LapWindow {
    double start = 0.0;
    double end = 0.0;
    bool operator==(const LapWindow&) const = default;
};
bool isInside(const LapWindow& window, double at);
/// Overlapping or touching ones joined, in the lap's order
std::vector<LapWindow> joined(std::span<const LapWindow> windows);
/// The one around that place, or the nearest that begins within `reach` ahead (m)
std::optional<LapWindow> windowFor(double at, std::span<const LapWindow> windows, double lapLength,
                                   double reach);

/// Where a 2026 car is told of each of those: a little before it, or as it leaves the one before
std::vector<double> toldOfStraights(std::span<const LapWindow> windows, double lapLength);

/// A place passed on the way from one to another, forwards. Further than a twentieth of the lap is no driving
bool passed(double from, double to, double place);

/// Whether the flaps may open on a road this wet, from 0 to 1
bool dryForFlaps(double wetness);

/// What a car's flaps need to know of its circuit and its race
struct FlapRules {
    std::vector<DrsZone> zones;
    /// Of the lap (m)
    double lapLength = 0.0;
    /// Race control's word as the car passes a zone's detection point. Missing: always
    std::function<bool(const DrsZone&)> earned;
    /// Race control keeps them shut
    bool barred = false;
    /// For `FlapData::onStraights`: race control's word on the road's grip. Only the front ones open then,
    /// and later
    bool lowGrip = false;

    /// @param straights where they open too, with `FlapData::onStraights`
    void setZones(std::span<const DrsZone> all, std::span<const LapWindow> straights = {});
    std::span<const LapWindow> straights() const { return straights_; }
    const std::vector<LapWindow>& windows() const { return windows_; }

private:
    std::vector<LapWindow> windows_;
    std::vector<LapWindow> straights_;
};

/// Of one car, at one moment
struct Flaps {
    /// How far, from 0 to 1
    double open = 0.0;
    /// They are on their way there
    bool opening = false;
    /// In a zone, and: they may open there now, but for the pedals
    bool inZone = false;
    bool available = false;
    /// The driver's press, until they have opened or can't
    bool asked = false;
    /// A press that came too early, kept for the stretch it was for
    struct Kept {
        LapWindow window;
        bool reached = false;
        double waited = 0.0;
        bool operator==(const Kept&) const = default;
    };
    std::optional<Kept> kept = std::nullopt;
    /// Zones that the car has earned, a bit for each
    std::uint64_t earned = 0;
    /// That it was last in
    std::optional<std::size_t> zone = std::nullopt;

    /// Opens them, or shuts them again
    void press();
    /// @param from, to where the car was and is now; not a number when nobody knows
    /// @param located somebody looks where it is: otherwise they open everywhere
    void move(const FlapData& data, const FlapRules& rules, double from, double to, bool located,
              double throttle, double brake, double wetness, double seconds);
};

} // namespace lcd
