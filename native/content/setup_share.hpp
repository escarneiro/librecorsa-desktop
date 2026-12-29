#pragma once

// Shared setups as the web version shares them (`setup-share.ts`): `LC1-...` codes and `.json` files, checked and
// clamped to the sheet of the car model they name, whichever car the player has

#include "sim/setup_data.hpp"
#include "sim/setup_sheet.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lcd {

/// Codes start with it
inline constexpr std::u16string_view kShareCodePrefix = u"LC1-";
/// The most a shared setup's JSON may hold, in UTF-16 units
inline constexpr std::size_t kSharedSetupMost = 4096;
/// The longest file the Garage imports, in bytes
inline constexpr std::size_t kSetupFileMost = 64 * 1024;

/// A shared setup (`SharedCarSetup`), checked: what JSON.stringify writes of it is `sharedSetupJson`
struct SharedSetup {
    std::string vehicle;
    /// As JavaScript keeps it: UTF-16, perhaps cut in a surrogate pair
    std::optional<std::u16string> name;
    /// Chassis offsets other than 0, by `kChassisFieldNames` order
    std::vector<std::pair<std::size_t, double>> chassis;
    std::optional<TyreSetup> tyres;
    std::optional<std::string> compound;
    std::optional<std::string> aero;
    /// The dials set, in the order the web writes them: `kTunerDialNames` indices
    std::vector<std::pair<std::size_t, double>> tuner;
    bool tcScale = false;
    bool absScale = false;

    bool operator==(const SharedSetup&) const = default;
};

/// A car model of the web version's: its name in the menus and its sheet, for clamping what is shared for it
struct ShareCar {
    std::string label;
    /// The F1 sheet's cars keep the differential's dials
    bool f1 = false;
    /// The compound it starts on
    std::string compound;
    GarageData garage;
};

/// Every car model of the web version's, built in; null for an id it doesn't know
const ShareCar* shareCar(std::string_view vehicle);

/// Checks and clamps a shared setup or a saved one, as JSON text (`parseSharedSetup`); none if it isn't one
std::optional<SharedSetup> parseSharedSetup(std::u16string_view json);

/// An `LC1-...` code or a setup as JSON, as pasted or read from a file (`decodeSetupShareCode`)
std::optional<SharedSetup> decodeSetupShareCode(std::u16string_view input);

/// What JSON.stringify writes of it; `indent` 2 as the web's exported files
std::string sharedSetupJson(const SharedSetup& setup, int indent = 0);

/// Its `LC1-...` code (`encodeSetupShareCode`); empty if it isn't one the parse would take
std::u16string encodeSetupShareCode(const SharedSetup& setup);

/// The player's setup to share (`buildSharedSetup`): the name as typed, the car's whole state
SharedSetup buildSharedSetup(std::string_view vehicle, std::u16string_view name, const ChassisSetup& chassis,
                             const std::optional<TyreSetup>& tyres, std::optional<std::string> compound,
                             std::optional<std::string> aero, const GarageTuner& tuner);

/// A shared setup on the player's car (`resolveSetupForCar`; its compound and aero package are read from the
/// shared setup itself). The fuel load stays the player's, and the TC and ABS levels are what `preset` allows
struct ResolvedSetup {
    ChassisSetup chassis;
    TyreSetup tyres;
    GarageTuner tuner{};
    bool differentCar = false;
};
ResolvedSetup resolveSetupForCar(const SharedSetup& shared, std::string_view vehicle,
                                 const GarageData& garage, bool f1, const TyreSetup& tyres,
                                 const TyreSetupLimits& limits, const GarageTuner& tuner,
                                 std::optional<double> fuelOffset, std::string_view preset);

/// Its pieces for the summary line (`summarizeSharedSetup`): none of them means the car's baseline
struct SharedSetupSummary {
    std::optional<std::string> aero;
    std::optional<std::string> compound;
    std::size_t chassisChanges = 0;
    /// The brake bias with one decimal
    std::optional<std::string> brakeBias;
};
SharedSetupSummary summaryOf(const SharedSetup& setup);

/// The name of its exported file (`exportSetupFile`)
std::string setupFileName(const SharedSetup& setup, std::string_view fallback);

/// UTF-8 bytes as a browser reads them (`TextDecoder`, `File.text()`): bad bytes become U+FFFD, a leading BOM goes
std::u16string fromUtf8(std::string_view bytes);
/// String.trim
std::u16string trimmed(std::u16string_view text);
/// UTF-16 as UTF-8, a lone surrogate as U+FFFD (`TextEncoder`)
std::string toUtf8(std::u16string_view text);

} // namespace lcd
