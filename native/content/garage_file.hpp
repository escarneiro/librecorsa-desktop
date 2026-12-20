#pragma once

#include "sim/setup_data.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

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

    const std::filesystem::path& path() const { return path_; }

    /// The keys the web saves them under
    static std::string chassisKey(std::string_view model);
    static std::string tyresKey(std::string_view model);

private:
    std::filesystem::path path_;

    std::optional<std::string> entry(const std::string& key) const;
    void keep(const std::string& key, const std::string& text);
};

} // namespace lcd
