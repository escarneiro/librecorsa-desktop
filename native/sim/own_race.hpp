#pragma once

#include "sim/car_damage.hpp"
#include "sim/online_cars.hpp"
#include "sim/race.hpp"
#include "sim/race_incidents.hpp"
#include "sim/race_start.hpp"
#include "sim/room_computers.hpp"
#include "sim/track_limits.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace lcd {

class DrivenCar;
class PitLane;

/// The player's own part of a race in a room: the car waits for the host's lights, and what its driver does
/// wrong at the start and in the pits costs time (what the web's `drive-session.ts` does with a
/// `MultiplayerRace`). The race itself is worked out elsewhere, once a picture
class OwnRace {
public:
    struct Start {
        /// A number for this start, which the readings carry
        std::uint64_t run = 0;
        /// On the grid, 0 for the front
        std::size_t slot = 0;
        std::size_t cars = 1;
        bool rolling = false;
        /// The driver holds the car at the lights by the clutch
        bool byHand = false;
        /// Mistakes cost time
        bool penalties = true;
        /// That each car has to make in the pits
        int stops = 0;
        LimitsRules limits{};
        DamageLevel damage = DamageLevel::Off;
        /// Back in a race that goes on: from the car's box, or without a pit lane from here on the lap (m)
        std::optional<double> backAt{};
        /// On the host's computer, with the room's rules: the computer's drivers, all in such a car. The
        /// host's own `slot`, `cars` and `damage` are theirs too
        struct Computers {
            RoomComputers::Start start;
            CarData car;
        };
        std::shared_ptr<const Computers> computers{};
        /// The host only watches: its car stands aside, and its computer drives the others
        bool outside = false;
    };
    /// Once a picture. Moments are by the drive's clock (s)
    struct Now {
        /// The first red light, and the start; none before the host's clock is known
        std::optional<double> lights{};
        std::optional<double> starts{};
        /// As it is to be shown
        std::shared_ptr<const RaceState> race{};
        /// For this car: the flag, or out
        bool over = false;
        bool out = false;
        // For the computer's drivers: somebody has taken the flag; after so many laps it ends, if that is
        // another number than at the start; the player's car lets all others through
        bool flag = false;
        std::optional<int> lastLap{};
        bool lets = false;
        /// The race director's virtual safety car is out
        bool safetyCar = false;
    };
    struct Reading {
        std::uint64_t run = 0;
        bool started = false;
        /// By its driver's mistakes and track limits (s)
        double penalty = 0.0;
        bool disqualified = false;
        int strikes = 0;
        /// Laps that don't count, so far
        int spoilt = 0;
        /// What was called, the oldest first
        std::vector<RaceCall> calls;
    };

    explicit OwnRace(const Start& start);
    const Start& start() const { return start_; }
    void set(Now now) { now_ = std::move(now); }
    const Now& now() const { return now_; }

    /// Puts the car where it starts
    /// @param lane the circuit's, if it has one
    void place(DrivenCar& car, const PitLane* lane) const;
    /// Before each step of the car
    /// @param moment of the step
    void step(double moment);
    /// What that race says of the wings' flaps, before each step of the car
    void judgeFlaps(DrivenCar& car) const;
    /// The car makes no step: it waits for the lights
    bool waits() const { return !started_ && !holds(); }
    /// But with its engine running, for its driver to let go of (`DrivenCar::heldOnGrid`)
    bool holds() const { return lit_ && start_.byHand && !start_.rolling; }
    bool started() const { return started_; }
    /// Before a rolling start's green flag (m/s)
    std::optional<double> formationPace() const;
    /// What the computer's drivers have to know of it at that moment
    /// @param away nobody drives the player's car
    RoomComputers::Now forComputers(double moment, bool away) const;
    /// Still on its way to the flag
    bool races() const { return started_ && !now_.over && !now_.out; }

    /// After it
    void judge(double seconds, const DrivenCar& car, double lapLength, const LaunchPedals& pedals);
    void speeding(double limit);
    void spoil() { spoilt_++; }
    Reading reading(const LimitsReading& limits, double limitsPenalty, bool disqualified) const;
    /// What only this side knows is put into the race that is shown
    void complete(RaceState& race) const;

private:
    void costs(double seconds, RaceFault why, double limit = 0.0);

    Start start_;
    Now now_;
    bool started_ = false;
    /// The lights are on
    bool lit_ = false;
    JumpWatch jump_;
    bool jumpWaits_ = false;
    ReactionWatch reaction_;
    FormationWatch tooFast_;
    double startPenalty_ = 0.0;
    double penalty_ = 0.0;
    int spoilt_ = 0;
    std::vector<RaceCall> calls_;
};

/// The others in a room's race, for the track limits
/// @param seen those on the circuit: in the race each has the number of its seat, one less than its id
std::vector<LimitsRival> rivalsIn(const RaceState& race, std::span<const OnlineCar> seen);

} // namespace lcd
