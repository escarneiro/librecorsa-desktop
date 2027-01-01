#pragma once

#include "sim/race_incidents.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace lcd::net {

/// The yellow flag for cars in trouble ahead of this player, in a race between people: each computer judges
/// what it sees itself, and nobody is punished (the web's `mp-flags.ts`)
class RoadYellow {
public:
    struct Car {
        std::string peer;
        /// Along the lap, and from the road's middle (m)
        double s = 0.0;
        double lateral = 0.0;
        double halfWidth = 0.0;
        /// m/s; along the road below 0 the wrong way
        double speed = 0.0;
        double along = 0.0;
        /// It calls itself a danger
        bool hazard = false;
        /// Not at the flag yet
        bool racing = true;
        /// In the race (m)
        double distance = 0.0;
        /// Its own racing speed there, as far as known (m/s)
        std::optional<double> own{};
    };
    struct Moment {
        /// Of the race (s)
        double now = 0.0;
        // This player's, along the lap, and that (m)
        double s = 0.0;
        double lap = 0.0;
        bool racing = false;
        /// Where the first on the grid stands past the line (m)
        double first = 0.0;
    };
    void update(double seconds, const Moment& moment, std::span<const Car> cars);
    bool shown() const { return shown_; }
    /// The newest first
    std::vector<RaceCall> told(double now) const;

private:
    struct Watched {
        double trouble = 0.0;
        double clear = 0.0;
        bool on = false;
        RaceCall::Ahead why = RaceCall::Ahead::None;
        std::optional<double> s;
        bool seen = false;
    };
    void say(double now, RaceCall call);

    std::map<std::string, Watched> cars_;
    bool shown_ = false;
    double held_ = 0.0;
    std::vector<RaceCall> said_;
    std::uint64_t count_ = 0;
};

} // namespace lcd::net
