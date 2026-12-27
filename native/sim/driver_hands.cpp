#include "sim/driver_hands.hpp"

#include "core/jsmath.hpp"

#include <cmath>
#include <numbers>

namespace lcd {

namespace {

// What nobody catches: sliding this far sideways (rad), or turning this much faster than the road (rad/s)
constexpr double kSpinSlip = 0.42;
constexpr double kSpinTurning = 1.6;
/// Slower than this it has stopped (m/s), and waits at least so long (s)
constexpr double kStopped = 3.0;
constexpr double kLeastWait = 1.2;
/// It goes on no faster than this at first (m/s), then faster over some seconds
constexpr double kRejoinCap = 12.0;
constexpr double kRejoinTime = 5.0;
/// Turned further than this from the road it turns round first, until it is within the other (rad)
constexpr double kWrongWay = 1.22;
constexpr double kTurned = 0.6;
/// On the throttle below this while turning round (m/s)
constexpr double kTurningSpeed = 6.0;
/// The marshals come after this long (s) below the speed (m/s)
constexpr double kMarshalsAfter = 9.0;
constexpr double kGetsOn = 8.0;
/// Another knock this soon after catching the car doesn't startle again (s)
constexpr double kStillAlert = 0.4;

} // namespace

void DriverHands::become(double skill, double chance) {
    const double k = js::min(1.0, js::max(0.0, skill / 100.0));
    reaction_ = 0.36 - 0.19 * k + (chance - 0.5) * 0.08;
    catches_ = 0.17 + 0.11 * k;
}

void DriverHands::reset() {
    mode_ = Mode::Racing;
    timer_ = 0.0;
    stuck_ = 0.0;
    turningRound_ = false;
    lock_ = 0.0;
    needsMarshals_ = false;
    sinceCaught_ = std::numeric_limits<double>::infinity();
}

void DriverHands::knock(const HandledCar& car, bool strong) {
    if (mode_ != Mode::Racing || (sinceCaught_ < kStillAlert && !strong))
        return;
    mode_ = Mode::Startled;
    timer_ = reaction_;
    // Lifts, but goes on braking
    held_ = {.throttle = js::min(car.throttle, 0.3), .brake = car.brake, .steer = car.steer};
}

bool DriverHands::lost() const {
    return mode_ == Mode::Spinning || mode_ == Mode::Stopped || (mode_ == Mode::Rejoining && timer_ < 2.0);
}

void DriverHands::waitToRejoin(Mode mode) {
    mode_ = mode;
    timer_ = 0.0;
    stuck_ = 0.0;
}

void DriverHands::stall() {
    if (mode_ == Mode::Racing)
        waitToRejoin(Mode::Stopped);
}

void DriverHands::moved() {
    needsMarshals_ = false;
    waitToRejoin(Mode::Rejoining);
}

Handled DriverHands::drive(double seconds, const HandledCar& car, bool clear) {
    const double speed = js::hypot(car.forwards, car.sideways);
    sinceCaught_ += seconds;
    if (mode_ == Mode::Rejoining)
        return rejoin(seconds, car, speed);
    change(seconds, car, clear, speed);
    switch (mode_) {
    case Mode::Startled:
        return {.byHand = held_};
    case Mode::Spinning:
    case Mode::Retired:
    case Mode::Stopped:
        // Locked wheels slide straight on, rather than turn the car again
        return {.byHand = Handled::Pedals{.brake = 1.0}};
    default:
        return {};
    }
}

void DriverHands::change(double seconds, const HandledCar& car, bool clear, double speed) {
    const double slip = speed > 5.0
                            ? std::abs(js::atan2(car.sideways, js::max(0.1, std::abs(car.forwards)))) +
                                  (car.forwards < 0.0 ? std::numbers::pi / 2.0 : 0.0)
                            : 0.0;
    const double turning = std::abs(car.turning - car.roadTurning);
    switch (mode_) {
    case Mode::Racing:
        // Hit or not
        if (speed > 12.0 && (slip > kSpinSlip || turning > kSpinTurning))
            mode_ = Mode::Spinning;
        break;
    case Mode::Startled:
        timer_ -= seconds;
        if (timer_ <= 0.0) {
            if (slip < catches_ && turning < 0.9 * kSpinTurning) {
                mode_ = Mode::Racing;
                sinceCaught_ = 0.0;
            } else {
                mode_ = Mode::Spinning;
            }
        } else if (slip > kSpinSlip * 1.3) {
            mode_ = Mode::Spinning;
        }
        break;
    case Mode::Spinning:
        // Half a spin that came back, still rolling
        if (speed > 15.0 && slip < 0.12 && std::abs(car.heading) < 0.5 && turning < 0.4)
            mode_ = Mode::Racing;
        else if (speed < kStopped)
            waitToRejoin(Mode::Stopped);
        break;
    case Mode::Stopped:
        timer_ += seconds;
        if (timer_ >= kLeastWait && clear)
            waitToRejoin(Mode::Rejoining);
        break;
    default:
        break;
    }
}

Handled DriverHands::rejoin(double seconds, const HandledCar& car, double speed) {
    timer_ += seconds;
    const double heading = std::abs(car.heading);
    turningRound_ = heading > kWrongWay || (turningRound_ && heading > kTurned);
    stuck_ = speed < kGetsOn || turningRound_ ? stuck_ + seconds : 0.0;
    if (stuck_ > kMarshalsAfter || timer_ > kRejoinTime + kMarshalsAfter)
        needsMarshals_ = true;
    if (turningRound_) {
        // On full lock with the throttle, so that a car driven at the back comes round within its own length.
        // Facing back up the road it swings its nose across it, from the edge that it stands nearer;
        // otherwise the short way.
        timer_ = 0.0;
        if (lock_ == 0.0)
            lock_ = (heading > std::numbers::pi / 2.0 ? car.lateral : car.heading) > 0.0 ? 1.0 : -1.0;
        return {.byHand = Handled::Pedals{.throttle = speed < kTurningSpeed ? 1.0 : 0.0, .steer = lock_}};
    }
    lock_ = 0.0;
    const double cap = kRejoinCap + (timer_ / kRejoinTime) * 80.0;
    if (timer_ > kRejoinTime && speed > 20.0) {
        mode_ = Mode::Racing;
        needsMarshals_ = false;
    }
    return {.byHand = std::nullopt, .cap = cap};
}

} // namespace lcd
