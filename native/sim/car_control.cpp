#include "sim/car_control.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

RunningControl::RunningControl(const ControlTables& control) {
    for (const ControlStage& stage : control)
        stages_.push_back({.data = stage, .table = Curve(stage.table)});
}

void RunningControl::reset() {
    for (Stage& stage : stages_)
        stage.late = std::numeric_limits<double>::quiet_NaN();
}

double RunningControl::step(const ControlReadings& readings, double time) {
    double value = 0.0;
    for (Stage& stage : stages_) {
        const double wanted = stage.table.at(readings[static_cast<std::size_t>(stage.data.input)]);
        if (stage.data.lag > 0.0 && std::isfinite(stage.late))
            stage.late += (wanted - stage.late) * (1.0 - std::exp(-time / stage.data.lag));
        else
            stage.late = wanted;
        value = std::clamp(stage.data.multiplies ? value * stage.late : value + stage.late, stage.data.least,
                           stage.data.most);
    }
    return value;
}

} // namespace lcd
