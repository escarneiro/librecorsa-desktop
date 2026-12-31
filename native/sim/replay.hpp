#pragma once

#include "core/quaternion.hpp"
#include "core/vector3.hpp"
#include "sim/car_damage.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <vector>

namespace lcd {

/// A car in the replay, at one moment
struct ReplayCar {
    static constexpr int kPlayer = 0;

    /// The player's, or the computer's cars from 1 in their order
    int id = kPlayer;
    /// As `CarPose`'s
    Vector3 position;
    Quaternion orientation;
    double speedKmh = 0.0;
    /// Share of the lock, + to the right
    double steering = 0.0;
    double throttle = 0.0;
    double brake = 0.0;
    int gear = 0;
    double rpm = 0.0;
    /// Along the lap (m)
    std::optional<double> s{};
    std::optional<int> lap{};
    /// Before its first time over the line; its lap is 0 then
    bool outLap = false;
    /// Since the start of its race (m)
    std::optional<double> distance{};
    bool pit = false;
    bool offTrack = false;

    bool operator==(const ReplayCar&) const = default;
};

/// Something to look for in a replay
struct ReplayMoment {
    enum class Kind { Contact, Wall, Best };
    double time = 0.0;
    Kind kind = Kind::Contact;
    int car = ReplayCar::kPlayer;
    /// The other of the two that touched, if it is known
    std::optional<int> other{};
    /// How hard (m/s, 0 if nobody knows), or the best lap (ms)
    double value = 0.0;

    bool operator==(const ReplayMoment&) const = default;
};

/// Every car of the last minutes, 20 times a second, and played back at any moment of them (the web's
/// `ReplayBuffer`). 68 bytes for each car and moment: 35 MB for 21 cars and 20 minutes, taken as it grows.
class Replay {
public:
    static constexpr double kSeconds = 1200.0;
    static constexpr double kRate = 20.0;
    static constexpr std::size_t kMostCars = 32;

    explicit Replay(double seconds = kSeconds, double rate = kRate, std::size_t mostCars = kMostCars);

    /// The cars at a moment (s), which has to come after the last one by the rate's interval: others are left
    /// out. A car over the most there may be isn't recorded.
    void record(double time, std::span<const ReplayCar> cars);
    /// What is broken on the player's car, from then on
    void recordDamage(double time, const std::optional<DamageReading>& damage);
    /// The same touch, or wall, again within a second is one moment
    void recordMoment(const ReplayMoment& moment);
    void clear();
    /// What came after a moment never happened
    void forgetAfter(double time);

    std::size_t size() const { return end_ - begin_; }
    // NaN while it is empty
    double start() const { return size() > 0 ? timeAt(0) : kNone; }
    double end() const { return size() > 0 ? timeAt(size() - 1) : kNone; }
    double length() const { return size() > 0 ? end() - start() : 0.0; }
    /// The oldest is gone: these are the last minutes, not all there was
    bool full() const { return scrolled_ && size() > 0; }
    std::size_t bytes() const;
    /// Of a recorded moment, 0 for the oldest
    double timeAt(std::size_t i) const;
    /// The last moment that isn't after a time; the first for one before them all. Not while it is empty
    std::size_t indexAt(double time) const;
    /// A car as it was recorded at a moment
    std::optional<ReplayCar> recorded(std::size_t i, int car) const;

    /// Those in it, the player's first
    std::vector<int> cars() const;
    /// Between two moments what lies between them. Empty while nothing is recorded; before the first moment
    /// as the first, after the last as the last
    std::vector<ReplayCar> at(double time) const;
    /// m/s, of what was recorded around a moment
    Vector3 velocityAt(double time, int car) const;
    std::optional<DamageReading> damageAt(double time) const;
    struct Inputs {
        /// Before the moment that was asked for (s)
        double age = 0.0;
        double throttle = 0.0;
        double brake = 0.0;
        double steering = 0.0;
    };
    /// What a car's driver did in the seconds up to a moment, as recorded, the oldest first
    /// @param most the newest are kept
    std::vector<Inputs> inputs(int car, double time, double seconds, std::size_t most) const;
    std::span<const ReplayMoment> moments() const;
    struct Lap {
        int lap = 0;
        double time = 0.0;
    };
    /// Where the player's laps begin
    std::vector<Lap> laps() const;

private:
    static constexpr double kNone = std::numeric_limits<double>::quiet_NaN();
    /// Moments that are allocated together
    static constexpr std::size_t kBlock = 512;
    /// Of a car at a moment
    enum Field : std::size_t {
        kX,
        kY,
        kZ,
        kQx,
        kQy,
        kQz,
        kQw,
        kSpeed,
        kSteering,
        kThrottle,
        kBrake,
        kGear,
        kRpm,
        kS,
        kLap,
        kDistance,
        kFlags,
        kFields
    };
    struct Block {
        std::array<double, kBlock> times{};
        std::size_t columns = 0;
        std::vector<float> data;

        const float* car(std::size_t row, std::size_t column) const {
            return column < columns ? &data[(row * columns + column) * kFields] : nullptr;
        }
    };
    /// A car's place in every moment. Another's, once the car is gone from all of them
    struct Column {
        int car = 0;
        // The moments that it was first and last seen at, counted as `end_`
        std::size_t first = kNever;
        std::optional<std::size_t> last{};
    };
    static constexpr std::size_t kNever = std::numeric_limits<std::size_t>::max();

    const float* find(std::size_t moment, std::size_t column) const;
    std::optional<ReplayCar> read(std::size_t i, std::size_t column) const;
    std::optional<std::size_t> columnOf(int car) const;
    void take(int car, std::size_t moment);
    struct Between {
        std::size_t before = 0;
        std::size_t after = 0;
    };
    Between around(double time) const;

    std::size_t most_;
    double interval_;
    std::size_t mostCars_;
    /// By their number of moments since the beginning, in blocks
    std::map<std::size_t, Block> blocks_;
    std::vector<Column> columns_;
    // Moments since the beginning: the oldest kept, and the next
    std::size_t begin_ = 0;
    std::size_t end_ = 0;
    bool scrolled_ = false;
    struct Damaged {
        double from = 0.0;
        std::optional<DamageReading> damage;
    };
    std::vector<Damaged> damage_;
    std::vector<ReplayMoment> moments_;
};

/// Notices the moments for a replay, between two of its recordings (the web's `ReplayMomentWatch`)
class MomentWatch {
public:
    void reset();
    /// After each step: this car touched another
    void touched(int car);

    /// What is known of the player's car at a recording. The counts only grow
    struct Player {
        std::uint64_t contacts = 0;
        double contactSpeed = 0.0;
        std::uint64_t walls = 0;
        double wallSpeed = 0.0;
    };
    /// At each recording
    /// @param bests each car's best lap so far (ms), by its place in `cars`
    void record(double time, std::span<const ReplayCar> cars, const Player& player,
                std::span<const std::optional<double>> bests, Replay& replay);

private:
    void judgeBest(double time, int car, std::optional<double> best, Replay& replay);

    /// In the order in which they touched
    std::vector<int> touched_;
    std::map<int, double> bests_;
    std::optional<std::uint64_t> contacts_;
    std::optional<std::uint64_t> walls_;
};

} // namespace lcd
