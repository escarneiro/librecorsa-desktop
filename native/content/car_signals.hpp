#pragma once

#include "sim/drive_state.hpp"

#include <nlohmann/json_fwd.hpp>

#include <array>
#include <string_view>

namespace lcd {

// What lights and moves the parts of a converted car that its mod describes (`extFx`, which scripts/cars/ac_ext_config.py
// writes): the web's `car-ext-signals.ts`

/// What the car does, as the web's telemetry has it
struct CarReadings {
    /// 0 to 1
    double throttle = 0.0;
    double brake = 0.0;
    /// Share of the lock, + to the right
    double steering = 0.0;
    /// 0 is neutral, -1 reverse
    int gear = 0;
    double rpm = 0.0;
    double speedKmh = 0.0;
    double boostBar = 0.0;
    /// kg
    double fuel = 0.0;
    bool stalled = false;
    /// The largest of its tyres', along and across together: 1 where one gives the most force
    double mostSlip = 0.0;
    /// Of the brakes' discs (°C)
    std::array<double, kWheels> brakeTemps{};
    /// How broken it is in front, at the back and in all, from 0 to 1
    double brokenFront = 0.0;
    double brokenRear = 0.0;
    double broken = 0.0;
};

CarReadings readingsOf(const DriveState& car);

/// What is around it, and the switches in it
struct CarSurroundings {
    bool headlights = false;
    bool highBeam = false;
    bool turnLeft = false;
    bool turnRight = false;
    bool hazard = false;
    bool pitLimiter = false;
    /// In a race: what the driver is shown (the safety car counts as a yellow)
    enum class Flag { None, Yellow, DoubleYellow, Blue };
    Flag flag = Flag::None;
    /// From 1; 0 without a race
    std::size_t place = 0;
    /// 0 to 1
    double rain = 0.0;
    double sunElevationDeg = 35.0;
    /// A to H
    std::array<bool, 8> switches{};
};

/// One of the web's `ExtSignalSource`, with how it is to be read
struct CarSignal {
    enum class Source {
        /// Any that isn't known, or that no car here has: never on
        None,
        Always,
        Headlights,
        HighBeam,
        Fog,
        RainLight,
        Brake,
        Reverse,
        TurnLeft,
        TurnRight,
        Hazard,
        Switch,
        PitLimiter,
        Abs,
        TractionControl,
        Rpm,
        Speed,
        Throttle,
        Steering,
        Turbo,
        FuelLow,
        WaterTemperature,
        OilTemperature,
        Stalled
    };
    Source source = Source::None;
    /// For Source::Switch
    std::size_t which = 0;
    /// Where it begins, and is all there
    double low = 0.0;
    double high = 0.0;
    bool inverted = false;
    bool onlyWithHeadlights = false;

    /// @param entry one of `extFx`'s, with `source` and what else it says of it
    static CarSignal in(const nlohmann::json& entry);

    /// From 0 to 1
    double level(const CarReadings& car, const CarSurroundings& around) const;
};

/// °C. Neither circulates in the simulation: guessed as the web guesses them
double waterTemperature(const CarReadings& car);
double oilTemperature(const CarReadings& car);

/// A lamp's or needle's level a moment later, on its way to another
/// @param upS, downS how long it takes to rise and to fall (time constants); 0 is at once
double lagged(double now, double to, double seconds, double upS, double downS);

/// Whether a lamp that blinks is on; one of 0 Hz always is
/// @param duty the share of the time that it is on
bool blinksOn(double seconds, double hz, double duty, double offsetS);

} // namespace lcd
