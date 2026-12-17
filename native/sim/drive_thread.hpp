#pragma once

#include "core/latest.hpp"
#include "sim/drive_state.hpp"

#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

namespace lcd {

/// How well the simulation keeps time
struct DriveStats {
    std::uint64_t steps = 0;
    /// Steps that were never made, as the thread came too late: the car lost that time
    std::uint64_t missed = 0;
    /// Times it woke later than `DriveThread::kLateMs`, and caught up
    std::uint64_t late = 0;
    double longestDelayMs = 0.0;
    /// Working out one step, as a mean
    double stepMs = 0.0;
};

/// A car that drives by the clock on a thread of its own, however fast or slowly pictures are drawn: one step
/// each `kVehicleStep`. All but the constructor and the destructor is for one other thread, the one that
/// draws.
///
/// The drive depends only on what it is given before each step, not on when the thread wakes.
class DriveThread {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr double kLateMs = 10.0;
    /// Without `set` for this long the car waits: the program hangs or is hidden, and nobody holds the wheel
    static constexpr double kQuietSeconds = 0.25;

    /// On the grid, where it waits for the first `set`. What was asked until then is done before it drives.
    /// @param track has to live as long
    /// @param pace simulated seconds for each real one. Other than 1 is for tests.
    DriveThread(const CarData& car, const Track& track, double pace = 1.0);
    ~DriveThread();
    DriveThread(const DriveThread&) = delete;
    DriveThread& operator=(const DriveThread&) = delete;

    /// What the driver does, from the next step on. Has to be repeated, also when nothing changed. Each gear
    /// change given is made once, even if another `set` comes first.
    void set(const PlayerInput& input);
    /// Does something to the car between two steps, such as putting it on the grid. In the order asked.
    /// @param change runs on the drive's thread, and must not throw
    void ask(std::function<void(DrivenCar&)> change);
    void setPaused(bool paused);

    /// The newest. Stays as it is until the next call of this or `pose`.
    const DriveState& state();
    /// The car at this moment: the newest state, carried on to it
    CarPose pose(Clock::time_point moment = Clock::now());
    const CarShape& shape() const { return shape_; }

    DriveStats stats() const;

private:
    struct Published {
        DriveState drive;
        /// When the clock was there
        Clock::time_point moment;
        bool waits = true;
    };

    void run();
    /// @returns whether somebody drives
    bool takeOrders();
    void drive(std::uint64_t steps);
    void publish(Clock::time_point moment, bool waits);

    const double pace_;
    const CarShape shape_;
    DrivenCar car_;
    PlayerInput input_;
    std::uint64_t steps_ = 0;

    /// Held only for a moment by either side
    std::mutex orders_;
    PlayerInput given_;
    std::optional<Clock::time_point> givenAt_;
    std::vector<std::function<void(DrivenCar&)>> asked_;

    std::atomic<bool> paused_ = false;
    std::atomic<bool> stopping_ = false;
    Latest<Published> published_;

    std::atomic<std::uint64_t> made_ = 0;
    std::atomic<std::uint64_t> missed_ = 0;
    std::atomic<std::uint64_t> late_ = 0;
    std::atomic<double> longestDelayMs_ = 0.0;
    std::atomic<double> busySeconds_ = 0.0;
    std::thread thread_;
};

} // namespace lcd
