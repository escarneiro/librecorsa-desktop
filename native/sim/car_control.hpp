#pragma once

#include "core/curve.hpp"
#include "sim/car_data.hpp"

#include <array>
#include <cstddef>
#include <limits>
#include <vector>

namespace lcd {

/// What `ControlInput` stands for, now
using ControlReadings = std::array<double, kControlInputs>;

/// Works out a `ControlTables` while the car drives
class RunningControl {
public:
    RunningControl() = default;
    explicit RunningControl(const ControlTables& control);

    bool exists() const { return !stages_.empty(); }
    /// As new: its next value doesn't wait for anything
    void reset();
    /// Moves on by some seconds
    double step(const ControlReadings& readings, double time);

private:
    struct Stage {
        ControlStage data;
        Curve table;
        /// The table's, which follows behind. NaN before the first step
        double late = std::numeric_limits<double>::quiet_NaN();
    };
    std::vector<Stage> stages_;
};

} // namespace lcd
