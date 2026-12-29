#pragma once

#include "sim/lap_recording.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

/// The player's laps in files: each as the web's own `.json` laps (`exportLapFile`), so that one can go from
/// here to the web version as it is (ghost-store.ts and ghost-summaries.ts, which keep them in the browser)
namespace lcd {

/// The biggest file that is read (the web's too)
inline constexpr std::size_t kLapFileMost = 5 * 1024 * 1024;

/// A lap from JSON, checked as the web's `validateLapRecording` does; none for anything else, damaged or cut
/// short. An out-lap that very old laps begin with is taken off, and a setup that can't be one
std::optional<LapRecording> readLap(std::string_view json);
/// As JSON.stringify writes it
std::string lapText(const LapRecording& lap);

/// A lap from a file of the player's. None as `readLap`, or for one that is too big or can't be read
std::optional<LapRecording> readLapFile(const std::filesystem::path& file);
/// What the web version calls a lap's file: "ghost-CIRCUIT-CAR-M.SS.mmm.json" (`exportLapFile`)
std::string ghostFileName(const LapRecording& lap);
/// Writes the lap to the folder under that name, over an older file of the same one
/// @throws std::runtime_error when it can't be written
std::filesystem::path writeGhostFile(const std::filesystem::path& folder, const LapRecording& lap);
/// Files of that name for a circuit, the newest first; a browser may have put " (1)" at their end
struct GhostFile {
    std::filesystem::path path;
    /// What its name says after the circuit's: the car and the time
    std::string lap;
};
std::vector<GhostFile> ghostFiles(const std::vector<std::filesystem::path>& folders,
                                  std::string_view trackId);

/// The car that a lap is kept under besides its model (`lapModCar`): its mod's, "mod:?" for a mod that it
/// doesn't name, "" for the game's own
std::string lapModCar(const LapRecording& lap);

/// Which best laps are told apart: a best is of one circuit, car and class
struct LapOwnerKey {
    std::string trackId;
    std::string vehicle;
    std::string modCar;

    bool operator==(const LapOwnerKey&) const = default;
};

/// A best lap without its recording (`BestLapSummary`)
struct BestLap {
    LapOwnerKey car;
    /// ms
    double time = 0.0;
    /// 0 unknown
    double revision = 0.0;
    /// ms since 1970
    double recordedAt = 0.0;

    bool operator==(const BestLap&) const = default;
};

/// The best to show for a circuit (`bestLapForCircuit`): laps of today's physics come before older ones, and
/// the chosen car's before others'. A mod's lap is never shown for another car, as in the web, unless `mods`:
/// here nearly every car is one, and is called by its own name
struct CircuitBest {
    double time = 0.0;
    std::string vehicle;
    std::string modCar{};
    /// Of the car asked for
    bool chosenCar = false;
    /// Only older physics have one
    bool olderPhysics = false;

    bool operator==(const CircuitBest&) const = default;
};
std::optional<CircuitBest> bestLapFor(const std::vector<BestLap>& laps, std::string_view trackId,
                                      std::string_view vehicle, std::string_view modCar, bool mods = false);
/// The best of each of the game's own cars there, today's physics first, then the fastest
/// (`bestLapsByVehicleForCircuit`)
std::vector<CircuitBest> bestLapsByCar(const std::vector<BestLap>& laps, std::string_view trackId,
                                       bool mods = false);
/// Of those with mods the first four, with the chosen car's among them if it has one (`selectDetailPbs`)
std::vector<CircuitBest> bestLapsShown(const std::vector<BestLap>& laps, std::string_view trackId,
                                       std::string_view vehicle, std::string_view modCar);

/// The folder of the laps: `best`, one file for each circuit, car and class, `latest`, one for each circuit
/// and car, and `summaries.json`, which can be deleted: it is made again from the rest.
class LapFiles {
public:
    explicit LapFiles(std::filesystem::path folder) : folder_(std::move(folder)) {}

    /// None when there is none, or its file is damaged, or another's
    std::optional<LapRecording> best(const LapOwnerKey& car, const LapConditions& conditions) const;
    std::optional<LapRecording> latest(const LapOwnerKey& car) const;
    /// The car's fastest there in any class, today's physics before older ones (`selectCarBestLap`)
    /// @param all `bests()`
    std::optional<LapRecording> carBest(const LapOwnerKey& car, const std::vector<BestLap>& all) const;
    /// Keeps the lap if it is faster than the one of its circuit, car and class, or there is none that can be
    /// read
    /// @return whether it was kept
    /// @throws std::runtime_error when it can't be written. Whole or not at all, as `keepLatest`
    bool keepBest(const LapRecording& lap);
    void keepLatest(const LapRecording& lap);
    /// All the best laps, the fastest first. Only files changed since the last time are read
    std::vector<BestLap> bests() const;

    const std::filesystem::path& folder() const { return folder_; }
    std::filesystem::path bestFile(const LapOwnerKey& car, const LapConditions& conditions) const;
    std::filesystem::path latestFile(const LapOwnerKey& car) const;

private:
    std::filesystem::path folder_;
};

} // namespace lcd
