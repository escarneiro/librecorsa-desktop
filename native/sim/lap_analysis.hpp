#pragma once

#include "sim/lap_recording.hpp"

#include <array>
#include <optional>
#include <span>
#include <string>
#include <vector>

/// Two kept laps against each other over the distance, and what stands out (the web's lap-analysis.ts)
namespace lcd {

struct Turn;

/// A lap to choose, `SessionLapEntry` and `LapChoice`
struct SessionLap {
    LapRecording lap{};
    /// It kept to the track limits, and the player drove it all
    bool valid = true;
    std::optional<int> number{};
};
struct LapChoice {
    enum class Kind { Best, Latest, Session };
    /// "best", "latest" or "session-0", the newest of the session first
    std::string id{};
    Kind kind = Kind::Best;
    /// Points into what the choices were made from
    const LapRecording* lap = nullptr;
    bool valid = true;
    std::optional<int> number{};
};
struct LapChoices {
    std::vector<LapChoice> laps{};
    /// What is compared at first: the fastest that counts, and the newest. "" without laps
    std::string reference{};
    std::string compared{};

    const LapChoice* find(const std::string& id) const;
};
/// Each lap once (`buildLapChoices`). What is passed must outlive the choices
/// @param session the newest first
LapChoices lapChoices(std::span<const SessionLap> session, const LapRecording* best,
                      const LapRecording* latest);

/// Where the first two sectors end (m); none on a circuit without three (`sectorSplitsFromSamples`)
/// @param places, sectors of each sample in turn
/// @param timed the length of what is timed
std::optional<std::array<double, 2>> sectorSplits(std::span<const double> places,
                                                  std::span<const int> sectors, double timed);
std::optional<std::array<double, 2>> sectorSplits(const Track& track);

/// How the laps compare (`LapAnalysisResult`)
struct LapAnalysis {
    /// Of each lap, the reference's first
    template <class T> using Both = std::array<T, 2>;
    struct Point {
        double s = 0.0;
        /// Of the lap, 0 to 1
        double progress = 0.0;
        /// s, + where the compared one is behind
        double delta = 0.0;
        Both<double> time{};
        /// km/h
        Both<double> speed{};
        Both<double> throttle{};
        Both<double> brake{};
        Both<double> steer{};
        Both<double> gear{};
        /// Along the car, in g
        Both<double> pull{};
        Both<double> x{};
        Both<double> z{};
    };
    struct Sector {
        /// ms
        Both<double> time{};
        double delta = 0.0;
    };
    /// Something that stands out (`LapInsight`)
    struct Remark {
        enum class Kind { Sector, Apex, Brake };
        enum class Tone { Gain, Loss, Info };
        Kind kind = Kind::Sector;
        Tone tone = Tone::Gain;
        /// The sector's number, or the turn's
        int number = 0;
        std::string turn{};
        /// Sector: s, + slower. Apex: the lowest speed's difference (km/h), + faster. Brake: m, + later
        double by = 0.0;
        double s = 0.0;
    };

    /// ms
    Both<double> time{};
    double delta = 0.0;
    double length = 0.0;
    /// Where the first two sectors end, in m and as shares of the lap
    std::array<double, 2> splits{};
    std::array<double, 2> shares{};
    /// Evenly along the lap; none when one lap has no samples
    std::vector<Point> points{};
    std::array<Sector, 3> sectors{};
    /// Five at most
    std::vector<Remark> remarks{};
};
/// @param splits unknown ones are taken as thirds
LapAnalysis compareLaps(const LapRecording& reference, const LapRecording& compared,
                        std::span<const Turn> turns, const std::optional<std::array<double, 2>>& splits);

} // namespace lcd
