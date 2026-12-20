#pragma once

#include "sim/setup_data.hpp"

#include <vector>

namespace lcd {

/// Everything a setup sheet reads and writes
struct SetupState {
    ChassisSetup chassis;
    TyreSetup tyres;
    GarageTuner tuner{};
};

/// A car's sheet (`GarageData::sheet`) with its tyre rows based on the car's own tyre setup
std::vector<SetupGroup> sheetFor(const std::vector<SetupGroup>& sheet, const TyreSetup& own);

/// The ranges of the sheet's tyre rows (a mod's are its base car's), which a saved tyre setup is read into
TyreSetupLimits sheetTyreRanges(const std::vector<SetupGroup>& sheet);

/// What the row shows (the web's `SetupParam.get`)
double rowValue(const SetupRow& row, const SetupState& state);
/// The state with the row set to `value` (the web's `SetupParam.set`)
SetupState withRowValue(const SetupRow& row, SetupState state, double value);

/// A whole setup in the sheet's ranges and on its sliders' steps (the web's `clampSetupToSheet`): an offset the
/// sheet has no row for goes back to the car's own, and a dial the state hasn't set stays unset
SetupState clampedToSheet(const std::vector<SetupGroup>& sheet, const SetupState& state);
/// Its chassis part (the web's `clampChassisToCarSheet`)
ChassisSetup clampedToSheet(const std::vector<SetupGroup>& sheet, const ChassisSetup& chassis);

} // namespace lcd
