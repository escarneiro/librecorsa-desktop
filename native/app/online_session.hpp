#pragma once

#include "net/race_desk.hpp"
#include "net/room.hpp"
#include "net/room_connection.hpp"
#include "net/shared_road.hpp"
#include "net/watch_focus.hpp"
#include "net/wire.hpp"
#include "sim/drive_thread.hpp"

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lcd {

struct LoadedCar;
struct PlayerSettings;

/// A room that this program is in, and the road it shares with the others there. All of it goes on once a
/// picture, or often enough without one (`SceneControls`)
class OnlineSession {
public:
    using Clock = DriveThread::Clock;

    /// What to go into
    struct Wish {
        /// Of a room server ("wss://.../api")
        std::string server = {};
        /// Of the host's choice, or empty for a new one
        std::string code = {};
        std::string password = {};
        bool hosts = false;
        /// To see its races, not to drive in them
        bool watches = false;
        /// Without a server: this player's offer is to be made (`hosts`), or the other's is this
        bool byHand = false;
        std::string offer = {};
        /// The player's own, for networks that let nobody through
        std::optional<net::IceServer> relay = {};
        /// What the last room of one's own was like
        std::optional<net::Room::Kept> kept = {};
    };
    /// Whether this program was built with what it takes
    static bool possible();
    /// For the self-test: the next rooms are on these networks, not on the real one
    static void setWires(std::function<std::unique_ptr<net::Wire>()> wires);
    /// @throws std::runtime_error when it wasn't
    explicit OnlineSession(const Wish& wish);
    /// For the self-test: no room, but these others on the road, for each picture anew (`pretend`)
    OnlineSession();
    void pretend(std::vector<net::RemoteCar> cars) { pretended_ = std::move(cars); }
    ~OnlineSession();

    /// The car and circuit that are driven from now on. They have to live as long, or until the next
    /// `setRoad`
    struct Driven {
        const Track& track;
        const CarData& car;
        std::string trackId;
        std::string carId;
        /// Its livery, by its place in the car's list, and how long that is
        std::size_t skin = 0;
        std::size_t skins = 1;
        /// The circuit has one to stop in
        bool pitLane = false;
    };
    void setRoad(const std::optional<Driven>& driven);
    /// The package that the circuit driven comes from, once its hash is known
    void setTrackMod(const std::optional<net::ModReference>& mod);
    void setDriver(const PlayerSettings& settings);
    /// Another livery
    void setSkin(std::size_t skin) { skin_ = skin; }

    struct Own {
        const DriveState& car;
        CarPose pose;
        double seconds = 0.0;
        bool parked = false;
        bool autopilot = false;
        /// Those of `DriveThread::computers`, good until the drive is next asked
        std::vector<DriveThread::Computer> computers{};
    };
    /// @param own none while this player isn't on the road
    void advance(Clock::time_point now, const std::optional<Own>& own,
                 const net::SharedRoad::ModelOf& modelOf, Ground& ground);

    net::Room& room() { return room_; }
    const net::Room& room() const { return room_; }
    /// What `RoomModel` has to know
    std::vector<net::RoomNews> news() { return std::exchange(news_, {}); }
    /// The room begins something on another circuit than the one that is driven: it goes on from there once
    /// that is the road. None for this one
    const std::optional<std::string>& wantedTrack() const { return wantedTrack_; }
    /// A room's race and its qualifying
    net::RaceDesk& desk() { return desk_; }
    const net::RaceDesk& desk() const { return desk_; }
    /// The host's: another race from the grid, for everybody
    void restartRace() { room_.restart(std::nullopt); }
    /// The host's: no more qualifying
    void endQualifying() { room_.startRace(); }
    /// Without a server
    void takeAnswerByHand(std::string_view answer) { room_.takeAnswerByHand(answer); }
    /// For trials: a room without a server, of one's own
    void offerByHand() { room_.offerByHand(); }
    /// For trials: as the host, this race begins once so many are in the room
    void raceBetween(std::size_t players, net::RoomSettings settings) {
        planned_ = {players, std::move(settings)};
    }

    /// A race numbers its cars up to this: the others' by their seats, those without one after them, and this
    /// player's the last. So nobody's number changes as somebody else comes
    static constexpr std::size_t kNumbers = 64;
    /// By `RoomRace::drivers`' order
    std::vector<std::size_t> numbers() const;
    /// The race for the drive, whose order for it `follow` last gave
    struct ForDrive {
        OwnRace::Now now;
        std::optional<Clock::time_point> lights;
        std::optional<Clock::time_point> starts;
    };
    std::optional<ForDrive> raceForDrive();

    /// This player sees what goes on, without a car in it: a spectator, or a host who runs the room's races
    /// from outside. In a race also who isn't on its grid
    bool watches() const;
    /// Whom they see, as they choose it
    net::WatchFocus& focus() { return focus_; }
    const net::WatchFocus& focus() const { return focus_; }
    /// The place in `road`'s seats of the one they see now
    std::optional<std::size_t> watched() const;

    /// None while nobody drives here
    const net::SharedRoad* road() const { return road_.get(); }
    /// As DriveThread::others, good until the next `advance`
    std::vector<std::optional<DriveThread::Other>> others() const;
    std::vector<bool> ghosts() const;
    /// Those who have or had a place among them
    std::size_t seats() const { return road_ ? road_->seats().size() : 0; }

private:
    double timeOf(Clock::time_point moment) const {
        return std::chrono::duration<double, std::milli>(moment - began_).count();
    }

    void hear();
    /// @returns whether it waits for its circuit
    bool holds(const net::RoomNews& news);
    /// To race control, as far as there is one
    void tellTouches(std::span<const RoomComputers::Reading> readings);
    /// Once, in the log
    void tellResult();
    std::optional<Clock::time_point> momentOf(std::optional<double> ms) const {
        if (!ms)
            return std::nullopt;
        return began_ +
               std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(*ms));
    }

    const Clock::time_point began_ = Clock::now();
    std::unique_ptr<net::Wire> wire_;
    std::optional<std::vector<net::RemoteCar>> pretended_;
    net::RoomConnection connection_;
    net::Room room_;
    net::Room::Driver driver_;
    net::RaceDesk desk_{room_};
    net::WatchFocus focus_;
    std::unique_ptr<net::SharedRoad> road_;
    std::optional<std::pair<std::size_t, net::RoomSettings>> planned_;
    /// The desk's race as it is numbered here
    std::shared_ptr<const RaceState> numbered_;
    std::shared_ptr<const RaceState> numberedFrom_;
    bool told_ = false;
    /// Of the computer's drivers with other players' cars, as far as they were told
    std::vector<std::uint64_t> touches_;
    std::vector<net::RoomNews> news_;
    /// The room's start that waits for its circuit
    std::optional<net::RoomNews> held_;
    std::optional<std::string> wantedTrack_;
    std::optional<net::ModReference> mod_;
    std::string trackId_;
    std::string carId_;
    std::string vehicle_;
    std::size_t skin_ = 0;
    std::size_t skins_ = 1;
};

} // namespace lcd
