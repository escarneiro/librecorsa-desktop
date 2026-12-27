#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <vector>

/// The warnings at the top centre of the HUD, in every layout, for a car driven alone: when the web version
/// shows them (its `wrong-way.ts`, `low-fuel.ts` and `useFuelUse`). Clocks are the caller's, in milliseconds.
///
/// Only races burn fuel (`DrivenCar::burnsFuel`, from 8.15): until then it is never low.
namespace lcd::hud {

/// Whether a car is driving the wrong way, a slide or a spin aside
/// @param moved along the lap over the last second (m), if known
/// @param speed in m/s
bool goingWrongWay(std::optional<double> moved, bool onRoad, double speed);

/// "Wrong way": up once the car has been driven backwards round the lap for two seconds, gone as soon as it
/// goes the right way
class WrongWayWatch {
public:
    struct Frame {
        double nowMs = 0.0;
        /// Along the lap, which begins again at 0 (m)
        double s = 0.0;
        double lapLength = 0.0;
        /// m/s
        double speed = 0.0;
        bool onRoad = true;
        /// The player drives, on a lap that has a direction
        bool active = true;
        /// Another one starts over
        std::uint64_t runId = 0;
    };

    /// @return whether the notice is up
    bool update(const Frame& f);
    void reset();

private:
    struct Sample {
        double t;
        double s;
    };
    /// Of the last second and a little more
    std::deque<Sample> samples_;
    std::optional<double> wrongSince_;
    std::optional<std::uint64_t> runId_;
    bool shown_ = false;
};

/// The fuel a lap takes (kg): the average of the last three full laps. A restart or a refuel starts the count
/// again.
class FuelUse {
public:
    /// @param lap counts up at the line
    /// @param fuel in kg
    void update(std::uint64_t runId, int lap, double fuel);
    /// None until a lap has been driven from line to line
    std::optional<double> perLap() const;

private:
    std::optional<std::uint64_t> runId_;
    int lap_ = 0;
    double fuel_ = 0.0;
    /// At the last time over the line. None on the lap out of the grid, which isn't a full one
    std::optional<double> atLine_;
    std::vector<double> used_;
};

enum class LowFuel { Low = 1, Critical = 2 };

/// How many laps the fuel lasts, if it is known what one takes
std::optional<double> fuelLaps(double fuel, std::optional<double> perLap);
/// @param toGo laps of the race: enough for those is never low
std::optional<LowFuel> lowFuelLevel(std::optional<double> lapsLeft, std::optional<double> toGo = {});

/// "Low fuel" under 1.5 laps' worth and "Fuel critical" under half a lap's, each once for six seconds, until
/// there is more again
class LowFuelWatch {
public:
    struct Notice {
        LowFuel level;
        /// When it was called
        double lapsLeft;
    };

    /// @param active there is a driver to warn
    /// @return the notice to show now
    std::optional<Notice> update(double nowMs, double fuel, std::optional<double> perLap, std::uint64_t runId,
                                 std::optional<double> toGo = {}, bool active = true);
    void reset();

private:
    /// The lowest level called already, 0 for none
    int called_ = 0;
    std::optional<std::uint64_t> runId_;
    std::optional<Notice> notice_;
    double since_ = 0.0;
};

} // namespace lcd::hud
