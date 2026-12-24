#pragma once

#include "sim/setup_data.hpp"

#include <string>
#include <string_view>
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

/// The assist preset that leaves a car only the aids it raced with
inline constexpr std::string_view kOwnAidsPreset = "pro";
/// The sheet as the Garage shows it on an assist preset: without the rows of aids that the car can't have on
/// it, and without the electronics' page when none is left. A setup is still kept to the whole sheet
std::vector<SetupGroup> sheetOnPreset(std::vector<SetupGroup> sheet, const GarageData& garage,
                                      std::string_view preset);
/// The TC and ABS levels as the preset allows them on the car, whole and on their scale; one not set stays so
/// (the web's `clampAidsForPreset`)
GarageTuner aidsOnPreset(GarageTuner levels, const GarageData& garage, std::string_view preset);

/// The ranges of the sheet's tyre rows (a mod's are its base car's), which a saved tyre setup is read into
TyreSetupLimits sheetTyreRanges(const std::vector<SetupGroup>& sheet);

/// What the row shows (the web's `SetupParam.get`)
double rowValue(const SetupRow& row, const SetupState& state);
/// What the row shows for a value of a setup in the sheet (the web's `SetupParam.format`): its text on the grid;
/// between two steps a dial's nearest, and a tyre value (as the car came with it) written as the row's texts write
/// theirs
std::string rowText(const SetupRow& row, double value);
/// The state with the row set to `value` (the web's `SetupParam.set`)
SetupState withRowValue(const SetupRow& row, SetupState state, double value);

/// A whole setup in the sheet's ranges and on its sliders' steps (the web's `clampSetupToSheet`): an offset the
/// sheet has no row for goes back to the car's own, and a dial the state hasn't set stays unset
SetupState clampedToSheet(const std::vector<SetupGroup>& sheet, const SetupState& state);
/// A saved setup loaded onto the current one, as the garage's `loadPreset` does: its chassis, its tyres where it has
/// them, its dials over the current ones, all in the sheet. A value that isn't a number goes back to the car's own.
SetupState withPreset(const std::vector<SetupGroup>& sheet, const SetupState& current, const ChassisSetup& chassis,
                      const std::optional<TyreSetup>& tyres, const GarageTuner& tuner);
/// Its chassis part (the web's `clampChassisToCarSheet`)
ChassisSetup clampedToSheet(const std::vector<SetupGroup>& sheet, const ChassisSetup& chassis);

} // namespace lcd
