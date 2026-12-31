#pragma once

#include "net/messages.hpp"

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lcd::net {

/// Best clean laps by driver (ms)
using BestLaps = std::map<std::string, std::optional<double>, std::less<>>;

/// The quickest first, then those without a lap as they came
std::vector<QualifyingTime> classified(const std::vector<std::string>& peers, const BestLaps& laps);

/// Who starts where. After qualifying by the laps, whatever the order asked for; without it the order counts,
/// by laps where there are any, else as they came
/// @param chance from 0 up to 1, for a grid drawn at random
std::vector<std::string> raceGrid(const std::vector<std::string>& peers, GridOrder order,
                                  const std::optional<BestLaps>& laps, bool afterQualifying,
                                  const std::function<double()>& chance);

/// How a class starts in a room: the GTs, prototypes and stock cars rolling, as their series do
StartKind startOfClass(std::string_view carClass);
/// Of a car model; empty for an unknown one
std::string_view classOfVehicle(std::string_view vehicle);

/// What a room lets in
struct CarRule {
    std::string carClass = "any";
    std::optional<std::string> vehicle;

    bool restricts() const { return vehicle.has_value() || carClass != "any"; }
    /// @param unsaid what to say of a car that isn't told
    bool allows(const std::optional<std::string>& car, bool unsaid = false) const;
};

} // namespace lcd::net
