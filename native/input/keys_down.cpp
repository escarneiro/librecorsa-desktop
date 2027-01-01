#include "input/keys_down.hpp"

#include <algorithm>

namespace lcd {

namespace {

/// Keys that a screen acts on itself, which must not go on into the drive once it closes
const std::set<std::string>& usedBy(KeysDown::Owner owner) {
    static const std::set<std::string> menu{"Enter", "NumpadEnter", "Space", "Backspace"};
    static const std::set<std::string> seat{"ArrowUp", "ArrowDown",   "ArrowLeft", "ArrowRight",
                                            "Enter",   "NumpadEnter", "KeyR"};
    static const std::set<std::string> none;
    return owner == KeysDown::Owner::Menu ? menu : owner == KeysDown::Owner::SeatPanel ? seat : none;
}

bool isAlt(const std::string& code) {
    return code == "AltLeft" || code == "AltRight";
}

bool isMeta(const std::string& code) {
    return code == "MetaLeft" || code == "MetaRight";
}

} // namespace

void KeysDown::press(const std::string& code, Owner owner, bool repeated, bool withAlt) {
    if (code.empty())
        return;
    if (repeated && down_.contains(code)) {
        // The same press, but the drive has it now
        if (owner == Owner::Drive)
            spent_.erase(code);
        return;
    }
    down_.insert(code);
    if (usedBy(owner).contains(code))
        spent_.insert(code);
    else
        spent_.erase(code);
    if (withAlt && !isAlt(code))
        withAlt_.insert(code);
    else
        withAlt_.erase(code);
}

void KeysDown::release(const std::string& code) {
    if (isMeta(code)) {
        // The desktop's own keys: others may have been let go unseen
        clear();
        return;
    }
    down_.erase(code);
    spent_.erase(code);
    withAlt_.erase(code);
}

void KeysDown::clear() {
    down_.clear();
    spent_.clear();
    withAlt_.clear();
}

bool KeysDown::altDrives(const std::map<std::string, KeyAction>& lookup) const {
    return std::ranges::any_of(down_,
                               [&](const std::string& code) { return isAlt(code) && lookup.contains(code); });
}

std::vector<std::string> KeysDown::driving(const std::map<std::string, KeyAction>& lookup) const {
    const bool every = altDrives(lookup);
    std::vector<std::string> out;
    for (const std::string& code : down_)
        if (!spent_.contains(code) && (every || !withAlt_.contains(code)))
            out.push_back(code);
    return out;
}

HeldKeys KeysDown::held(const std::map<std::string, KeyAction>& lookup) const {
    HeldKeys out;
    for (const std::string& code : driving(lookup)) {
        const auto found = lookup.find(code);
        if (found == lookup.end())
            continue;
        switch (found->second) {
        case KeyAction::Throttle:
            out.throttle = true;
            break;
        case KeyAction::Brake:
            out.brake = true;
            break;
        case KeyAction::SteerLeft:
            out.left = true;
            break;
        case KeyAction::SteerRight:
            out.right = true;
            break;
        case KeyAction::ThrottleHalf:
            out.halfThrottle = true;
            break;
        case KeyAction::BrakeHalf:
            out.halfBrake = true;
            break;
        case KeyAction::Clutch:
            out.clutch = true;
            break;
        case KeyAction::Handbrake:
            out.handbrake = true;
            break;
        case KeyAction::BoostHold:
            out.boost = true;
            break;
        case KeyAction::ShiftUp:
            out.gearUp = true;
            break;
        default:
            break;
        }
    }
    return out;
}

bool KeysDown::down(const std::map<std::string, KeyAction>& lookup, KeyAction action) const {
    return std::ranges::any_of(driving(lookup), [&](const std::string& code) {
        const auto found = lookup.find(code);
        return found != lookup.end() && found->second == action;
    });
}

} // namespace lcd
