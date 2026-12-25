#include "input/button_actions.hpp"

namespace lcd {

namespace {

/// Those of the car itself
constexpr std::array kDrives{PadAction::ShiftUp,   PadAction::ShiftDown, PadAction::Neutral,
                             PadAction::Handbrake, PadAction::Boost,     PadAction::Overtake};

} // namespace

bool triggerDown(double travel, bool wasDown) {
    // A pad's 0.22 may come as a hair less
    return wasDown ? travel > kTriggerUp : travel >= kTriggerDown - 1e-6;
}

ButtonActions::Frame ButtonActions::update(const PadButtons& buttons, const std::optional<PadReading>& pad,
                                           bool wheel, const ActionSet& bound) {
    Frame out;
    left_ = pad && triggerDown(pad->leftTrigger, left_);
    right_ = pad && triggerDown(pad->rightTrigger, right_);
    if (pad) {
        for (std::size_t i = 0; i < kPadActions; i++) {
            const int button = buttons[i].value_or(-1);
            out.held[i] = button == kLeftTriggerButton    ? left_
                          : button == kRightTriggerButton ? right_
                                                          : pad->held(button);
        }
        if (wheel)
            for (const PadAction action : kDrives)
                out.held.reset(static_cast<std::size_t>(action));
    }
    out.held |= bound;
    // Both gears together are neutral, once, as the second goes down
    if (has(out.held, PadAction::ShiftUp) && has(out.held, PadAction::ShiftDown))
        add(out.held, PadAction::Neutral);
    // Another device than before: what it holds already is no press. From none at all it is.
    const Source source = wheel ? Source::Wheel : pad ? Source::Pad : Source::None;
    const bool switched = source_ != Source::None && source != Source::None && source != source_;
    if (!switched)
        out.pressed = out.held & ~before_;
    source_ = source;
    before_ = out.held;
    return out;
}

} // namespace lcd
