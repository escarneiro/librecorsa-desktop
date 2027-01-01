#pragma once

#include "net/car_packet.hpp"

#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace lcd::net {

/// One car at one moment of the race, as it said itself
struct CarMoment {
    /// On the host's clock (ms)
    double at = 0.0;
    // Over the ground (m), (m/s)
    double x = 0.0;
    double z = 0.0;
    double vx = 0.0;
    double vz = 0.0;
    /// Where its nose points, 0 along +z (rad), and how fast that turns (rad/s)
    double heading = 0.0;
    double turning = 0.0;
    double speed = 0.0;
    double brake = 0.0;
    double throttle = 0.0;
    /// Along the lap (m)
    double along = 0.0;
    /// In the race (m); none before it has said so
    std::optional<double> distance;
    bool inPits = false;
    bool offTrack = false;
    /// A danger to the others, by its own judgement
    bool hazard = false;
};

/// The last seconds of a car, on the host's clock: each packet carries its sender's time, and the quickest
/// way that one took lately is the difference between the two clocks (the web's `car-history.ts`)
class CarHistory {
public:
    /// @param arrival when it came (ms)
    /// @returns nothing for one that is older than the last
    const CarMoment* take(const CarPacket& packet, double arrival, std::string_view race);

    /// How late its packets come on average (ms): so uncertain is where it was
    double lateness() const { return late_; }
    const CarMoment* latest() const { return moments_.empty() ? nullptr : &moments_.back(); }
    std::span<const CarMoment> between(double from, double to) const;
    /// Between the two moments around it, neither farther away than that (ms)
    std::optional<CarMoment> at(double when, double farthest) const;

private:
    std::vector<CarMoment> moments_;
    std::optional<double> quickest_;
    double quickestAt_ = 0.0;
    double late_ = 0.0;
    int count_ = 0;
};

} // namespace lcd::net
