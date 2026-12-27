#include "sim/cool_down.hpp"

#include <cmath>
#include <utility>

namespace lcd {

namespace {

/// Of the autopilot's own pace
constexpr double kPace = 0.6;
/// Slower than this for so long, or so far from the road's edge, and the autopilot has lost it (m/s, m, s)
constexpr double kStill = 3.0;
constexpr double kStillFor = 6.0;
constexpr double kOff = 3.0;
constexpr double kOffFor = 4.0;
constexpr double kBrake = 0.2;

} // namespace

void CoolDown::begin(DrivenCar& car, bool out) {
    mode_ = out ? Mode::Stop : Mode::Drive;
    still_ = off_ = 0.0;
    pace_ = car.autopilot().pace;
}

void CoolDown::end(DrivenCar& car) {
    mode_ = Mode::Off;
    car.autopilotDrives = false;
    car.autopilot().pace = pace_;
}

void CoolDown::update(DrivenCar& car, const Track& track, bool over, bool out, double seconds) {
    if (!over) {
        if (active())
            end(car);
        return;
    }
    if (!active())
        begin(car, out);
    if (mode_ == Mode::Drive) {
        const CarPlace& at = car.place();
        still_ = std::abs(at.forwards) < kStill ? still_ + seconds : 0.0;
        off_ = std::abs(at.lateral) - track.sampleAt(at.s).width / 2.0 > kOff ? off_ + seconds : 0.0;
        if (out || still_ > kStillFor || off_ > kOffFor)
            mode_ = Mode::Stop;
    }
    car.autopilotDrives = mode_ == Mode::Drive;
    car.autopilot().pace = mode_ == Mode::Drive ? pace_ * kPace : pace_;
}

PlayerInput CoolDown::input() const {
    PlayerInput out;
    if (mode_ == Mode::Stop)
        out.brake = kBrake;
    return out;
}

} // namespace lcd
