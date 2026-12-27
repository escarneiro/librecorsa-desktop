#pragma once

#include "sim/setup_data.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lcd {

/// A chassis setup as the web saves it (`lc.garage.chassis.<model>`), read as its `loadChassisSetup` reads one: each
/// offset on its steps and in its limits, one that isn't a number left at 0, an old save's single bump and rebound
/// spread to both axles; text that isn't JSON gives the car's own setup
ChassisSetup readChassisSetup(std::string_view text);
/// As JSON.stringify writes it
std::string chassisSetupText(const ChassisSetup& setup);

/// A tyre setup as the web saves it (`bugesera.tyreSetup.<model>`), read as its `loadTyreSetup` reads one, into the
/// setup sheet's ranges. Missing when there is none to read: both pressures and cambers must be there.
std::optional<TyreSetup> readTyreSetup(std::string_view text, const TyreSetupLimits& ranges);
std::string tyreSetupText(const TyreSetup& setup);

/// The most setups kept per car model
inline constexpr std::size_t kGaragePresetsMost = 24;
/// The TC and ABS scales a setup's levels are saved on (the web's `TC_SCALE`, `ABS_SCALE`)
inline constexpr double kSetupScale = 2.0;

/// A setup the player saved by name (the web's `GaragePreset`), as read: its chassis in the limits, its dials on
/// today's TC and ABS scales; a value that isn't a number is NaN, and goes back to the car's own when loaded
struct GaragePreset {
    std::string id;
    std::string name;
    /// ms since 1970
    double savedAt = 0.0;
    ChassisSetup chassis;
    /// Missing: none saved, the car's current tyres stay
    std::optional<TyreSetup> tyres;
    GarageTuner tuner;
    /// The web's tyre compound and aero package, kept for sharing; read from a
    /// file, "" when it has none and "?" when it isn't a word
    std::string compound = "medium";
    std::string aero = "balanced";
    /// The object read, to write back as the web does (empty for one made here)
    std::string kept;
};

/// The setups saved for a car (`lc.garage.presets.<model>`), read as the web's `loadGaragePresets` reads them: those
/// with a name; the car's old TC and ABS levels in `garage` put a level saved before the scales on today's
std::vector<GaragePreset> readGaragePresets(std::string_view text, const GarageData& garage);
/// As the web's `saveGaragePresets` writes them, the first `kGaragePresetsMost`
std::string garagePresetsText(const std::vector<GaragePreset>& presets, std::string_view model);

/// The aid dials the player's own levels are kept for, per car and assist preset (the web's `AID_DIALS`)
inline constexpr std::array<TunerDial, 4> kAidDials{TunerDial::TractionLevel, TunerDial::TractionCutLevel,
                                                    TunerDial::TractionSlipAngleLevel, TunerDial::AbsLevel};
/// The player's own TC and ABS levels for a car (the web's player-aids.ts): only the dials they set, by assist preset
/// ("pro", "semi_pro", "assisted"), each a whole level in its range
struct SavedAids {
    std::vector<std::pair<std::string, GarageTuner>> presets;
    bool operator==(const SavedAids&) const = default;
};
/// As the web's `parseSavedAids` reads `lc.garage.aids.<model>`: a level saved before today's scales goes
/// onto them by the car's old tables in `garage`, and the preset's are kept to `aidsOnPreset`. Missing for
/// text that isn't such an object.
std::optional<SavedAids> readSavedAids(std::string_view text, const GarageData& garage);
std::string savedAidsText(const SavedAids& aids);
/// The levels kept for a preset: none missing
GarageTuner aidLevelsOf(const SavedAids& aids, std::string_view preset);
/// `levels` (the aid dials it sets, as the car then has them) on top of what was kept for the preset (the web's
/// `saveAidLevels`)
SavedAids withAidLevels(SavedAids aids, std::string_view preset, const GarageTuner& levels,
                        const GarageData& garage);
/// Without what was kept for the preset (`forgetAidLevels`)
SavedAids withoutAidLevels(SavedAids aids, std::string_view preset);

/// The garage's setups in a file, under the web's own storage keys (each value the text the web would store), so
/// that one setup is kept per car model as in the web version
class GarageFile {
public:
    explicit GarageFile(std::filesystem::path path) : path_(std::move(path)) {}

    /// The chassis setup kept for a model, its own when there is none
    ChassisSetup chassis(std::string_view model) const;
    /// The tyre setup kept for a model, in the sheet's ranges
    std::optional<TyreSetup> tyres(std::string_view model, const TyreSetupLimits& ranges) const;
    /// Keep them, the file's other entries too. Whole or not at all: through a file beside it, then renamed.
    /// @throws std::runtime_error when it can't be written
    void keep(std::string_view model, const ChassisSetup& chassis);
    void keep(std::string_view model, const TyreSetup& tyres);
    std::vector<GaragePreset> presets(std::string_view model, const GarageData& garage) const;
    void keep(std::string_view model, const std::vector<GaragePreset>& presets);

    /// The player's own TC and ABS levels for the car on that assist preset: none missing
    GarageTuner aidLevels(std::string_view model, std::string_view preset, const GarageData& garage) const;
    /// Keeps the aid dials `levels` sets on top of those kept; with `forget` the preset's are dropped instead (none
    /// left: the entry goes)
    void keepAidLevels(std::string_view model, std::string_view preset, const GarageTuner& levels,
                       const GarageData& garage);
    void forgetAidLevels(std::string_view model, std::string_view preset, const GarageData& garage);
    const std::filesystem::path& path() const { return path_; }

    /// The keys the web saves them under
    static std::string chassisKey(std::string_view model);
    static std::string tyresKey(std::string_view model);
    static std::string presetsKey(std::string_view model);
    static std::string aidsKey(std::string_view model);

private:
    std::filesystem::path path_;

    std::optional<std::string> entry(const std::string& key) const;
    /// Empty text: the entry goes
    void keep(const std::string& key, const std::string& text);
    void keep(std::string_view model, const SavedAids& aids);
};

} // namespace lcd
