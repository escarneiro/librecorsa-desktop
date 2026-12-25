#include "input/input_capture.hpp"

#include "input/controls.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

// A stick counts as pushed here, let go here, and moved since the capture began by at least this
constexpr double kStickPushed = 0.6;
constexpr double kStickReleased = 0.3;
constexpr double kStickMoved = 0.4;
/// Of an axis' whole way, 2, how far a lever goes: a short one gives less than its axis has
constexpr double kLeverPulled = 0.5;
/// Of its own way, where it counts as let go
constexpr double kLeverReleased = 0.2;
constexpr double kWaitsAtMostMs = 2000.0;

bool cardinal(int direction) {
    return direction == 1 || direction == 2 || direction == 4 || direction == 8;
}

} // namespace

std::optional<int> newlyPressedButton(const PadReading& before, const PadReading& now) {
    for (int i = 0; i < static_cast<int>(kPadButtons); i++)
        if (now.held(i) && !before.held(i))
            return i;
    return std::nullopt;
}

std::optional<PedalSource> newlyPressedPedal(const PadReading& rest, const PadReading& before,
                                             const PadReading& now) {
    if (const auto button = newlyPressedButton(before, now))
        return PedalSource{.axis = false, .number = *button, .sign = 0};
    std::optional<PedalSource> out;
    double most = 0.0;
    for (int axis = 0; axis < 4; axis++) {
        const double v = now.axis(axis);
        const double pushed = std::abs(v);
        if (!(pushed >= kStickPushed) || std::abs(before.axis(axis)) >= kStickPushed ||
            std::abs(v - rest.axis(axis)) < kStickMoved || pushed <= most)
            continue;
        most = pushed;
        out = PedalSource{.axis = true, .number = axis, .sign = v < 0.0 ? -1 : 1};
    }
    return out;
}

void InputCapture::start(Wants wants, const std::vector<InputDevice>& devices, double nowMs) {
    wants_ = wants;
    givesUpAt_ = nowMs + kGivesUpMs;
    waitsUntil_.reset();
    padRest_ = padBefore_ = readPad(devices);
    before_.clear();
    // What is held already is no press
    deviceButton(devices);
    lever(devices, nowMs);
}

void InputCapture::stop(double nowMs) {
    if (!wants_)
        return;
    wants_.reset();
    waitsUntil_ = nowMs + kWaitsAtMostMs;
}

InputCapture::Caught InputCapture::update(const std::vector<InputDevice>& devices, double nowMs) {
    Caught out;
    if (!wants_)
        return out;
    if (nowMs >= givesUpAt_) {
        stop(nowMs);
        return out;
    }
    switch (*wants_) {
    case Wants::Key:
        break;
    case Wants::PadButton:
    case Wants::PadPedal: {
        const std::optional<PadReading> now = readPad(devices);
        // One just plugged in starts from what it says first
        if (now && padBefore_) {
            if (*wants_ == Wants::PadButton)
                out.padButton = newlyPressedButton(*padBefore_, *now);
            else
                out.pedal = newlyPressedPedal(*padRest_, *padBefore_, *now);
        } else {
            padRest_ = now;
        }
        padBefore_ = now;
        break;
    }
    case Wants::DeviceButton:
        out.button = deviceButton(devices);
        break;
    case Wants::Lever:
        out.lever = lever(devices, nowMs);
        break;
    }
    return out;
}

std::optional<WheelButton> InputCapture::deviceButton(const std::vector<InputDevice>& devices) {
    std::optional<WheelButton> out;
    for (const InputDevice& device : devices) {
        if (isPad(device))
            continue;
        const auto [known, fresh] = before_.try_emplace(device.id);
        Device& before = known->second;
        if (!fresh && !out) {
            for (std::size_t i = 0; i < device.buttons.size() && !out; i++)
                if (device.buttons[i] && !(i < before.buttons.size() && before.buttons[i]))
                    out = WheelButton{.device = deviceKey(device), .button = static_cast<int>(i)};
            // Between two directions neither is meant yet
            for (std::size_t i = 0; i < device.hats.size() && !out; i++)
                if (cardinal(device.hats[i]) && !(i < before.hats.size() && before.hats[i] == device.hats[i]))
                    out = WheelButton{.device = deviceKey(device),
                                      .button = -1,
                                      .hat = static_cast<int>(i),
                                      .direction = device.hats[i]};
        }
        before.buttons = device.buttons;
        before.hats = device.hats;
    }
    return out;
}

std::optional<WheelAxis> InputCapture::lever(const std::vector<InputDevice>& devices, double nowMs) {
    for (const InputDevice& device : devices) {
        if (isPad(device))
            continue;
        Device& before = before_[device.id];
        before.rest.resize(device.axes.size());
        before.furthest.resize(device.axes.size());
        for (std::size_t i = 0; i < device.axes.size(); i++) {
            // The wheel's rim and pedals have their work. An axis that hasn't said anything has no rest yet:
            // its first word is as good as one.
            if (!device.axes[i].heard || drivesWheel(device, i))
                continue;
            const double v = device.axes[i].value;
            if (!before.rest[i])
                before.rest[i] = before.furthest[i] = v;
            const double rest = *before.rest[i];
            double& furthest = before.furthest[i];
            if (std::abs(v - rest) > std::abs(furthest - rest)) {
                furthest = v;
                givesUpAt_ = nowMs + kGivesUpMs;
            }
            const double way = std::abs(furthest - rest);
            if (way >= kLeverPulled && std::abs(v - rest) <= kLeverReleased * way)
                return WheelAxis{
                    .device = deviceKey(device), .axis = static_cast<int>(i), .idle = rest, .full = furthest};
        }
    }
    return std::nullopt;
}

bool InputCapture::holdsMenus(const std::vector<InputDevice>& devices, double nowMs) {
    if (wants_)
        return true;
    if (!waitsUntil_)
        return false;
    const auto down = [](const InputDevice& device) {
        if (!isPad(device))
            return std::ranges::find(device.buttons, true) != device.buttons.end() ||
                   std::ranges::any_of(device.hats, [](std::uint8_t hat) { return hat != 0; });
        const std::optional<PadReading> pad = readPad({device});
        if (pad->buttons.any())
            return true;
        for (int axis = 0; axis < 4; axis++)
            if (std::abs(pad->axis(axis)) > kStickReleased)
                return true;
        return false;
    };
    if (nowMs < *waitsUntil_ && std::ranges::any_of(devices, down))
        return true;
    waitsUntil_.reset();
    return false;
}

} // namespace lcd
