#pragma once

#include "sim/car_data.hpp"
#include "sim/pit_stop.hpp"

#include <array>
#include <cstddef>
#include <optional>

/// The player's plans for a stop, and what each press on the in-car menu's Pit tab does to its orders (the web's
/// `mfd-tabs.ts`)
namespace lcd {

/// Which tyres the crew fits, and whether it repairs: picked at once
struct PitPlan {
    CompoundSlot compound = CompoundSlot::Hard;
    bool repair = true;

    bool operator==(const PitPlan&) const = default;
};
inline constexpr std::size_t kPitPlans = 3;
using PitPlans = std::array<PitPlan, kPitPlans>;
/// Hard, medium and intermediate, each with repairs
inline constexpr PitPlans kUsualPitPlans{PitPlan{CompoundSlot::Hard}, PitPlan{CompoundSlot::Medium},
                                         PitPlan{CompoundSlot::Intermediate}};

/// The first of them that the orders are, or none: the player's own
std::optional<std::size_t> matchingPlan(const PitPlans& plans, const PitOrders& orders);

/// The Pit tab's rows, top to bottom
enum class PitRow { Plan, Box, Tyres, Repair };
inline constexpr int kPitRows = 4;

/// One step left (-1) or right (+1) on a row. Changing the tyres or the repair of a picked plan changes the plan too.
/// @returns whether anything changed
bool pitStep(PitRow row, int way, PitOrders& orders, PitPlans& plans);

} // namespace lcd
