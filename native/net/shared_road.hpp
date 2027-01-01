#pragma once

#include "content/replayed_car.hpp"
#include "net/computer_cars.hpp"
#include "net/messages.hpp"
#include "net/remote_cars.hpp"
#include "sim/drive_state.hpp"
#include "sim/online_cars.hpp"
#include "sim/online_contact.hpp"
#include "sim/own_pace.hpp"
#include "sim/track.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace lcd::net {

/// This player's car and the others' on one circuit: what this one says of itself, and what the others say as
/// the picture, the sound and the drive take cars. Each other player keeps a place of their own among them
/// (the web's `drive-session.ts` and `online-contacts.ts`)
class SharedRoad {
public:
    /// What a car looks like: the web's ids of its model and livery, "" for none told
    struct Look {
        std::string vehicle;
        std::string livery;

        bool operator==(const Look&) const = default;
    };
    struct Seat {
        /// Empty once they have left; another in a car of the same look may have it then
        std::string peer;
        Look look;
        CarInfo info;
        /// None while the car isn't on this circuit
        std::optional<DriveState> car;
        /// This player drives through it, or nothing has been heard of it for a while: drawn see-through
        bool ghost = false;
        bool computer = false;
        double rolled = 0.0;
        /// How far its flaps are open
        double flaps = 0.0;
        std::uint64_t touches = 0;
    };

    /// @param track has to live as long
    SharedRoad(const Track& track, const CarData& car, std::string trackId);

    /// This player's car at one moment
    struct Own {
        const DriveState& car;
        /// Where it is by now
        CarPose pose;
        /// By the clock of the room (ms), and since the last picture (s)
        double now = 0.0;
        double seconds = 0.0;
        /// Behind a menu or a replay: it stands there for the others
        bool parked = false;
        bool heldOnGrid = false;
        /// On the host's computer: the drivers it runs, whose cars `see` gets too (`seenAs`)
        std::span<const ComputerCar> computers{};
    };
    /// What it says of itself. Its driver and look are the caller's to add
    CarPacket tell(const Own& own);

    struct Rules {
        Collisions collisions = Collisions::On;
        struct Race {
            std::string id;
            bool racing = false;
            /// This player has finished
            bool finished = false;
            /// Whether no truce is between this player and that one
            std::function<bool(const RemoteCar&)> open;
            /// A driver's place on the grid, 0 for the front
            std::function<std::size_t(const std::string&)> slot{};
        };
        std::optional<Race> race;
    };
    /// Before `tell`, and for `see`
    void setRules(Rules rules);

    /// How a seat's car is built
    struct Built {
        ReplayedModel model;
        /// Its own, where it is that very car and not only one in its place
        const CarData* data = nullptr;
    };
    /// None while nothing of that look is there yet, and then it isn't seen or touched
    using ModelOf = std::function<std::optional<Built>(std::size_t seat)>;
    /// The others as the room has them now
    void see(const std::vector<const RemoteCar*>& cars, const Own& own, const ModelOf& modelOf,
             Ground& ground);

    const std::vector<Seat>& seats() const { return seats_; }
    /// Whom this player's car touched since the picture before, and how fast they closed (m/s)
    struct Touch {
        std::string peer;
        double speed = 0.0;
    };
    const std::optional<Touch>& touch() const { return touch_; }
    /// This player's own racing speed there (m/s), and that of a car of some model; none as far as nobody
    /// knows. The first time takes about 10 ms
    std::optional<double> usual(double s);
    std::optional<double> usualOf(const std::string& vehicle, double s);
    /// Goes up when somebody takes a seat, leaves one or changes their car
    std::uint64_t changes() const { return changes_; }
    /// For the drive
    const std::vector<OnlineCar>& forDrive() const { return drive_; }
    /// Why the others are let through, if they are
    OwnSafety::Why lets() const { return why_; }

private:
    std::size_t seatOf(const RemoteCar& car);
    /// Its size and weight, by its own data or by the model it says it is
    struct Kind {
        ContactBody body;
        /// None where it isn't known here
        std::shared_ptr<const CarData> car;
    };
    const Kind& kindOf(const Look& look, const CarData* data);
    bool inPits(const RemoteCar& car, Ground& ground) const;
    TouchVerdict judge(const RemoteCar& car, const GuardBody& own, bool pits);

    const Track& track_;
    const CarData car_;
    const std::string trackId_;
    Rules rules_;
    OwnSafety safety_;
    OwnSafety::Why why_ = OwnSafety::Why::None;
    std::optional<std::uint64_t> placements_;
    std::unique_ptr<OwnPace> pace_;
    // Of the race with `guarded_`'s id
    std::string guarded_;
    std::optional<ContactGuard> guard_;
    std::optional<ClearHold> hold_;

    std::vector<Seat> seats_;
    std::uint64_t changes_ = 0;
    std::vector<OnlineCar> drive_;
    std::map<std::string, Kind> kinds_;
    /// Where the others were last
    std::vector<GroundPoint> places_;
    std::uint64_t touched_ = 0;
    std::optional<Touch> touch_;
    /// By model; none for one that isn't known here
    std::map<std::string, std::unique_ptr<OwnPace>> paces_;
};

} // namespace lcd::net
