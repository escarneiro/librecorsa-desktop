#pragma once

#include "sim/lap_timer.hpp"

#include <cstdint>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

/// What leaving the track, cutting it and touching its barriers costs (the web's `track-limits.ts`)
namespace lcd {

struct Turn;

/// How a race counts it
struct LimitsRules {
    enum class Scoring {
        /// Only a cut course and a touched barrier cost the lap
        Off,
        /// One point each time
        Strikes,
        /// By what it gained, in quarter points
        Points,
        /// Warnings: each third one is 3 s the first time and 5 s after that. A room's, unless its host chose
        /// others
        Classic
    };
    Scoring scoring = Scoring::Points;
    /// So many points are the first time penalty, twice as many the second, and three times as many the end
    int allowed = 5;

    bool operator==(const LimitsRules&) const = default;
};
/// @param preset "open_wheel", "endurance_sprint", or "auto": by the car's class
bool openWheelRules(std::string_view carClass, std::string_view preset);
/// @param preset as above, or "classic"
/// @param limits "auto" or "off"
LimitsRules limitsRules(std::string_view carClass, std::string_view preset, std::string_view limits);

/// What leaving the track did, for its points
struct TrackCut {
    /// Over the best lap (s). None without one
    std::optional<double> gained;
    /// The shortest way on the road less the car's own (m)
    double shorter = 0.0;
    /// The throttle's mean off the track, 0 to 1
    double throttle = 0.0;
    /// It braked hard there
    bool braked = false;
    /// Back on the track so much faster than it left it (m/s)
    double faster = 0.0;
    /// The road's bends that it passed (rad), to either side
    double bends = 0.0;
};
/// In quarter points
double cutPoints(const TrackCut& cut);

/// From here on, metres along the lap, who leaves the track loses the next lap too: from before the last
/// corner on. Infinity on a hill climb
double lastCornerFrom(double length, std::span<const Turn> turns, bool hillClimb = false);

/// Seconds that somebody with these speeds takes from one place of the lap forwards to another
/// @param speeds m/s, evenly round the lap
double secondsBetween(std::span<const double> speeds, double length, double from, double to);

/// Another car in the player's race
struct LimitsRival {
    /// By which it is known
    std::size_t car = 0;
    /// 1 for the leader
    std::size_t position = 0;
    bool inPits = false;
    bool out = false;
    bool offTrack = false;
    /// It stands about, crawls or has spun
    bool hazard = false;
    /// m/s, if anybody knows
    std::optional<double> speed{};

    /// Only from such a car can a place be taken that has to be given back
    bool races() const;
};

/// The player's car, once a step
struct LimitsFrame {
    double seconds = 0.0;
    /// Nobody is judged while the autopilot drives, in the pit lane, before a race's start and after its end
    bool judged = true;
    int lap = 1;
    /// ms of this lap
    double lapTime = 0.0;
    /// m along the lap
    double s = 0.0;
    /// Past `lastCornerFrom`, or on its way to its first line
    bool lastCorner = false;
    bool offTrack = false;
    double throttle = 0.0;
    double brake = 0.0;
    /// m right of the centreline, and the road's curvature there (1/m, + to the right) and half width (m)
    double lateral = 0.0;
    double curvature = 0.0;
    double halfWidth = 0.0;
    /// Behind the best lap (s)
    std::optional<double> behindBest{};
    /// In a race, 1 for the leader
    std::optional<std::size_t> position{};
    /// All the others in it. None if only its own place is known: then each one gained counts
    std::optional<std::span<const LimitsRival>> rivals{};
    /// It touched another car
    bool touched = false;
    /// m/s
    double speed = 0.0;
    // World (m)
    double x = 0.0;
    double z = 0.0;
    /// Seconds that it has touched barriers while moving, since it was put down
    double wall = 0.0;
    enum class WallRule {
        None,
        /// A touch costs a circuit's lap, and past the last corner the next one too
        Lap,
        /// On a hill climb, only the run
        Run
    };
    WallRule wallRule = WallRule::Lap;
};

/// What the HUD says of it, for a few seconds
struct LimitsCall {
    enum class Kind { Warning, FinalWarning, Penalty, Disqualified, LapDeleted, Cleared, NoAdvantage };
    Kind kind = Kind::Warning;
    std::string text;
    std::string detail;
    /// For touching a barrier
    bool wall = false;

