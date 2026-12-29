#pragma once

#include "sim/car_data.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// A whole lap as it is kept, with what it was driven with (the web's lap-types.ts)
namespace lcd {

class Track;

/// What a lap was driven with. Laps are compared only with those of the same class (`lapClass`)
struct LapConditions {
    /// The most aided preset of the lap: "pro", "semi_pro" or "assisted"
    std::string assists = "pro";
    /// At the line
    std::string compound = "soft";
    /// The racing line held water at some point
    bool wet = false;
    /// The least realistic level of the lap: "casual", "standard" or "full"
    std::string realism = "full";
    /// Of the physics, for its car: laps of another aren't comparable
    int revision = 0;
    /// What drove most of it: "touch", "wheel", "keyboard" or "controller"; "" unknown
    std::string input;
    /// It ran a weekly challenge's own setup. Only read from the web's files so far
    bool fixedSetup = false;
    /// Damage was on for all of it; unknown on older laps
    std::optional<bool> damage;

    bool operator==(const LapConditions&) const = default;
};

/// From the least to the most aided
inline constexpr std::array<std::string_view, 3> kAssistOrder{"pro", "semi_pro", "assisted"};
/// From the least realistic
inline constexpr std::array<std::string_view, 3> kRealismOrder{"casual", "standard", "full"};
/// Water on the racing line from which a lap is a wet one (mm)
inline constexpr double kWetLapWater = 0.05;
/// The most that a lap's revision may be
inline constexpr int kMostLapRevision = 999999;

/// The revision that a car's laps go by (`lapPhysicsVersion`; no circuit's boards were started again so far)
int lapRevision(std::string_view vehicle);
/// "p9-pro-full-dry" (`lapBoardClass`)
std::string lapClass(const LapConditions& conditions);
/// The preset that a moment counts as (`effectiveLapAssists`): "pro" with help that the car hasn't from the
/// factory is "semi_pro". The keys' pedal help, which would count too, never works on "pro"
/// @param now, factory the car's levels at the moment, and on "pro" as it leaves the factory
std::string lapAssists(std::string_view preset, const AidLevels& now, const AidLevels& factory);

/// The numbers of one sample, in the order in which they are kept (`LAP_SAMPLE_FIELDS`)
enum LapField : std::size_t {
    kLapTime,  ///< s since the lap's start
    kLapPlace, ///< m along the lap
    kLapX,
    kLapY,
    kLapZ,
    kLapQx,
    kLapQy,
    kLapQz,
    kLapQw,
    kLapSpeed, ///< km/h
    kLapThrottle,
    kLapBrake,
    kLapSteer, ///< -1 to 1, + to the right
    kLapGear,
    kLapStride,
};

/// A complete lap (`LapRecording`)
struct LapRecording {
    std::string trackId;
    /// The car's model, as the web names it; a mod's is that of its base
    std::string vehicle;
    std::string driverName;
    /// Three capitals
    std::string driverCode;
    /// ms
    double time = 0.0;
    std::array<double, 3> sectors{};
    /// ms since 1970
    double recordedAt = 0.0;
    /// Samples a second
    double sampleHz = 20.0;
    /// `kLapStride` numbers each
    std::vector<double> data;
    /// Missing on the web's oldest laps
    std::optional<LapConditions> conditions;
    /// Of the circuit's shape that it was driven on (`trackGeometryKey`), and its length; "" unknown
    std::string geometry;
    std::optional<double> trackLength;
    /// The car's setup (`sharedSetupJson`); "" without
    std::string setup;
    /// A mod's car or circuit
    bool mod = false;
    /// "mod:PACKAGE/CAR", or "" for the game's own cars
    std::string modCar;
    /// It hit a barrier hard: it counts here, but never on the web's boards
    bool wallHit = false;

    std::size_t samples() const { return data.size() / kLapStride; }
    double at(std::size_t sample, LapField field) const { return data[sample * kLapStride + field]; }

    bool operator==(const LapRecording&) const = default;
};

/// Eight hexadecimal digits that change with the circuit's shape
std::string trackGeometryKey(const Track& track);

/// Whether a mod car's id is one as a lap keeps it (`isLapModCarId`)
bool isLapModCar(std::string_view id);

} // namespace lcd
