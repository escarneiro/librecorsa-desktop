#include "input/menu_pad.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <set>

namespace lcd {

namespace {

constexpr std::uint16_t kMicrosoft = 0x045e;
constexpr std::uint16_t kSony = 0x054c;
constexpr std::uint16_t kLogitech = 0x046d;

bool button(const InputDevice& d, std::size_t i) {
    return i < d.buttons.size() && d.buttons[i];
}

bool button(const InputDevice& d, PadButton b) {
    return button(d, static_cast<std::size_t>(b));
}

double axis(const InputDevice& d, GamepadAxis a) {
    const auto i = static_cast<std::size_t>(a);
    return i < d.axes.size() ? d.axes[i].value : 0.0;
}

std::uint8_t hats(const InputDevice& d) {
    std::uint8_t all = 0;
    for (const std::uint8_t h : d.hats)
        all |= h;
    return all;
}

std::string lower(std::string s) {
    std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool contains(const std::string& text, const char* part) {
    return text.find(part) != std::string::npos;
}

} // namespace

bool isLogitechHidppWheel(const InputDevice& device) {
    return (device.vendor == kLogitech && (device.product == 0xc262 || device.product == 0xc26e)) ||
           contains(lower(device.name), "g920");
}

std::optional<MenuButtons> menuButtonsOf(const InputDevice& d) {
    if (d.gamepad) {
        // Up, down, left, right, A, B, Menu, LB, RB, X, Y, LT, RT
        return MenuButtons{
            button(d, PadButton::DpadUp) || axis(d, GamepadAxis::LeftY) < -kMenuStickThreshold,
            button(d, PadButton::DpadDown) || axis(d, GamepadAxis::LeftY) > kMenuStickThreshold,
            button(d, PadButton::DpadLeft) || axis(d, GamepadAxis::LeftX) < -kMenuStickThreshold,
            button(d, PadButton::DpadRight) || axis(d, GamepadAxis::LeftX) > kMenuStickThreshold,
            button(d, PadButton::South),
            button(d, PadButton::East),
            button(d, PadButton::Start),
            button(d, PadButton::LeftShoulder),
            button(d, PadButton::RightShoulder),
            button(d, PadButton::West),
            button(d, PadButton::North),
            axis(d, GamepadAxis::LeftTrigger) > kTriggerPressed,
            axis(d, GamepadAxis::RightTrigger) > kTriggerPressed,
        };
    }
    const bool hidpp = isLogitechHidppWheel(d);
    if (d.hats.empty() && !hidpp)
        return std::nullopt;
    const std::uint8_t hat = hats(d);
    const bool up = (hat & kHatUp) != 0;
    const bool down = (hat & kHatDown) != 0;
    const bool left = (hat & kHatLeft) != 0;
    const bool right = (hat & kHatRight) != 0;
    if (hidpp) {
        // A 0, B 1, X 2, Y 3, right paddle (RB) 4, left paddle (LB) 5, Menu 6
        return MenuButtons{up,           down,         left,         right, button(d, 0), button(d, 1), button(d, 6),
                           button(d, 5), button(d, 4), button(d, 2), button(d, 3), false,        false};
    }
    // Any other wheel with a hat: its directions, and its first two buttons to choose and go back
    return MenuButtons{up, down, left, right, button(d, 0), button(d, 1), false, false, false, false, false, false, false};
}

bool padActive(const InputDevice& d) {
    if (!d.gamepad)
        return false;
    if (std::ranges::any_of(d.buttons, [](bool b) { return b; }))
        return true;
    for (const GamepadAxis a : {GamepadAxis::LeftX, GamepadAxis::LeftY, GamepadAxis::RightX, GamepadAxis::RightY})
        if (std::abs(axis(d, a)) > 0.5)
            return true;
    return axis(d, GamepadAxis::LeftTrigger) > kTriggerPressed || axis(d, GamepadAxis::RightTrigger) > kTriggerPressed;
}

PadFamily padFamilyOf(const InputDevice& d) {
    // Microsoft first: "wireless controller" alone also names Sony's pads
    const std::string name = lower(d.name);
    if (d.vendor == kMicrosoft || contains(name, "xbox") || contains(name, "xinput"))
        return PadFamily::Xbox;
    if (d.vendor == kSony || contains(name, "playstation") || contains(name, "dualsense") ||
        contains(name, "dualshock") || contains(name, "wireless controller") || contains(name, "ps3 controller") ||
        contains(name, "ps4 controller") || contains(name, "ps5 controller"))
        return PadFamily::PlayStation;
    return PadFamily::Generic;
}

int nearestBox(const NavBox& a, const std::vector<NavBox>& boxes, NavDir dir) {
    const double ax = a.left + a.width / 2;
    const double ay = a.top + a.height / 2;
    int best = -1;
    double bestScore = std::numeric_limits<double>::infinity();
    for (std::size_t i = 0; i < boxes.size(); i++) {
        const NavBox& b = boxes[i];
        if (b.left == a.left && b.top == a.top && b.width == a.width && b.height == a.height)
            continue;
        const double bx = b.left + b.width / 2;
        const double by = b.top + b.height / 2;
        double gap = 0;
        double side = 0;
        if (dir == NavDir::Down || dir == NavDir::Up) {
            const double ahead = dir == NavDir::Down ? by - ay : ay - by;
            if (ahead <= 2)
                continue;
            gap = js::max(0.0, dir == NavDir::Down ? b.top - a.bottom() : a.top - b.bottom());
            side = js::max(js::max(0.0, b.left - a.right()), a.left - b.right());
            if (side == 0)
                side = std::abs(bx - ax) * 0.05;
        } else {
            const double ahead = dir == NavDir::Right ? bx - ax : ax - bx;
            if (ahead <= 2)
                continue;
            gap = js::max(0.0, dir == NavDir::Right ? b.left - a.right() : a.left - b.right());
            side = js::max(js::max(0.0, b.top - a.bottom()), a.top - b.bottom());
            if (side == 0)
                side = std::abs(by - ay) * 0.05;
        }
        const double score = gap + side * 2.5;
        if (score < bestScore) {
            bestScore = score;
            best = static_cast<int>(i);
        }
    }
    return best;
}

std::vector<MenuPress> MenuPadReader::poll(const std::vector<InputDevice>& devices, double nowMs, bool listening) {
    std::vector<MenuPress> presses;
    woke_.reset();
    std::set<std::uint32_t> seen;
    for (const InputDevice& d : devices) {
        seen.insert(d.id);
        // Every pad's state is kept each poll, even after the first that woke
        const bool active = padActive(d);
        const bool was = active_[d.id];
        active_[d.id] = active;
        if (active && !was && !woke_)
            woke_ = d.id;

        const auto now = menuButtonsOf(d);
        if (!now)
            continue;
        const auto before = held_.find(d.id);
        if (before == held_.end() || !listening) {
            held_[d.id].buttons = *now;
            continue;
        }
        Held& h = before->second;
        bool any = false;
        for (std::size_t i = 0; i < kMenuButtons; i++)
            any = any || ((*now)[i] && !h.buttons[i]);
        if (any && !woke_)
            woke_ = d.id;
        const bool big = (*now)[static_cast<std::size_t>(MenuButton::PageBack)] ||
                         (*now)[static_cast<std::size_t>(MenuButton::PageOn)];
        for (std::size_t i = 0; i < kMenuButtons; i++) {
            const bool down = (*now)[i];
            if (down && !h.buttons[i]) {
                presses.push_back({static_cast<MenuButton>(i), big, d.id});
                if (i < 4)
                    h.repeatAt[i] = nowMs + kMenuRepeatDelayMs;
            } else if (down && i < 4 && nowMs >= h.repeatAt[i]) {
                presses.push_back({static_cast<MenuButton>(i), big, d.id});
                h.repeatAt[i] = nowMs + kMenuRepeatRateMs;
            }
        }
        h.buttons = *now;
    }
    std::erase_if(held_, [&](const auto& entry) { return !seen.contains(entry.first); });
    std::erase_if(active_, [&](const auto& entry) { return !seen.contains(entry.first); });
    return presses;
}

} // namespace lcd
