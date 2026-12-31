#pragma once

#include "net/car_packet.hpp"
#include "net/messages.hpp"
#include "net/remote_cars.hpp"
#include "net/result_book.hpp"
#include "sim/flags.hpp"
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
/// itself, and the host the result (the web's `MultiplayerRace`).
///
/// Left out: race control and its director, required stops (11.10)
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
    /// Of a race over a time, once that is up
    const std::optional<int>& lastLap() const { return lastLap_; }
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

    /// This computer is the host's: it keeps the result
    void keepBook();
    bool keepsBook() const { return book_.has_value(); }
    /// A finish that came to the host
    void takeFinish(const std::string& peer, const Finished& finish);
    /// A car that can't go on, by the host's word
    void retireRival(const std::string& peer);
    /// The host has stepped out, and the others go on
    /// @returns whether there is still something to do
    bool keepBook(double now, std::span<const RemoteCar* const> cars, const Project& project);
    void take(const Result& result);
    /// What has to be sent since the last time: a guest's finish to the host, the host's result to everybody
    using Letter = std::variant<Finished, Result>;
    std::vector<Letter> letters() { return std::exchange(letters_, {}); }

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
        bool inPits = false;
        /// Raises no flag: off the track, a danger, silent
        bool exempt = false;
        CompoundSlot tyres = CompoundSlot::Soft;
        std::optional<int> lapsAtTimeUp;
        /// As seen from here, when the time was up
        std::optional<int> seenAtTimeUp;
    };

    Rival* rival(std::string_view peer);
    const Rival* rival(std::string_view peer) const;
    Clock clockAt(double now) const;
    double lapsToRun();
    /// The most laps that anybody runs
    int mostLaps() const;
    bool onOpeningLap(double distance) const;
    std::vector<Racer> field() const;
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
    std::set<std::string, std::less<>> ghosts_;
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

    /// Until when each is shown
    std::vector<std::pair<double, RaceCall>> said_;
    std::uint64_t calls_ = 0;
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
