#pragma once

#include "net/room.hpp"
#include "net/room_race.hpp"
#include "net/shared_road.hpp"
#include "sim/drive_state.hpp"
#include "sim/room_computers.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace lcd::net {

/// Runs a room's qualifying and races on one of its computers: hears what the room says of them, follows this
/// player's car and the others', and tells the room (what the web's `LibreCorsaSimulator.tsx` and
/// `drive-session.ts` do between a room and a `MultiplayerRace`)
class RaceDesk {
public:
    explicit RaceDesk(Room& room);

    /// The circuit that is driven, which has to live as long; or none
    /// @param pitLane it has one to stop in
    void setRoad(const Track* track, std::string trackId, bool pitLane = false);

    // ---- For the player's car to do ----

    /// To the grid, or back into a race
    struct Begins {
        std::uint64_t run = 0;
        std::size_t slot = 0;
        std::size_t cars = 1;
        bool rolling = false;
        /// The host says whether starts are by hand, or each driver does
        std::optional<bool> manualStart;
        RoomRules rules;
        std::string carClass;
        /// `OwnRace::Start::backAt`
        std::optional<double> backAt;
        /// Of every car
        int stops = 0;
        /// The host's: the computer's drivers, for its computer to run
        struct Computers {
            /// Each one's on the grid, 0 for the front
            std::vector<std::size_t> places;
            double skill = 0.0;
            Collisions collisions = Collisions::On;
            int laps = 1;
            int minutes = 0;
            int stops = 0;
        };
        std::optional<Computers> computers;
        /// The host only watches, and its computer drives those
        bool outside = false;
    };
    /// To a flying start: qualifying is on
    struct Qualifies {};
    /// It isn't in a race any more
    struct Leaves {};
    /// To its box, by race control's word; where there is none it stands still where it is
    struct ToPits {};
    using Order = std::variant<Begins, Qualifies, Leaves, ToPits>;
    std::vector<Order> orders() { return std::exchange(orders_, {}); }

    // ---- As time goes by ----

    void take(const RoomNews& news);
    struct Own {
        const DriveState& car;
        /// Its laps count for nothing in qualifying
        bool autopilot = false;
        /// Its own racing speed where it is (m/s), as far as known
        std::optional<double> usual{};
    };
    /// Once a picture, before the room's `frame`
    /// @param now of the room's clock (ms)
    void follow(double now, const Own* own);
    /// After it
    /// @param packet what this car just told the others, if it did
    void see(std::span<const RemoteCar* const> cars, const CarPacket* packet = nullptr);
    /// How fast another car races there itself (m/s), for the yellow flag: by its model's name
    void setUsual(std::function<std::optional<double>(const std::string& vehicle, double s)> usual) {
        usual_ = std::move(usual);
    }
    /// One of the computer's drivers, run here: for race control
    void heard(const CarPacket& packet);
    /// This player's car touched another's, or one of the computer's touched somebody's
    void touched(const std::string& own, const std::string& other, double closing);

    // ---- The computer's drivers, on the host's computer ----

    /// Those that this computer runs in the race it drives, in the order of `Begins::Computers`
    const std::vector<RoomDriver>& computers() const { return computers_; }
    /// The number of that start, as the drive's readings carry it
    std::uint64_t run() const { return run_; }
    /// After `see`: their finishes go into the book, and who is out is told to all
    void report(std::span<const RoomComputers::Reading> readings);
    /// They don't drive in the qualifying: their laps wait for one by the autopilot in this car
    bool wantsUsualLap() const;
    /// @param lap as the weather makes it now (ms)
    void takeUsualLap(double lap);

    // ---- What the others hear and may do ----

    /// For this car's packet; none where it is in no race
    std::optional<RaceProgress> progress(const DriveState& car) const;
    std::optional<SharedRoad::Rules::Race> rules();
    /// Under the lights, or before them
    bool heldOnGrid() const;
    /// A race is on without this player: their car isn't shown to the others
    bool hidden() const { return race_ && race_->watches(); }

    // ---- For the drive and the screens ----

    /// None outside one
    const RoomRace* race() const { return race_ ? &*race_ : nullptr; }
    /// It is on, and this player has a car in it
    bool drives() const { return race_ && !race_->watches(); }
    /// As it is to be shown, its cars numbered as `RoomRace::drivers`; none before the car is on the grid.
    /// Another one some twenty times a second, or when something happens
    const std::shared_ptr<const RaceState>& state() const { return shown_; }
    /// By the clock of `follow` (ms); none before the host's is known
    std::optional<double> lightsAt() const;
    std::optional<double> startsAt() const;
    std::optional<QualifyingReading> qualifying() const { return reading_; }

    // ---- What the player does ----

    /// As the race's director: about a driver, or a message to all
    /// @returns whether it can be done now
    bool direct(const std::string& peer, const DirectorOrder& order);
    bool wave(const FlagOrder& order);
    /// Out of the race. A host who has finished goes alone while the others still race; before that it ends
    /// for all
    void leave();

private:
    void begin(const RaceStart& start);
    void order(std::optional<double> backAt);
    void drop();
    void send(RoomRace& race);
    void follow(const DriveState& car);
    void time(const Own* own);
    void tellPresent(RoomRace& race) const;
    /// This player's, or the one that the host still keeps
    RoomRace* raceOf(std::string_view id);
    std::vector<RoadYellow::Car> onRoad(std::span<const RemoteCar* const> cars) const;
    bool isJudged() const;

    Room& room_;
    const Track* track_ = nullptr;
    std::string trackId_;
    bool pitLane_ = false;
    std::vector<Order> orders_;
    double now_ = 0.0;

    std::optional<RoomRace> race_;
    /// This player has left it; the host still keeps its result
    std::optional<RoomRace> kept_;
    std::uint64_t run_ = 0;
    /// The car is where the order put it
    bool placed_ = false;
    std::size_t calls_ = 0;
    /// As it was sent to its box: how often it had been put somewhere
    std::optional<std::uint64_t> goesFrom_;
    std::uint64_t placements_ = 0;
    std::optional<double> ownUsual_;
    std::function<std::optional<double>(const std::string&, double)> usual_;
    /// When each pair was last reported (ms)
    std::map<std::pair<std::string, std::string>, double> touches_;
    int spoilt_ = 0;
    std::vector<RoomDriver> computers_;
    /// Whose finish or end has been told
    std::vector<bool> reported_;
    std::shared_ptr<const RaceState> shown_;
    double shownAt_ = 0.0;

    struct Session {
        RoomSession room;
        /// The lap that was last looked at
        int lap = 0;
        std::optional<double> best;
        /// The computer's drivers have their laps
        bool computersTimed = false;
    };
    std::optional<Session> session_;
    std::optional<QualifyingReading> reading_;
};

} // namespace lcd::net
