#pragma once

#include "net/room.hpp"
#include "net/room_race.hpp"
#include "net/shared_road.hpp"
#include "sim/drive_state.hpp"
#include "sim/room_computers.hpp"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <variant>
#include <vector>

namespace lcd::net {

/// Runs a room's qualifying and races on one of its computers: hears what the room says of them, follows this
/// player's car and the others', and tells the room (what the web's `LibreCorsaSimulator.tsx` and
/// `drive-session.ts` do between a room and a `MultiplayerRace`)
class RaceDesk {
public:
    explicit RaceDesk(Room& room) : room_(room) {}

    /// The circuit that is driven, which has to live as long; or none
    void setRoad(const Track* track, std::string trackId);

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
    };
    /// To a flying start: qualifying is on
    struct Qualifies {};
    /// It isn't in a race any more
    struct Leaves {};
    using Order = std::variant<Begins, Qualifies, Leaves>;
    std::vector<Order> orders() { return std::exchange(orders_, {}); }

    // ---- As time goes by ----

    void take(const RoomNews& news);
    struct Own {
        const DriveState& car;
        /// Its laps count for nothing in qualifying
        bool autopilot = false;
    };
    /// Once a picture, before the room's `frame`
    /// @param now of the room's clock (ms)
    void follow(double now, const Own* own);
    /// After it
    void see(std::span<const RemoteCar* const> cars);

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

    Room& room_;
    const Track* track_ = nullptr;
    std::string trackId_;
    std::vector<Order> orders_;
    double now_ = 0.0;

    std::optional<RoomRace> race_;
    /// This player has left it; the host still keeps its result
    std::optional<RoomRace> kept_;
    std::uint64_t run_ = 0;
    /// The car is where the order put it
    bool placed_ = false;
    std::size_t calls_ = 0;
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