    bool operator==(const LimitsCall&) const = default;
};

struct LimitsReading {
    /// Points towards the next penalty, of so many. Of 0 where nobody counts them
    double points = 0.0;
    int of = 0;
    /// Quarter points, not whole strikes
    bool quarters = false;
    /// Times that it broke the rules
    int strikes = 0;
    /// s, so far
    double penalty = 0.0;

    struct Pending {
        enum class Stage { Off, Judging, GiveBack };
        Stage stage = Stage::Off;
        /// s
        std::optional<double> gained{};
        /// The place to drop back to
        std::optional<std::size_t> place{};
        /// Of what it owes, 0 to 1; for a place, of the time that is left
        double progress = 0.0;
        /// s
        double left = 0.0;

        bool operator==(const Pending&) const = default;
    };
    std::optional<Pending> pending{};
    std::shared_ptr<const LimitsCall> call{};

    bool operator==(const LimitsReading&) const = default;
};

/// Outside a race, a lap on which all four wheels leave the track doesn't count. In a race the car is judged
/// once it is back: who gained by it has some seconds to give that back, or gets points. A place counts only
/// if it was taken from a car that races, and not by one that was pushed off. A barrier costs the lap, and in
/// a race a point for every few seconds along it. A cut course costs more time than it saved, up to a limit.
///
/// Left out: the web's frames that take too long.
class TrackLimits {
public:
    /// Time from one place of the lap forwards to another on a lap to compare with (s), if there is one
    using Compare = std::function<std::optional<double>(double from, double to)>;
    explicit TrackLimits(double length, Compare compare = {})
        : length_(length), compare_(std::move(compare)) {}

    /// Everything from the start
    /// @param rules of a race; none outside one
    void reset(std::optional<LimitsRules> rules = {});

    struct Verdict {
        enum class Kind { Warning, Penalty, Cleared, LapDeleted, NoAdvantage, Disqualified };
        Kind kind = Kind::Warning;
        /// It was driven on this lap
        int lap = 1;

        /// It costs that lap
        bool costsLap() const { return kind != Kind::Cleared && kind != Kind::NoAdvantage; }
    };
    /// The car was put elsewhere since the last `watch`, as by a tow: that is no short cut. (The web forgets
    /// this on a circuit without a pit lane, and may add 10 s to the tow.)
    void moved() { lastS_.reset(); }
    /// The car goes back to an earlier moment (the web's `noteFlashback`). Its lap is gone, which the caller
    /// sees to: this says so. Outside a race the next lap goes too, or a lap could begin with what it had
    /// gained
    struct Back {
        double seconds = 0.0;
        /// Over the line, to an earlier lap or to before the first
        bool overLine = false;
        /// To past the last corner
        bool lastCorner = false;
    };
    void goBack(const Back& back);
    /// After the car's own step
    std::optional<Verdict> watch(const LimitsFrame& frame);

