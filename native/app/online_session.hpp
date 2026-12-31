#pragma once

#include "net/room.hpp"
#include "net/room_connection.hpp"
#include "net/shared_road.hpp"
#include "net/wire.hpp"
#include "sim/drive_thread.hpp"

#include <chrono>
#include <memory>
#include <optional>
#include <string>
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
        std::string server;
        /// Of the host's choice, or empty for a new one
        std::string code;
        std::string password;
        bool hosts = false;
    };
    /// Whether this program was built with what it takes
    static bool possible();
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
        /// Its livery, by its place in the car's list
        std::size_t skin = 0;
    };
    void setRoad(const std::optional<Driven>& driven);
    void setDriver(const PlayerSettings& settings);
    /// Another livery
    void setSkin(std::size_t skin) { skin_ = skin; }

    struct Own {
        const DriveState& car;
        CarPose pose;
        double seconds = 0.0;
        bool parked = false;
    };
    /// @param own none while this player isn't on the road
    void advance(Clock::time_point now, const std::optional<Own>& own,
                 const net::SharedRoad::ModelOf& modelOf, Ground& ground);

    const net::Room& room() const { return room_; }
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

    const Clock::time_point began_ = Clock::now();
    std::unique_ptr<net::Wire> wire_;
    std::optional<std::vector<net::RemoteCar>> pretended_;
    net::RoomConnection connection_;
    net::Room room_;
    net::Room::Driver driver_;
    std::unique_ptr<net::SharedRoad> road_;
    std::string trackId_;
    std::string carId_;
    std::string vehicle_;
    std::size_t skin_ = 0;
};

} // namespace lcd
