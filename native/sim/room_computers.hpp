#pragma once

#include "sim/car_damage.hpp"
#include "sim/computer_drivers.hpp"
#include "sim/online_cars.hpp"
#include "sim/online_contact.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace lcd {

/// The computer's drivers in a room's race, on the host's computer: they go by the race's own clock, race the
/// host's car and the other players' as they race anybody, and touch them by the room's rules. Against
/// another player's car only their own half of a touch is worked out here, as between two players (the web's
/// `room-ai.ts`)
class RoomComputers {
public:
    struct Start {
        std::uint32_t seed = 0;
        bool standing = true;
        // On the grid, 0 for the front: theirs, and the host's
        std::vector<std::size_t> places;
        std::size_t slot = 0;
        std::size_t cars = 1;
        double skill = kUsualSkill;
        DamageLevel damage = DamageLevel::Off;
        /// Cars touch each other at all, and from the start on
        bool touch = true;
        bool truce = false;
        /// A guess, where the race is over a time (min)
        int laps = 1;
        int minutes = 0;
        /// Those that each car has to make
        int stops = 0;
    };
    /// What the room's race says
    struct Now {
        bool racing = false;
        /// Since the start (s)
        double now = 0.0;
        /// Before a rolling start's green flag (m/s)
        std::optional<double> rolls{};
        /// Somebody has finished
        bool flag = false;
        /// It ends after so many laps, once that is known and not as it began
        std::optional<int> lastLap{};
        /// The race director's virtual safety car is out
        bool safetyCar = false;
        // Of the host's car: nobody drives it, it lets all through, its race is over
        bool away = false;
        bool lets = false;
        bool over = false;
    };

    /// @param field with a driver for each of `places`, which has to live as long
    RoomComputers(DriverField& field, const Track& track) : field_(field), track_(track) {}
    RoomComputers(const RoomComputers&) = delete;
    RoomComputers& operator=(const RoomComputers&) = delete;

    /// Puts them on the grid, where they wait
    /// @param host on it already
    void start(const Start& start, DrivenCar& host, Weather* weather);
    /// After the host's own step, if it made one
    /// @param others the other players' as they are now, `since` seconds after they were given
    void drive(double seconds, const Now& now, std::span<const OnlineCar> others, double since,
               Weather* weather);

    /// What the others are told of one of them, and the race's book
    struct Reading {
        double distance = 0.0;
        std::optional<double> finishedAt{};
        int finishLaps = 0;
        std::optional<double> best{};
        std::optional<double> last{};
        /// As a race over a time had its time up
        std::optional<int> lapsAtTimeUp{};
        bool out = false;
        /// No longer on the road
        bool removed = false;
        /// It lets all through: it stands about, is in the pits or out
        bool lets = false;
        bool inPits = false;
        /// Another player's car that it touched last (`ReplayCar::id`), how fast (m/s), and how many such
        /// touches there were
        int touched = 0;
        double touchSpeed = 0.0;
        std::uint64_t touches = 0;
    };
    Reading reading(std::size_t driver) const;
    /// What happened among them and with the host's car in the last `drive`
    std::span<const Incident> incidents() const {
        return now_.racing ? field_.incidents() : std::span<const Incident>();
    }
    /// How often each touched another player's car
    std::size_t touches() const { return touches_; }

private:
    bool lets(std::size_t driver) const;
    bool touchesHost(std::size_t driver);
    bool touchEachOther(std::size_t a, std::size_t b);
    void placeOthers(std::span<const OnlineCar> others, double since);
    void touchOthers(std::span<const OnlineCar> others, double since, double seconds);
    void lookAtOrder();
    bool inTruce(double distance) const;

    DriverField& field_;
    const Track& track_;
    Start start_;
    const DrivenCar* host_ = nullptr;
    Now now_;
    bool going_ = false;
    bool rolling_ = false;
    /// Since they last touched others (s)
    double untouched_ = 0.0;
    std::vector<bool> lets_;
    /// By their ids
    std::map<int, std::size_t> places_;
    ClearHold hold_;
    LappedPairs lapped_;
    std::size_t touches_ = 0;
    struct Touch {
        int car = 0;
        double speed = 0.0;
        std::uint64_t times = 0;
    };
    /// By driver, each one's last
    std::vector<Touch> touched_;
};

} // namespace lcd
