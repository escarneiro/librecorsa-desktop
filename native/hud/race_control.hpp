#pragma once

#include "sim/flags.hpp"
#include "sim/race.hpp"
#include "sim/race_incidents.hpp"
#include "sim/track_limits.hpp"

#include <functional>
#include <optional>
#include <span>
#include <string>

/// What race control and the track limits say, in words (the web's `race-incidents.ts`, `race-messages.ts`,
/// `RaceControlBanner.tsx`)
namespace lcd::hud {

/// Which of it shows: all, or only what costs something or asks for something
enum class RaceMessages { All, Penalties };

struct RaceCallText {
    std::string text;
    /// May be empty
    std::string detail;

    bool operator==(const RaceCallText&) const = default;
};
/// @param player it is about the player's own car
/// @param nameOf a car by its place in the field
RaceCallText raceCallText(const RaceCall& call, bool player,
                          const std::function<std::string(std::size_t)>& nameOf);

/// How that flag is drawn: "yellow", "doubleYellow", "red" or "chequered"
const char* flagNameOf(RaceCall::Flag flag);

/// The first of race control's calls, the newest first, that shows. Null for none
const RaceCall* firstCall(std::span<const RaceCall> calls, RaceMessages shows);

/// What the player is to do behind the virtual safety car
struct SafetyCarPlate {
    std::string word;
    /// Seconds to spare, "+0.42s"
    std::string spare;
    bool tooFast = false;
    /// By so much that it is urgent
    bool danger = false;
    std::string cue;

    bool operator==(const SafetyCarPlate&) const = default;
};
SafetyCarPlate safetyCarPlate(const SafetyCar::Shown& shown);

/// The flag that a room's race director shows, or what the player has to serve in the pits (the web's
/// `RaceFlagBanner.tsx`)
struct DirectorPlate {
    /// "doubleYellow", "red", "chequered"; empty for what is to be served
    std::string flag;
    std::string word;
    std::string text;
    /// "112/80", or empty
    std::string speed;
    bool tooFast = false;
    bool urgent = false;

    bool operator==(const DirectorPlate&) const = default;
};
/// @param speed the player's (km/h)
DirectorPlate directorPlate(const RaceState::DirectorFlag& flag, double speed);
DirectorPlate directorPlate(const RaceState::ToServe& penalty);

/// The flag that is out where the player is
struct FlagChip {
    enum class Flag { Yellow, DoubleYellow, Blue };
    Flag flag = Flag::Yellow;
    std::string text;
    /// Race control has warned the player
    bool urgent = false;

    bool operator==(const FlagChip&) const = default;
};
std::optional<FlagChip> flagChip(Yellow yellow, const std::optional<BlueFlags::Shown>& blue,
                                 RaceMessages shows,
                                 const std::function<std::string(std::size_t)>& nameOf);

/// When the blue flag is heard: for each new car, but not again soon, and at race control's warning
/// (the web's `flag-cues.ts`)
class BlueFlagCue {
public:
    enum class Heard { Nothing, Chime, ChimeAndCall };
    /// In each frame
    /// @param now any clock's (s)
    Heard update(double now, const std::optional<BlueFlags::Shown>& blue);

private:
    std::optional<BlueFlags::Shown> before_;
    std::optional<double> last_;
};

/// How far it is to the next penalty: whole strikes as dots, quarter points in digits
struct LimitsMeter {
    int filled = 0;
    int of = 0;
    std::string points;

    bool operator==(const LimitsMeter&) const = default;
};

/// Of a decision: "Final warning"
std::string limitsWord(LimitsCall::Kind kind);
/// None where nobody counts points
std::optional<LimitsMeter> limitsMeter(const LimitsReading& limits, bool race);

/// The track limits' notice at the top centre
struct LimitsNotice {
    enum class Kind {
        /// What the player has to give back, and until when
        GiveBack,
        /// What was decided
        Call,
        /// Off the track, or not decided yet
        OffTrack
    };
    Kind kind = Kind::OffTrack;
    /// For a `Call`
    LimitsCall::Kind call = LimitsCall::Kind::Warning;
    std::string badge;
    std::string text;
    std::string detail;
    std::optional<LimitsMeter> meter;
    // To give back
    /// A place, not time
    bool place = false;
    /// Taken under a yellow flag, or a double one
    Yellow passed = Yellow::None;
    /// s
    std::string left;
    /// 0 to 1
    double progress = 0.0;

    bool operator==(const LimitsNotice&) const = default;
};
/// A place to give back that was taken under a yellow
struct PassOwed {
    YellowPasses::Shown pass;
    /// The other driver's
    std::string name;
};
/// @param race the car is in one: outside it nobody counts points
std::optional<LimitsNotice> limitsNotice(const LimitsReading& limits, bool offTrack, bool race,
                                         RaceMessages shows,
                                         const std::optional<PassOwed>& owed = std::nullopt);

/// The track limits in the order window's foot
struct LimitsFoot {
    /// "+5s", or empty
    std::string penalty;
    /// "1/4"
    std::string count;
    bool any = false;
    /// Squares, `filled` of them; 0 where there would be too many
    int squares = 0;
    int filled = 0;

    bool operator==(const LimitsFoot&) const = default;
};
LimitsFoot limitsFoot(const LimitsReading& limits);

} // namespace lcd::hud
