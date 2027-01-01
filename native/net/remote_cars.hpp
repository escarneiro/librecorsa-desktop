#pragma once

#include "core/quaternion.hpp"
#include "core/vector3.hpp"
#include "net/car_packet.hpp"

#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lcd::net {

/// A connection worse than this isn't raced against: its car is drawn faint and touches nobody
inline constexpr double kHeavyLoss = 25.0;
inline constexpr double kHeavyJitter = 150.0;

/// Somebody else's car as it is drawn now
struct RemoteCar {
    std::string peer;
    CarInfo info;
    Vector3 position;
    Quaternion turn;
    Vector3 velocity;
    /// Rad/s, + turning right
    double yawRate = 0.0;
    double steering = 0.0;
    double throttle = 0.0;
    double brake = 0.0;
    /// Front right, front left, rear right, rear left (rpm)
    std::array<double, 4> wheelSpeeds{};
    double along = 0.0;
    double speedKmh = 0.0;
    /// Run by the host's computer
    bool computer = false;
    bool hazard = false;
    bool inPits = false;
    bool offTrack = false;
    bool flashing = false;
    /// It is where it is drawn: it may be touched. False while that is a guess
    bool solid = false;
    /// Nothing heard of it for a while
    bool silent = false;
    /// Much of what it sends is lost or late
    bool faltering = false;
};

/// The others' cars, drawn where they are now, not where they were when their last packet left: the newest
/// one is carried on by its age, and what the next one corrects is blended in. For that each sender's clock
/// is found in ours (the web's `multiplayer-sync.ts`: ingestPacket, updateTiming, predictPeer)
class RemoteCars {
public:
    /// A packet that was checked. Times are of one clock (ms), the one `frame` is given
    /// @param merged older packets of the car that came with it and were left out: they weren't lost
    void take(const CarPacket& packet, double now, int merged = 0);
    /// By way of a server, in order: after a pause many come at once, of which only the newest counts. It
    /// waits for the frame
    void takeFromServer(const CarPacket& packet, double now);

    /// How long a word takes to somebody and back (ms)
    void measured(const std::string& peer, double roundTrip, double now);
    std::optional<double> roundTrip(const std::string& peer, double now) const;
    /// Whose time to and fro stands for the computer's drivers; and for everybody nobody asks, where all goes
    /// by one way
    void timeBy(std::string host, bool everybody);
    /// Another way for the cars: what was measured on the last one is no use
    void forgetRoundTrips() { roundTrips_.clear(); }

    /// The cars to draw now, in the order they came. Good until the next call of anything here
    const std::vector<const RemoteCar*>& frame(double now);

    /// Takes in what came by a server, each time saying which (`frame` does it too)
    void admit(double now, const std::function<void(const CarPacket&, double at)>& each);

    void forget(std::string_view peer);
    void forgetComputers();
    /// The server is left: what it brought last doesn't matter any more
    void forgetWaiting() { waiting_.clear(); }
    void clear();

    struct Quality {
        /// Percent, over five seconds
        double loss = 0.0;
        /// ms
        double jitter = 0.0;
    };
    std::optional<Quality> quality(std::string_view peer) const;
    /// The last word of a car's on its race
    const RemoteCar* car(std::string_view peer) const;
    bool empty() const { return cars_.empty(); }
    /// Drawn or not
    std::vector<const RemoteCar*> all() const;

private:
    static constexpr double kNever = -std::numeric_limits<double>::infinity();
    struct Snapshot {
        /// On our clock
        double at = 0.0;
        CarPacket packet;
    };
    struct Restart {
        double lastAt = 0.0;
        std::int64_t lastNumber = 0;
        int count = 0;
        double first = 0.0;
        double last = 0.0;
    };
    struct Car {
        RemoteCar drawn;
        std::vector<Snapshot> snapshots;
        std::int64_t lastNumber = -1;
        double received = 0.0;
        double expected = 0.0;
        double countedFrom = 0.0;
        double loss = 0.0;
        double jitter = 0.0;
        bool arrivedBefore = false;
        double lastArrival = 0.0;
        /// Its stamp and this give our time
        std::optional<double> clock;
        double clockAt = 0.0;
        bool clockHadTrip = false;
        /// Of each second of arrivals the least time from leaving to coming, by both clocks
        std::vector<std::pair<double, double>> gaps;
        double lastStamp = kNever;
        std::optional<Restart> restart;
        // What is still to be blended out of where it is drawn
        Vector3 correction;
        Quaternion turnCorrection;
        double newest = kNever;
        double lastDrawn = 0.0;
        double untouchableUntil = 0.0;
        bool placed = false;
        bool hidden = false;
        /// Drawn last before this program stood still
        bool overStall = false;
    };
    struct Waiting {
        CarPacket packet;
        double at = 0.0;
        int merged = 0;
    };

    Car* find(std::string_view peer) const;
    Car& known(const CarPacket& packet, double now);
    bool startsAnew(Car& car, const CarPacket& packet, double now);
    static void reset(Car& car, double now);
    void findClock(Car& car, const CarPacket& packet, double now) const;
    void draw(Car& car, double now) const;
    double silence(const Car& car, double now) const;

    std::vector<std::unique_ptr<Car>> cars_;
    std::vector<Waiting> waiting_;
    std::map<std::string, std::vector<std::pair<double, double>>, std::less<>> roundTrips_;
    std::string timedBy_;
    bool allTimedBy_ = false;
    double lastFrame_ = kNever;
    double stallFrom_ = kNever;
    double stallTo_ = kNever;
    std::vector<const RemoteCar*> drawn_;
};

} // namespace lcd::net
