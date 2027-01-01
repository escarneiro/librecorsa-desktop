#pragma once

#include "sim/cars_together.hpp"
#include "sim/flags.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

/// Race control in a race against the computer's drivers: whose fault a contact was, and what that costs (the
/// web's `race-incidents.ts` and `penalty-ledger.ts`)
namespace lcd {

/// What happened on the road in a step
struct Incident {
    enum class Kind {
        /// Two cars touched
        Contact,
        /// Something broke on a car
        Damage,
        /// A computer's driver lost it
        Spin,
        /// A car can't go on
        Out
    };
    Kind kind = Kind::Contact;
    /// Its place in the field, the player's last. Of a contact, the one behind
    std::size_t car = 0;
    std::size_t other = 0;
    /// Of a contact: how fast they closed on each other (m/s)
    double speed = 0.0;
    /// And from the one behind to the other, as they first touched: ahead along the lap (m, not negative),
    /// where each was across the road (m, + right) and how fast it moved there (m/s)
    double ahead = 0.0;
    std::array<double, 2> lateral{};
    std::array<double, 2> across{};
    /// How much of the car broke, 0 to 1
    double severity = 0.0;
};
Incident contactIncident(const CarTouch& touch);

/// Why somebody is called or punished
enum class RaceFault {
    None,
    Collision,
    HitAhead,
    MovedAcross,
    JumpStart,
    BigJumpStart,
    PitSpeeding,
    // At the flag: how many of the stops asked for weren't made (`limit`), and only one compound used
    MissedStops,
    MissedCompound,
    TrackLimits,
    Damage,
    /// Under a flag, and didn't give the place back
    Passed,
    BlueFlag,
    // Behind the virtual safety car: for too long, or still as it went in
    TooFast,
    TooFastAtEnd,
    // In a room: by its steward or its race director
    Punt,
    Contact,
    Weaving,
    WrongWay,
    Blocking,
    IncidentLimit,
    Director,
    YellowSpeeding,
    RedSpeeding,
    NeutralPass,
    /// A penalty that wasn't served in its laps
    Unserved
};

struct ContactBlame {
    /// 0 for the car behind, 1 for the other; none for a racing incident
    std::optional<int> side{};
    /// `HitAhead` or `MovedAcross`
    RaceFault why = RaceFault::None;
};
ContactBlame blameFor(const Incident& contact);

/// What race control says. The words are the screen's
struct RaceCall {
    enum class Kind {
        Investigation,
        Penalty,
        Warning,
        NoAction,
        Out,
        // To the player: a flag comes out, or all is well again
        Flag,
        Green,
        // In a room, to the player: `note` says what
        Note,
        // And what its race control does
        Disqualified,
        ToPits,
        Removed,
        /// To be served within so many laps (`limit`), as a stop of so many `seconds`
        DriveThrough,
        StopGo,
        Served,
        Rescinded,
        /// The race director's `text`
        Message,
        /// For so many `seconds`
        Ghosted
    };
    enum class Note {
        None,
        /// Nobody touches anybody on the first lap, or for the first so many km (`limit`)
        Truce,
        /// In so many seconds
        TruceEnds,
        TruceOver,
        /// Back after this program had ended, on that lap (`limit`)
        Back,
        /// This driver is new, or drove so that the others go through the car all race long
        NewDriver,
        LetThrough,
        /// The wings' flaps: the road is too wet, or the leader has to drive so many laps first (`limit`)
        FlapsShut,
        FlapsSoon,
        FlapsFree
    };
    /// Which one, or under which
    enum class Flag {
        None,
        Yellow,
        DoubleYellow,
        SafetyCar,
        SafetyCarEnding,
        // A room's race director shows these, and the one before: at most so fast (`limit`, km/h), or until
        // the end of that lap; what ends does so in `seconds`
        FullCourseYellow,
        FullCourseYellowEnding,
        Red,
        RedEnding,
        Chequered
    };
    std::uint64_t id = 0;
    Kind kind = Kind::Investigation;
    /// Whom it is about, and who else was in it
    std::size_t car = 0;
    std::optional<std::size_t> other{};
    RaceFault why = RaceFault::None;
    Flag flag = Flag::None;
    /// Under a yellow one, as far as known
    enum class Ahead { None, Stopped, Slow, WrongWay, OffTrack, Hazard };
    Ahead ahead = Ahead::None;
    /// Of a penalty; for speeding in the pits, the limit (km/h) is `limit`
    double seconds = 0.0;
    double limit = 0.0;
    /// Seconds since the start
    double at = 0.0;
    Note note = Note::None;
    /// What follows a warning in so long (s): out of the race, or only back to the pits
    std::optional<double> within{};
    bool outNext = false;
    /// The others drive through the car from here on
    bool ghostForGood = false;
    /// `other` is the player, where that isn't who it is about
    bool otherIsPlayer = false;
    /// A message to everybody
    bool toAll = false;
    std::string text{};

    bool operator==(const RaceCall&) const = default;
};

class RaceIncidents {
public:
    /// What the player was punished for or warned of, and on which lap
    struct PlayerCall {
        int lap = 1;
        RaceFault why = RaceFault::None;
        /// Of a contact
        bool warning = false;

        bool operator==(const PlayerCall&) const = default;
    };
    /// The one it is on, before each step
    int playerLap = 1;

    /// @param player its place among the cars; none where nobody plays
    void start(std::size_t cars, std::optional<std::size_t> player);
    /// What happened in this step, in that order
    /// @param now seconds since the start
    void judge(double now, std::span<const Incident> happened);
    /// From somewhere else
    void penalise(double now, std::size_t car, double seconds, RaceFault why, double limit = 0.0);
    /// Whatever else it has to say, with a penalty's cost
    void call(double now, RaceCall call);
    /// The flag where the player is, in each step after `judge`: says so when that changes
    void show(double now, Yellow flag);
    /// The player has broken the track limits too often
    void disqualify(double now);

    /// To add to a car's race (s)
    double penalty(std::size_t car) const { return penalties_[car]; }
    /// A driver found at fault takes more care for a while: to add to its caution
    double caution(std::size_t car, double now) const;
    /// The newest that is still shown
    std::vector<RaceCall> calls(double now) const;
    /// All of them since the start
    const std::vector<PlayerCall>& playerCalls() const { return playerCalls_; }

private:
    /// What a contact did to the car that was hit is seen some seconds later
    struct Inquiry {
        std::array<std::size_t, 2> cars{};
        std::optional<std::size_t> guilty{};
        std::size_t victim = 0;
        RaceFault why = RaceFault::None;
        double since = 0.0;
        /// The player's
        int lap = 1;
        double speed = 0.0;
        double damage = 0.0;
        bool spun = false;
        bool out = false;
    };
    void contact(const Incident& it, double now);
    void decide(const Inquiry& it, double now);
    void say(RaceCall call);
    bool isPlayer(std::size_t car) const { return player_ == car; }

    std::optional<std::size_t> player_;
    std::vector<double> penalties_;
    /// Until then (s)
    std::vector<double> careful_;
    std::vector<Inquiry> open_;
    std::map<std::pair<std::size_t, std::size_t>, double> met_;
    std::vector<RaceCall> calls_;
    std::vector<PlayerCall> playerCalls_;
    std::uint64_t said_ = 0;

    /// The one that was called, since when, and since when it is over (s)
    Yellow shown_ = Yellow::None;
    double shownAt_ = 0.0;
    std::optional<double> overAt_;
    /// A new one is out for so long (s)
    double newFor_ = 0.0;
    std::optional<double> lookedAt_;
};

} // namespace lcd
