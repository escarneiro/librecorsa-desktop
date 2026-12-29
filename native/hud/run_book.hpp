#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

/// What the HUD's layouts keep of a run, whichever of them shows: its laps, the fuel that it started with,
/// the best sectors as the lap under way found them (the web's `HudRunProvider` in `third-party-parts.tsx`,
/// `useLapStartBests` in `PitWallParts.tsx`).
namespace lcd::hud {

struct DrivenLap {
    /// From 1
    int lap = 0;
    double ms = 0.0;
    /// None where it wasn't timed through one
    std::array<std::optional<double>, 3> sectors{};
    /// It counted
    bool valid = true;

    bool operator==(const DrivenLap&) const = default;
};

class RunBook {
public:
    struct Frame {
        /// Another one starts the book over
        std::uint64_t runId = 0;
        /// Counts up at the line
        int lap = 0;
        std::optional<double> last{};
        bool lastCounts = true;
        std::array<double, 3> sectors{};
        std::array<std::optional<double>, 3> bestSectors{};
        /// kg
        double fuel = 0.0;
        /// km/h
        double speed = 0.0;
    };
    void update(const Frame& f);

    static constexpr std::size_t kLaps = 12;
    /// The newest first, so many at most
    const std::vector<DrivenLap>& laps() const { return laps_; }
    /// On board at the start of the run, or after the last refuelling (kg)
    double startFuel() const { return startFuel_; }
    /// Since the start of the run (km/h)
    double topSpeed() const { return topSpeed_; }
    /// The best sectors when the lap under way began: a new best is told against the one that it beat
    const std::array<std::optional<double>, 3>& startBests() const { return startBests_; }

private:
    std::optional<std::uint64_t> run_;
    int lap_ = 0;
    int done_ = 0;
    /// Of the frame before: at the line they are the finished lap's
    std::array<double, 3> sectors_{};
    std::array<std::optional<double>, 3> startBests_{};
    std::vector<DrivenLap> laps_;
    double startFuel_ = 0.0;
    double topSpeed_ = 0.0;
};

} // namespace lcd::hud
