#pragma once

#include "v4/car_laws.hpp"
#include "v4/car_state.hpp"
#include "v4/road.hpp"
#include "v4/world/circuit.hpp"
#include "v4/world/driver_aids.hpp"

#include <array>
#include <optional>
#include <string>

// What the session and the garage tell each car beside its setup (lc-ai's `session.rs`, `F12026CarSim`'s
// setters): the weather under it, its aero package, whether it races, the cockpit's dials, the road's rubber
// and the realism. Each comes as JSON, is checked whole (a field not known, or a value of the wrong shape,
// refuses the lot: these throw `std::runtime_error`), and is kept for the grid place. The tyres' choice is
// `spawn.hpp`'s `TyreChoice`
namespace lcd::v4 {

/// The air's temperature the circuit's air density is given at (°C)
inline constexpr double kReferenceAmbientC = 27.0;

/// The weather under one car (`WeatherContactSample`)
struct WeatherSample {
    double waterMm = 0.0;
    double wetness = 0.0;
    double ambientC = 0.0;
    /// FR, FL, RR, RL, as sent
    std::optional<std::array<double, 4>> wheelWaterMm;
    std::array<double, 2> windXz{0.0, 0.0};
    bool lowGrip = false;
    std::optional<double> trackTempC;

    static WeatherSample fromJson(const std::string& json);
    /// The circuit's air at 27 °C, at this sample's temperature
    double airDensity(double rho27) const;
    /// Onto `v`, its flaps and boost told of a low-grip call under `rules`
    void applyTo(VehiclePhysics& v, double rho27, OvertakingRules rules) const;
    bool operator==(const WeatherSample&) const = default;
};

/// Race control's low-grip call onto a car's flaps and boost: heard only under the 2026 rules
void applyLowGrip(VehiclePhysics& v, bool lowGrip, OvertakingRules rules);

/// One car's aero package: degrees added to the front and rear wings
struct AeroChoice {
    std::array<double, 2> packageDeg{0.0, 0.0};
    static AeroChoice fromJson(const std::string& json);
};

/// Whether one car races, and its session's energy allowances
struct RaceSession {
    bool inRace = false;
    bool timeTrial = false;
    static RaceSession fromJson(const std::string& json);
    void applyTo(VehiclePhysics& v) const;
};

/// The cockpit dials the driver turns while driving (`setLiveTuner`'s patch)
struct LiveControls {
    /// Front brake share (0 to 1), clamped already
    std::optional<double> brakeBias;
    std::optional<std::array<double, 2>> brakeBiasRange;
    std::optional<double> brakeMigration;
    std::optional<double> engineMap;
    std::optional<PerformanceModeName> ersMode;
    std::optional<double> motorDeployKw;
    std::optional<double> regenKw;
    std::optional<double> driveMode;
    std::optional<double> tcLevel;
    std::optional<double> tc2Level;
    std::optional<double> tcSlipAngleLevel;
    std::optional<double> absLevel;
    std::optional<double> diffEntry;
    std::optional<double> diffMid;
    std::optional<double> diffExit;

    struct Read;
    /// The dials of `json` over `kept` (the place's so far): this call's alone, and the place's after it
    static Read fromJson(const std::string& json, const LiveControls& kept);
    /// The car's dials onto `v`: the mode, then the bias, then the map, then the differential's where the car
    /// has them in the cockpit
    void applyTo(VehiclePhysics& v, bool cockpitDiff) const;
    /// The TC, TC2, TC slip-angle and ABS levels onto a driver layer
    void applyToAids(DriverAidsConfig& c) const;
};
struct LiveControls::Read {
    LiveControls now;
    LiveControls after;
};

/// The road's rubber at a start and how fast it evolves (`setTrackSurface`)
struct TrackSurface {
    RubberStart preset = RubberStart::Natural;
    double timeScale = 1.0;
    /// A time trial's road: all of a tyre's grip everywhere
    bool even = false;
    /// How hard it rains on it (0 to 1)
    double rain = 0.0;
    static TrackSurface fromJson(const std::string& json);
};

/// The session's realism: a level by name, or every flag
SimRealismFlags simRealismFromJson(const std::string& json);

} // namespace lcd::v4
