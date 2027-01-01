#pragma once

#include "net/car_packet.hpp"
#include "net/messages.hpp"
#include "net/remote_cars.hpp"
#include "net/result_book.hpp"
#include "net/steward/race_calls.hpp"
#include "net/steward/race_control.hpp"
#include "net/steward/race_flags.hpp"
#include "net/steward/road_yellow.hpp"
#include "sim/flags.hpp"
#include "sim/flap_race.hpp"
#include "sim/lap_clock.hpp"
#include "sim/online_contact.hpp"
#include "sim/race.hpp"
#include "sim/race_order.hpp"
#include "sim/race_timing.hpp"

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace lcd::net {

/// Another car's laps, from what it says of itself: its distance and its last lap (the web's `lap-log.ts`)
class LapLog {
public:
    /// @param laps it has done, by its distance
    /// @param now seconds since the start
    void note(int laps, std::optional<double> last, double now);
    /// The laps done so far (ms); none for one whose time never came
    std::vector<std::optional<double>> laps(int done) const;

private:
    void book(int lap, std::optional<double> time) { times_.try_emplace(lap, time); }

    bool heard_ = false;
    int done_ = 0;
    std::optional<double> last_;
    struct Waits {
        int lap = 0;
        double since = 0.0;
        std::optional<double> before;
    };
    std::optional<Waits> waits_;
    std::map<int, std::optional<double>> times_;
};

/// A race in a room as one of its computers sees it. Everybody goes by the host's clock: the lights, the time
/// of the race. Each counts its own laps and says how far it is; from that each works out the order for
/// itself, and the host the result; the host runs its race control too (the web's `MultiplayerRace`)
class RoomRace {
public:
    struct Driver {
        std::string peer;
        std::string name;
        std::string code;
        std::string colour;
    };
    /// @param lap its length (m)
    /// @param own this player, on the grid or watching
    /// @param roster everybody in the room
    /// @param watches this player's car isn't in it, although the grid may have a place for it
    RoomRace(RaceStart start, double lap, Driver own, const std::vector<Driver>& roster,
             bool watches = false);

    // ---- The clock ----

    struct Clock {
        enum class Phase { Grid, Lights, Racing };
        Phase phase = Phase::Grid;
        /// Red ones, of five
        int lights = 0;
        /// To the first of them (s)
        double toLights = 0.0;
        /// Seconds since the start
        double now = 0.0;
    };
    /// Once a picture. It never goes back, as the host's clock may when it is measured anew
    /// @param now the host's (ms)
    const Clock& tick(double now);
    const Clock& clock() const { return clock_; }
    /// When the race begins, by the host's clock (ms)
    double startsAt() const { return startsAt_; }
    bool isUnderWay(double now) const { return now >= startsAt_; }

    // ---- This player's car ----

    bool watches() const { return watches_; }
    /// Its place on the grid, 0 for the front
    std::size_t slot() const;
    /// It stands on its place there
    void lineUp(double s) { laps_.start(s); }
    /// It rolls towards the start, this fast (m/s)
    void rollUp(double pace, std::optional<double> pitLimit);
    struct Own {
        /// Along the lap (m)
        double s = 0.0;
        /// m/s
        double speed = 0.0;
        bool inPits = false;
        CompoundSlot tyres = CompoundSlot::Soft;
        // By its own track limits, start and speeding in the pits
        double penalty = 0.0;
        bool disqualified = false;
        int strikes = 0;
        int stops = 0;
    };
    /// Once a picture, after `tick`: laps, order, flags and result as they are now. Cars are numbered as
    /// `drivers`
    /// @param own is of no use from one who watches
    const RaceState& drive(const Own& own);
    /// m/s
    double speed() const { return me_.speed; }
    /// As the last `drive` left it
    const RaceState& state() const { return state_; }
    /// The lap being driven doesn't count
    void spoilLap() { laps_.spoil(); }
    /// Its driver gives up, or the car can
    bool retire(OutReason why);
    bool hasRetired() const { return retired_.has_value(); }
    bool hasFinished() const { return laps_.finishedAt().has_value(); }
    /// Somebody has
    bool flagIsOut() const;
    /// Of a race over a time, once that is up; or of one that its director ended
    std::optional<int> lastLap() const;
    /// What it says with each packet
    RaceProgress progress() const;
    /// For the player alone: shown for some seconds
    void say(RaceCall call);

    // ---- The others ----

    /// Who is in the room now, and which of the computer's drivers can't go on
    void setPresent(const std::vector<std::string>& peers, const std::vector<std::string>& out = {});
    /// Where they are drawn now. Once a picture
    /// @param project a place to metres along the lap, near a guess of them
    using Project = std::function<double(const Vector3& place, double near)>;
    void see(std::span<const RemoteCar* const> cars, const Project& project);
    /// No truce is between this player and that one
    bool opensTo(const std::string& peer);

    // ---- The result ----

    struct Keeps {
        /// The circuit has one to stop in
        bool pitLane = false;
        /// Race control says nothing to them: the computer's drivers
        std::vector<std::string> exempt{};
    };
    /// This computer is the host's: it keeps the result, and race control
    void keepBook(const Keeps& keeps);
    bool keepsBook() const { return book_.has_value(); }
    /// A finish that came to the host
    void takeFinish(const std::string& peer, const Finished& finish);
    /// A car that can't go on, by the host's word
    void retireRival(const std::string& peer);
    /// The host has stepped out, and the others go on
    /// @param now the host's (ms)
    /// @returns whether there is still something to do
    bool keepBook(double now, std::span<const RemoteCar* const> cars, const Project& project);
    void take(const Result& result);
    /// What has to be sent since the last time: a guest's finish and its breaches of a flag to the host, the
    /// host's result and its race control's calls to everybody
    using Letter = std::variant<Finished, Result, Called, FlagBroken>;
    std::vector<Letter> letters() { return std::exchange(letters_, {}); }

    // ---- Race control, for everybody ----

    /// @param replay made before this computer came
    void takeCall(const Call& call, bool replay);
    /// The one that the race's director shows
    void setFlag(const std::optional<RaceFlagShown>& flag);
    const std::optional<RaceFlagShown>& flag() const { return flags_.flag(); }
    /// The one that computer's drivers keep to
    bool safetyCarIsOut() const;
    /// Once a picture, after `drive`: this player's car under that flag, and who is in trouble ahead of it
    /// @param own its racing speed there (km/h)
    /// @param first where the grid begins, past the line (m)
    /// @param others where they are on the road
    void watchFlags(double own, double first, std::span<const RoadYellow::Car> others);
    /// This player's car has to go to its box: told once
    bool goesToPits() { return calls_.takeToPits(); }
    /// It stands there, or where it was if there is none
    void putBack(double s);
    /// As the order was last shown
    std::vector<std::string> runningOrder() const;
    /// All that was called, and what a director may still take back
    const RaceCalls& calls() const { return calls_; }
    /// To serve by car, with the laps that are left for it; those only the host knows
    struct Owes {
        Call call;
        std::optional<int> laps;
    };
    std::vector<Owes> toServe() const;

    // ---- And what its host does for it ----

    bool hasSteward() const { return control_ && control_->steward() != nullptr; }
    // Times are the host's (ms)
    void hear(const std::string& peer, const CarPacket& packet, double arrival);
    void touched(const std::string& from, const std::string& other, double at, double closing, double now);
    /// Once a picture, after all of that
    void judge(double now);
    /// @returns whether it can be done
    bool direct(const std::string& peer, const DirectorOrder& order);
    /// @returns the flag to show from now on; none where that changes nothing
    std::optional<RaceFlagShown> wave(const FlagOrder& order);
    /// A guest's own computer found it
    void takeBreach(const std::string& peer, const FlagBroken& breach);

    // ---- Back after this program had ended ----

    /// The race goes on, with a place for this car: it stays off the road until the host tells how it stood
    void beginReturn();
    bool isReturning() const { return return_ == Return::Asked || return_ == Return::Told; }
    void takeRecord(const RejoinRecord& record);
    /// Once it was told
    const std::optional<RejoinRecord>& record() const { return record_; }
    /// It stands in its box, or where else it goes on from
    void goOn(double s);
    /// The host's: how a car stood. None for one that can't come back
    std::optional<RejoinRecord> recordOf(const std::string& peer);

    // ---- To be shown ----

    /// This player first, even one who watches, then the others in the order in which they came. With a code
    /// of its own for each
    std::vector<Driver> drivers() const;
    const RaceStart& start() const { return start_; }

private:
    struct Rival {
        Driver driver;
        Racer racer;
        LapLog log;
        /// It has said something of this race
        bool heard = false;
        /// For the last time (s)
        double heardAt = 0.0;
        bool inPits = false;
        /// Raises no flag: off the track, a danger, silent
        bool exempt = false;
        /// Nobody knows well where it is
        bool silent = false;
        CompoundSlot tyres = CompoundSlot::Soft;
        std::optional<int> lapsAtTimeUp;
        /// As seen from here, when the time was up
        std::optional<int> seenAtTimeUp;
    };

    Rival* rival(std::string_view peer);
    const Rival* rival(std::string_view peer) const;
    Clock clockAt(double now) const;
    double lapsToRun();
    double lapsUnflagged();
    /// The most laps that anybody runs
    int mostLaps() const;
    bool onOpeningLap(double distance) const;
    std::vector<Racer> field() const;
    /// The player would, at a detection point
    /// How long the car ahead on the road was here before (s)
    std::optional<double> gapOnRoad() const;
    bool earnsFlaps(std::optional<double> gap) const;
    void judgeBlue(const std::vector<Racer>& field);
    void judgeFormation(const std::vector<Racer>& ordered);
    void reportFinish();
    void publish();
    std::vector<RaceResult> official(const std::vector<Racer>& field) const;
    std::vector<RaceCall> callsNow();
    std::optional<RaceCall> truceCall();
    void close(const std::vector<Racer>& ordered);
    void order(const std::vector<Racer>& ordered);
    int lapAt(double distance) const;
    int lapsDone(double distance) const;
    bool isOut(const Rival& rival) const { return rival.racer.out || calls_.isOut(rival.driver.peer); }
    void tell(const Call& call);
    /// The pits, as far as the host knows
    void watchPits(double seconds);
    /// What race control has called goes into the book
    void count();
    void breaks(std::string_view why, RaceFault fault, std::optional<std::size_t> other);
    void announce(const RaceFlagShown& flag);
    void showFlags();

    const RaceStart start_;
    const double lap_;
    const Driver own_;
    const bool watches_;
    double startsAt_ = 0.0;
    /// Of a race over a time (s)
    std::optional<double> limit_;

    Clock clock_;
    bool ticked_ = false;
    LapClock laps_;
    Own me_;
    RaceState state_;
    std::optional<OutReason> retired_;
    std::vector<Rival> rivals_;
    std::set<std::string, std::less<>> present_;
    std::set<std::string, std::less<>> wrecked_;
    /// Through whom everybody drives all race long
    LappedPairs lapped_;
    bool timeUpSeen_ = false;
    std::optional<int> lastLap_;

    std::optional<Formation> formation_;
    double formsFor_ = 0.0;
    SplitTimer splits_;
    PlayerSplits playerSplits_;
    BlueFlags blue_;
    std::optional<double> blueAt_;

    std::optional<ResultBook> book_;
    std::optional<Result> result_;
    /// Closed by this computer alone, where no result ever came
    std::vector<RaceResult> closed_;
    std::vector<Letter> letters_;
    std::optional<Finished> finish_;
    std::optional<double> finishSent_;
    int finishSends_ = 0;

    enum class Return { None, Asked, Told, Done };
    Return return_ = Return::None;
    std::optional<RejoinRecord> record_;
    double carried_ = 0.0;

    RaceCalls calls_;
    std::optional<RaceControl> control_;
    std::optional<double> servedAt_;
    /// As the host told it to a car that came back: `RaceCalls::setBefore`
    std::map<int, int> serveBefore_;
    FlagJudge flags_;
    FlagPasses passes_;
    RoadYellow yellow_;
    std::optional<double> flaggedAt_;
    /// The chequered flag came out early, for that lap
    std::optional<int> flagLap_;

    /// Until when each is shown
    std::vector<std::pair<double, RaceCall>> said_;
    std::uint64_t sayings_ = 0;
    bool inTruce_ = false;
    std::optional<double> truceOver_;
};

/// How far a car is in its race: where it is drawn, not where its last packet had it (m)
/// @param s where that is along the lap
double raceDistance(const RemoteCar& car, double s, double lap);

/// The same race with other numbers for its cars
/// @param numbers by those it has
RaceState renumbered(RaceState race, std::span<const std::size_t> numbers);

} // namespace lcd::net
