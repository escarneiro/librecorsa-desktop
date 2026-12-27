#include "input/axis_calibration.hpp"

#include "input/controls.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace lcd {

namespace {

// The web's, of an axis' -1 to 1 (`STEER_DETECT` and `PEDAL_...` in WheelStep.tsx and device-input.ts)
constexpr double kSteerMoved = 0.12;
constexpr double kSteerHeldMs = 250.0;
/// A pedal at once
constexpr double kPedalMoved = 0.2;
/// The least a pedal goes, once held for a while: some that measure force move their axis no further
constexpr double kPedalLeast = 0.06;
constexpr double kPedalHeldMs = 300.0;
/// Pressed past this and let go, a pedal is done by itself. One only brushed waits for Save.
constexpr double kPedalSaves = 0.25;
/// Of its way, where it counts as let go
constexpr double kLetGo = 0.25;
constexpr double kPedalWholeWay = 1.2;
constexpr double kLeastShownWay = 0.35;
/// A real device before a made-up one that copies it (vJoy), when it moved this far or nearly as far
constexpr double kRealMoved = 0.1;
constexpr double kNearlyAsFar = 0.8;

/// A pedal that hadn't said where it rests is back there once it keeps still for this long
constexpr double kStillMs = 300.0;
constexpr double kStill = 0.01;

/// The web's `isVirtualPad`
bool isMadeUp(const InputDevice& device) {
    std::string name = device.name;
    std::ranges::transform(name, name.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return name.find("vjoy") != std::string::npos || name.find("virtual joystick") != std::string::npos;
}

} // namespace

AxisCalibration::AxisCalibration(WheelPart part, const WheelAxes& own) : part_(part) {
    if (part != WheelPart::Steer && own.steer)
        taken_.emplace_back(own.steer->device, own.steer->axis);
    for (const WheelPart other :
         {WheelPart::Throttle, WheelPart::Brake, WheelPart::Clutch, WheelPart::Handbrake})
        if (const auto& axis = own.pedal(other); axis && other != part)
            taken_.emplace_back(axis->device, axis->axis);
}

void AxisCalibration::proceed() {
    if (stage_ != Stage::Rest)
        return;
    stage_ = Stage::Act;
    rested_ = false;
}

bool AxisCalibration::taken(const std::string& device, std::size_t axis) const {
    return std::ranges::any_of(taken_, [&](const auto& other) {
        return other.first == device && static_cast<std::size_t>(other.second) == axis;
    });
}

std::optional<AxisCalibration::Change> AxisCalibration::strongest(const std::vector<InputDevice>& devices) {
    std::optional<Change> real;
    std::optional<Change> any;
    for (const InputDevice& device : devices) {
        const auto rests = rests_.find(device.id);
        // One plugged in since has no rest
        if (rests == rests_.end())
            continue;
        const std::string key = deviceKey(device);
        const bool madeUp = isMadeUp(device);
        for (std::size_t i = 0; i < std::min(device.axes.size(), rests->second.size()); i++) {
            if (!device.axes[i].heard || taken(key, i))
                continue;
            Rest& rest = rests->second[i];
            if (!rest.value)
                rest = {.value = device.axes[i].value, .late = true};
            const Change now{device.id, key, i, *rest.value, device.axes[i].value};
            const auto further = [&](const std::optional<Change>& than) {
                return !than || std::abs(now.delta()) > std::abs(than->delta());
            };
            if (further(any))
                any = now;
            if (!madeUp && further(real))
                real = now;
        }
    }
    if (real && any) {
        const double moved = std::abs(real->delta());
        if (moved >= kRealMoved || moved >= std::abs(any->delta()) * kNearlyAsFar)
            return real;
    }
    return any;
}

std::optional<AxisCalibration::Result> AxisCalibration::steer(const std::optional<Change>& best,
                                                              double nowMs) {
    if (!best)
        return std::nullopt;
    const double moved = std::abs(best->delta());
    meter_ = std::min(1.0, moved / kSteerMoved);
    if (moved < kSteerMoved) {
        heldSince_.reset();
        return std::nullopt;
    }
    if (!heldSince_)
        heldSince_ = nowMs;
    if (!(nowMs - *heldSince_ > kSteerHeldMs))
        return std::nullopt;
    // It was turned to the left
    return WheelRim{.device = best->key,
                    .axis = static_cast<int>(best->axis),
                    .center = best->base,
                    .invert = best->delta() > 0.0};
}

bool AxisCalibration::isPedal(const Change& found, double nowMs) {
    const double moved = std::abs(found.delta());
    if (moved < kPedalLeast) {
        hold_.reset();
        return false;
    }
    if (moved > kPedalMoved)
        return true;
    if (!hold_ || hold_->device != found.device || hold_->axis != found.axis) {
        hold_ = Hold{found.device, found.axis, nowMs};
        return false;
    }
    return nowMs - hold_->since >= kPedalHeldMs;
}

std::optional<AxisCalibration::Result> AxisCalibration::follow(const std::vector<InputDevice>& devices,
                                                               double nowMs) {
    double value = locked_.base;
    for (const InputDevice& device : devices)
        if (device.id == locked_.device && locked_.axis < device.axes.size())
            value = device.axes[locked_.axis].value;
    if (late_ && (value - locked_.base) * (peak_ - locked_.base) < 0.0)
        locked_.base = value;
    if (std::abs(value - locked_.base) > std::abs(peak_ - locked_.base))
        peak_ = value;
    const double way = std::abs(peak_ - locked_.base);
    const double from = std::abs(value - locked_.base);
    meter_ = std::min(1.0, from / std::max(kLeastShownWay, way));
    if (std::abs(value - still_) > kStill) {
        still_ = value;
        stillSince_ = nowMs;
    }
    if (!(way > kPedalSaves && from < way * kLetGo) || (late_ && nowMs - stillSince_ < kStillMs))
        return std::nullopt;
    return save();
}

std::optional<AxisCalibration::Result> AxisCalibration::save() const {
    if (stage_ != Stage::Locked)
        return std::nullopt;
    return WheelAxis{
        .device = locked_.key, .axis = static_cast<int>(locked_.axis), .idle = locked_.base, .full = peak_};
}

std::optional<AxisCalibration::Result> AxisCalibration::update(const std::vector<InputDevice>& devices,
                                                               double nowMs) {
    if (stage_ == Stage::Rest)
        return std::nullopt;
    if (!rested_) {
        rested_ = true;
        for (const InputDevice& device : devices) {
            // A gamepad's sticks are known, and one lying beside the wheel is easily knocked
            if (isPad(device))
                continue;
            std::vector<Rest>& rests = rests_[device.id];
            for (const InputAxis& axis : device.axes)
                rests.push_back(axis.heard ? Rest{.value = axis.value} : Rest{});
        }
    }
    if (stage_ == Stage::Locked)
        return follow(devices, nowMs);
    const std::optional<Change> best = strongest(devices);
    if (part_ == WheelPart::Steer)
        return steer(best, nowMs);
    meter_ = best ? std::min(1.0, std::abs(best->delta()) / kPedalWholeWay) : 0.0;
    if (!best)
        hold_.reset();
    else if (isPedal(*best, nowMs)) {
        locked_ = *best;
        peak_ = still_ = best->value;
        stillSince_ = nowMs;
        late_ = rests_[best->device][best->axis].late;
        stage_ = Stage::Locked;
    }
    return std::nullopt;
}

} // namespace lcd
