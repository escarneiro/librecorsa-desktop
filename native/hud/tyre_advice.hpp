#pragma once

#include "sim/car_data.hpp"
#include "sim/tyre_calls.hpp"

#include <optional>

/// When the HUD calls for other tyres: once the water on the racing line has asked for them for some seconds
/// (the web's `stepTyreCall`, player-tyre-call.ts). Gone at once with other tyres on the car.
namespace lcd::hud {

/// The kind of tyre that the road asks for, if the car isn't on it. Every car here has all of them
/// @param lineWater mm
std::optional<TyreKind> tyresAskedFor(double lineWater, TyreKind on);

class TyreAdvice {
public:
    /// @return what to say now
    std::optional<TyreKind> update(double lineWater, CompoundSlot on, double nowMs);

private:
    std::optional<CompoundSlot> on_;
    std::optional<TyreKind> asked_;
    double since_ = 0.0;
    std::optional<TyreKind> shown_;
};

} // namespace lcd::hud
