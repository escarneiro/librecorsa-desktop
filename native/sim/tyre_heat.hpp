#pragma once

#include "sim/tyre_data.hpp"
#include "sim/tyre_load.hpp"

/// What heat does to the rubber (the web's `tyre-flash-thermal.ts`, and laws of its `VehiclePhysics.ts`). The
/// flow of heat through the tyre comes with the vehicle. Temperatures are in °C.
namespace lcd {

struct FlashInput {
    Strips loads{};
    /// Into the tread's surface (W)
    double heat = 0.0;
    /// Both slips together, 1 at the peak
    double slip = 0.0;
    /// m/s
    double speed = 0.0;
    double wetness = 0.0;
    /// Against the front tyre's
    double size = 1.0;
    /// s
    double step = 0.0;
};

/// Moves on the heat of the tread's outermost skin, which a sliding tyre warms within seconds. `flash` is how
/// much warmer it is than the surface. Returns its mean, weighted by load.
double stepFlash(Strips& flash, const FlashInput& input);

/// Times the grip, for rubber too hot: 1 up to somewhat over `best`. `sensitivity` is `overheating`.
double overheatedGrip(const Strips& surface, const Strips& flash, const Strips& carcass, const Strips& loads,
                      double best, double sensitivity);

/// How much a tyre loses when overheated: what its data says, or what is usual for its kind
double overheating(const TyreData& tyre);

/// Share of the rolling heat that rubber makes at a temperature. Warm rubber makes less.
double rollingHeatShare(double temperature, double best);
/// Times the wear at a temperature
double wearAtTemperature(double temperature, double best);
/// The grip left after some degree-seconds over the best temperatures. `loss` is the data's `heatHistory`.
double heatHistoryGrip(double degreeSeconds, double loss);

} // namespace lcd