    bool inRace() const { return rules_.has_value(); }
    bool classic() const { return rules_ && rules_->scoring == LimitsRules::Scoring::Classic; }
    /// Not decided yet: a lap that ends now doesn't count
    bool undecided() const { return away_.has_value(); }
    /// s to add to its race
    double penalty() const { return penalty_; }
    bool disqualified() const { return disqualified_; }
    LimitsReading reading() const;

private:
    using Stage = LimitsReading::Pending::Stage;
    enum class Reason { Overtook, Cut, DidNotLift, Wall, Gained };
    /// Off the track, until that is decided
    struct Away {
        /// When it left
        double began = 0.0;
        int lap = 1;
        double off = 0.0;
        double back = 0.0;
        std::optional<double> behindBest;
        std::optional<std::size_t> position;
        /// Who was before it, if that is known
        std::optional<std::vector<std::size_t>> before{};
        /// Another car touched it just before, or while it was off
        bool pushed = false;
        double leastThrottle = 0.0;
        double mostBrake = 0.0;
        bool inside = false;
        Stage stage = Stage::Off;
        double settles = 0.0;
        Reason reason = Reason::Gained;
        std::optional<double> gained{};
        /// To be as far behind the best lap again
        std::optional<double> until{};
        std::optional<std::size_t> giveBack{};
        /// To these cars, if they are known
        std::optional<std::vector<std::size_t>> owedTo{};
        double owes = 0.0;
        double done = 0.0;
        double left = 0.0;
        int places = 0;
        // For its points
        double throttle = 0.0;
        bool braked = false;
        double bends = 0.0;
        /// None after it was put back to an earlier moment, and then its way isn't measured any more
        std::optional<double> lastS{};
        bool followed = true;
        double leftAt = 0.0;
        double backAt = 0.0;
        /// The road's inside edge and the car's own way since it left the track (m)
        double inner = 0.0;
        double driven = 0.0;
        double x = 0.0;
        double z = 0.0;
        double shorter = 0.0;
        double points = 0.0;
    };
    struct Spot {
        double s = 0.0;
        double at = 0.0;
    };
    using Judged = std::optional<Verdict>;

    /// Places taken from cars that race, and which cars those are, if that is known
    struct Taken {
        std::size_t places = 0;
        std::optional<std::vector<std::size_t>> from{};
    };
    static Taken takenBy(const Away& away, const LimitsFrame& f);

    bool touchesWall(const LimitsFrame& f);
    bool lapStarts(const LimitsFrame& f);
    bool cutsCourse(const LimitsFrame& f);
    Verdict cutPenalty(const LimitsFrame& f);
    Judged outsideRace(const LimitsFrame& f, bool started, bool touched);
    Judged wallInRace(const LimitsFrame& f, bool started, bool touched);
    Judged off(const LimitsFrame& f);
    Judged judge(const LimitsFrame& f);
    Judged givesBack(const LimitsFrame& f);
    Verdict close(Verdict::Kind kind);
    Verdict big(double seconds, double shorter, std::optional<double> gained);
    Verdict strike(Reason reason);
    Verdict charge(Reason reason, int lap, double points, int places = 0);
    void say(LimitsCall::Kind kind, std::string text, std::string detail, bool wall = false);

    double length_;
    Compare compare_;
    std::optional<LimitsRules> rules_;
    double now_ = 0.0;
    bool judged_ = true;

    double points_ = 0.0;
    /// Penalties for points so far, and the last one that was warned of
    int steps_ = 0;
    std::optional<int> warned_;
    bool disqualified_ = false;
    int strikes_ = 0;
    double penalty_ = 0.0;

    // On the track last: its place, and who was before it
    std::optional<std::size_t> position_;
    std::optional<std::vector<std::size_t>> before_;
    /// When another car touched it last
    std::optional<double> touchedAt_;
    std::optional<Away> away_;
    /// m along the lap in the last frame
    double moved_ = 0.0;

    bool wasOff_ = false;
    /// The next lap doesn't count either, for a barrier
    bool nextLap_ = false;
    bool nextForWall_ = false;
    /// When that was decided
    double nextLapAt_ = 0.0;
    std::optional<int> lap_;
    double lapTime_ = 0.0;

    std::optional<double> lastS_;
    CutWatch cuts_;
    std::optional<Spot> onRoad_;
    /// Where the car left the road for a cut that isn't paid yet
    std::optional<Spot> cutFrom_;
    /// And when that was noticed
    double cutAt_ = 0.0;
    bool afterCut_ = false;

    std::optional<double> wall_;
    /// When it touched one, in the last seconds
    std::deque<double> touches_;
    bool onWall_ = false;
    bool touchesNow_ = false;
    /// When riding along it last cost a point, and on which lap: none if this contact hasn't cost one yet
    double struckAt_ = 0.0;
    std::optional<int> struckLap_;

    std::shared_ptr<const LimitsCall> call_;
    double calledAt_ = 0.0;
};

} // namespace lcd
