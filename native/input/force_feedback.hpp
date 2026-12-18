#pragma once

#include "input/force_buzz.hpp"
#include "input/force_limiter.hpp"
#include "sim/drive_force.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>
#include <thread>

struct SDL_Haptic;
struct SDL_Joystick;

namespace lcd {

/// How well the wheel is kept supplied
struct ForceStats {
    int sent = 0;
    double seconds = 0.0;
    /// Between one force and the next
    double longestGapMs = 0.0;
    /// Handing one to the system
    double slowestSendMs = 0.0;
};

/// Pulls at a wheel, from a thread of its own, at kPerSecond, with the vibrations of a driven car.
///
/// However things go wrong, the pull ends: the thread lets go when set() or play() isn't called any more; each
/// command the wheel gets runs out after kCommandMs, should the whole program freeze; and the system takes the
/// force away when the program is gone.
class ForceFeedback : public ForceOutput {
public:
    static constexpr int kPerSecond = 500;
    static constexpr int kCommandMs = 100;

    /// Switches off the wheel's own centring. Pulls at nothing until set() is called.
    /// @param deviceId InputDevice::id
    /// @throws std::runtime_error when the wheel has no force feedback, or it can't be had
    ForceFeedback(std::uint32_t deviceId, ForceLimits limits);
    /// Lets go
    ~ForceFeedback() override;
    ForceFeedback(const ForceFeedback&) = delete;
    ForceFeedback& operator=(const ForceFeedback&) = delete;

    /// Asks for a force, which the limits given apply to. Has to be repeated: see
    /// ForceLimiter::kStaleSeconds.
    /// @param force -1 to 1, + to the right
    void set(double force);
    /// A driven car's force and vibrations, the same way. From any one thread.
    void play(const FfbShaped& force) override;
    /// Nothing until the next set() or play()
    void release() override;
    /// Lets go at once, for good
    void stop();

    /// Whether the wheel stopped listening, as when it is unplugged. For good.
    bool failed() const { return failed_.load(std::memory_order_acquire); }
    ForceStats stats() const;

private:
    using Clock = std::chrono::steady_clock;

    void run();
    bool send(double force, bool renew);
    void close();
    void want(double force, const ForceCues& cues);

    ForceLimiter limiter_;
    ForceBuzz buzz_;
    SDL_Joystick* joystick_ = nullptr;
    SDL_Haptic* haptic_ = nullptr;
    int effect_ = -1;

    std::atomic<double> wanted_ = 0.0;
    // The vibrations' levels
    std::atomic<double> kerb_ = 0.0;
    std::atomic<double> kerbHz_ = 40.0;
    std::atomic<double> abs_ = 0.0;
    std::atomic<double> rough_ = 0.0;
    std::atomic<double> slide_ = 0.0;
    std::atomic<double> shift_ = 0.0;
    std::atomic<Clock::rep> wantedAt_ = 0;
    std::atomic<bool> stopping_ = false;
    std::atomic<bool> failed_ = false;
    std::atomic<int> sent_ = 0;
    std::atomic<double> seconds_ = 0.0;
    std::atomic<double> longestGapMs_ = 0.0;
    std::atomic<double> slowestSendMs_ = 0.0;
    std::thread thread_;
};

} // namespace lcd
