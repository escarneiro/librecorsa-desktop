#pragma once

// Which music plays, by where the player is: the menus, a race, its end and replays, the show before a round.
// The web's `music-director.ts`.

#include "audio/music_catalog.hpp"

#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace lcd {

struct MusicInputs {
    enum class Phase { Loading, Menus, Driving };
    enum class Race { None, Lights, Racing, Finished };
    Phase phase = Phase::Menus;
    Race race = Race::None;
    bool replaying = false;
    /// The drive waits: the pause menu, the seat's panel, a wheel that was unplugged
    bool frozen = false;
    /// m/s
    double speed = 0.0;
    /// How hard the engine works, 0 to 1
    double load = 0.0;
    /// The show before a career's round is on, and where in its piece (s)
    bool show = false;
    double showFrom = 0.0;
};

struct MusicCue {
    /// None: what plays fades and is held
    std::optional<MusicPool> pool;
    /// Quieter and dull, under a pause
    bool duck = false;
    /// Room for the engine and the tyres
    bool carve = false;
    /// Loaded beforehand while nothing plays, to begin at once
    std::optional<MusicPool> arm;
    /// 0 to 1: the music gives way to the engine
    double load = 0.0;
    /// The show's: where it begins (s)
    double from = 0.0;

    bool operator==(const MusicCue&) const = default;
};

class MusicDirector {
public:
    MusicCue cue(const MusicInputs& in);

private:
    /// The practice's music has begun: driving anew doesn't stop it
    bool practice_ = false;
};

/// A pool's pieces in a chance order: each once before any comes again, and never one twice in a row
class MusicBag {
public:
    /// @param random 0 up to 1
    explicit MusicBag(std::function<double()> random) : random_(std::move(random)) {}
    /// @param ids what can be played now
    /// @param first one of these, if any is left
    std::optional<std::string> next(const std::vector<std::string>& ids,
                                    std::span<const std::string> first = {});

private:
    std::function<double()> random_;
    std::vector<std::string> queue_;
    std::string last_;
};

} // namespace lcd
