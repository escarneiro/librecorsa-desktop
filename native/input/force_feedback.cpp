#include "input/force_feedback.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace lcd {

namespace {

constexpr SDL_InitFlags kSubsystems = SDL_INIT_JOYSTICK | SDL_INIT_HAPTIC;
/// Well before the command runs out
constexpr int kRenewEvery = 10;

SDL_HapticEffect constantForce(double force) {
    SDL_HapticEffect effect{};
    effect.type = SDL_HAPTIC_CONSTANT;
    effect.constant.direction.type = SDL_HAPTIC_STEERING_AXIS;
    effect.constant.length = ForceFeedback::kCommandMs;
    // A positive level pulls to the left
    effect.constant.level = static_cast<Sint16>(std::lround(-force * SDL_MAX_SINT16));
    return effect;
}

double seconds(std::chrono::steady_clock::duration d) {
    return std::chrono::duration<double>(d).count();
}

} // namespace

ForceFeedback::ForceFeedback(std::uint32_t deviceId, ForceLimits limits) : limiter_(limits) {
    if (!SDL_InitSubSystem(kSubsystems))
        throw std::runtime_error(std::string("No force feedback: ") + SDL_GetError());
    const auto check = [this](bool ok, const char* otherwise) {
        if (ok)
            return;
        const std::string why = otherwise != nullptr ? otherwise : SDL_GetError();
        release();
        throw std::runtime_error("No force feedback: " + why);
    };
    joystick_ = SDL_OpenJoystick(deviceId);
    check(joystick_ != nullptr, nullptr);
    haptic_ = SDL_OpenHapticFromJoystick(joystick_);
    check(haptic_ != nullptr, nullptr);
    check((SDL_GetHapticFeatures(haptic_) & SDL_HAPTIC_CONSTANT) != 0,
          "this device can't hold a constant force");
    const SDL_HapticEffect nothing = constantForce(0.0);
    effect_ = SDL_CreateHapticEffect(haptic_, &nothing);
    check(effect_ >= 0, nullptr);
    thread_ = std::thread(&ForceFeedback::run, this);
}

ForceFeedback::~ForceFeedback() {
    stop();
    release();
}

void ForceFeedback::release() {
    // Takes the effect away too
    if (haptic_ != nullptr)
        SDL_CloseHaptic(haptic_);
    if (joystick_ != nullptr)
        SDL_CloseJoystick(joystick_);
    SDL_QuitSubSystem(kSubsystems);
}

void ForceFeedback::set(double force) {
    wanted_.store(force, std::memory_order_relaxed);
    wantedAt_.store(Clock::now().time_since_epoch().count(), std::memory_order_release);
}

void ForceFeedback::stop() {
    stopping_ = true;
    if (thread_.joinable())
        thread_.join();
}

ForceStats ForceFeedback::stats() const {
    return {sent_, seconds_, longestGapMs_, slowestSendMs_};
}

bool ForceFeedback::send(double force, bool renew) {
    const SDL_HapticEffect effect = constantForce(force);
    // A new force alone doesn't make the command last longer. Starting it again does.
    return SDL_UpdateHapticEffect(haptic_, effect_, &effect) &&
           (!renew || SDL_RunHapticEffect(haptic_, effect_, 1));
}

void ForceFeedback::run() {
    constexpr auto tick = std::chrono::nanoseconds(1'000'000'000 / kPerSecond);
    const Clock::time_point start = Clock::now();
    Clock::time_point next = start;
    Clock::time_point last = start;
    for (int n = 0; !stopping_; n++) {
        const Clock::time_point now = Clock::now();
        const double dt = seconds(now - last);
        last = now;
        const Clock::time_point askedAt{Clock::duration(wantedAt_.load(std::memory_order_acquire))};
        const double force =
            limiter_.step(wanted_.load(std::memory_order_relaxed), seconds(now - askedAt), dt);
        // After a long wait the command may have run out
        const bool late = dt * 1000.0 > kCommandMs / 2.0;
        if (!send(force, n % kRenewEvery == 0 || late)) {
            failed_.store(true, std::memory_order_release);
            break;
        }
        sent_ = n + 1;
        seconds_ = seconds(now - start);
        longestGapMs_ = std::max(longestGapMs_.load(), dt * 1000.0);
        slowestSendMs_ = std::max(slowestSendMs_.load(), seconds(Clock::now() - now) * 1000.0);
        // Not a burst of them to catch up
        next = std::max(next + tick, now);
        std::this_thread::sleep_until(next);
    }
    SDL_StopHapticEffect(haptic_, effect_);
    // What SDL keeps for a thread it did not start itself, such as its last error
    SDL_CleanupTLS();
}

} // namespace lcd
