#pragma once

#include "net/steward/car_history.hpp"

#include <cstddef>
#include <map>
#include <set>

/// What race control looks at beside touches, without knowing the circuit (the web's `driving-standards.ts`).
/// Cars go by their numbers
namespace lcd::net {

/// Where in the lap the cars brake hard. Who does it where nobody else does takes the blame off a car that
/// runs into it, but is never punished: a missed braking point looks the same
class BrakeMap {
public:
    void note(std::size_t car, const CarMoment& moment);
    /// The car braked hard shortly before that, where others have come by and none of them did
    bool isUnexpected(std::size_t car, const CarHistory& history, double at) const;

private:
    /// By stretches of the lap
    std::map<int, std::set<std::size_t>> passed_;
    /// And when each first braked there (ms)
    std::map<int, std::map<std::size_t, double>> braked_;
};

/// The car in front has gone from side to side more than once before one close behind it, on a straight
bool weaves(const CarHistory& front, const CarHistory& behind, double at);

} // namespace lcd::net
