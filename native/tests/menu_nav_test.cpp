#include "fingerprint.hpp"

#include "input/menu_pad.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <vector>

namespace {

#include "menu_nav_reference.inc"

using lcd::MenuButton;
using lcd::NavBox;

/// tools/menu-nav-reference.ts's box(), drawn in the same order
NavBox box(Inputs& in) {
    if (in.within(0, 1) < 0.5) {
        const double left = std::floor(in.within(0, 10)) * 40;
        const double top = std::floor(in.within(0, 10)) * 40;
        const auto size = [&] {
            const double whole = (1 + std::floor(in.within(0, 4))) * 40;
            return whole - (in.within(0, 1) < 0.3 ? 0 : 8);
        };
        const double width = size();
        const double height = size();
        return {left, top, width, height};
    }
    const double left = in.around(-50, 1400);
    const double top = in.around(-50, 900);
    const double width = in.within(0, 400);
    const double height = in.within(0, 200);
    return {left, top, width, height};
}

lcd::InputDevice pad(std::uint32_t id = 1) {
    lcd::InputDevice d;
    d.id = id;
    d.name = "Xbox 360 Controller";
    d.vendor = 0x045e;
    d.gamepad = true;
    d.axes.resize(6);
    d.buttons.resize(15);
    return d;
}

void hold(lcd::InputDevice& d, lcd::PadButton b, bool down = true) {
    d.buttons[static_cast<std::size_t>(b)] = down;
}

std::vector<MenuButton> buttons(const std::vector<lcd::MenuPress>& presses) {
    std::vector<MenuButton> out;
    for (const auto& p : presses)
        out.push_back(p.button);
    return out;
}

} // namespace

TEST_CASE("the menu cursor goes where the web version's goes") {
    REQUIRE(std::size(kReferences) == 1);
    Inputs in;
    Fingerprint print;
    int found = 0;
    for (int i = 0; i < kReferenceCount; i++) {
        const int count = 1 + static_cast<int>(std::floor(in.within(0, 12)));
        const auto dir = static_cast<lcd::NavDir>(static_cast<int>(std::floor(in.within(0, 4))));
        const NavBox from = box(in);
        std::vector<NavBox> items;
        for (int k = 0; k < count; k++)
            items.push_back(in.within(0, 1) < 0.05 ? from : box(in));
        if (in.within(0, 1) < 0.3)
            items.push_back(from);
        const int at = lcd::nearestBox(from, items, dir);
        found += at >= 0 ? 1 : 0;
        print.add(at);
    }
    CHECK(print.matches(kReferences[0]));
    // The made-up screens have somewhere to go most of the time, but not always (80 %)
    CHECK(found > kReferenceCount * 7 / 10);
    CHECK(found < kReferenceCount * 9 / 10);
}

TEST_CASE("the cursor search on a few screens") {
    using lcd::NavDir;
    // Two columns of rows: down stays in the column, right crosses to the row level with it
    const std::vector<NavBox> boxes{{0, 0, 100, 40}, {0, 50, 100, 40}, {200, 0, 100, 40}, {200, 50, 100, 40}};
    CHECK(lcd::nearestBox(boxes[0], boxes, NavDir::Down) == 1);
    CHECK(lcd::nearestBox(boxes[1], boxes, NavDir::Right) == 3);
    CHECK(lcd::nearestBox(boxes[3], boxes, NavDir::Left) == 1);
    CHECK(lcd::nearestBox(boxes[2], boxes, NavDir::Up) == -1);
    // Ahead by 2 px or less is beside, not ahead
    CHECK(lcd::nearestBox({0, 0, 100, 40}, {{0, 2, 100, 40}}, NavDir::Down) == -1);
    CHECK(lcd::nearestBox({0, 0, 100, 40}, {{0, 3, 100, 40}}, NavDir::Down) == 0);
}

TEST_CASE("a pad's menu presses: edges, repeats and baselines") {
    lcd::MenuPadReader reader;
    lcd::InputDevice d = pad();
    // A button held when the pad is first seen is no press
    hold(d, lcd::PadButton::South);
    CHECK(reader.poll({d}, 0).empty());
    CHECK(reader.poll({d}, 16).empty());
    hold(d, lcd::PadButton::South, false);
    CHECK(reader.poll({d}, 32).empty());
    hold(d, lcd::PadButton::South);
    CHECK(buttons(reader.poll({d}, 48)) == std::vector{MenuButton::Accept});
    hold(d, lcd::PadButton::South, false);
    reader.poll({d}, 64);

    // A direction repeats after 360 ms, then every 110 ms; buttons never repeat
    hold(d, lcd::PadButton::DpadDown);
    hold(d, lcd::PadButton::East);
    CHECK(buttons(reader.poll({d}, 1000)) == std::vector{MenuButton::Down, MenuButton::Back});
    CHECK(reader.poll({d}, 1359).empty());
    CHECK(buttons(reader.poll({d}, 1360)) == std::vector{MenuButton::Down});
    CHECK(reader.poll({d}, 1469).empty());
    CHECK(buttons(reader.poll({d}, 1470)) == std::vector{MenuButton::Down});
    hold(d, lcd::PadButton::DpadDown, false);
    hold(d, lcd::PadButton::East, false);
    reader.poll({d}, 1500);

    // The stick past 0.6, a trigger past 30/255 makes it a big step
    d.axes[static_cast<std::size_t>(lcd::GamepadAxis::LeftX)].value = 0.61;
    d.axes[static_cast<std::size_t>(lcd::GamepadAxis::RightTrigger)].value = 0.2;
    const auto presses = reader.poll({d}, 2000);
    REQUIRE(presses.size() == 2);
    CHECK(presses[0].button == MenuButton::Right);
    CHECK(presses[0].big);
    CHECK(presses[1].button == MenuButton::PageOn);
    d.axes[static_cast<std::size_t>(lcd::GamepadAxis::LeftX)].value = 0.59;
    d.axes[static_cast<std::size_t>(lcd::GamepadAxis::RightTrigger)].value = 0.1;
    CHECK(reader.poll({d}, 2016).empty());

    // Not listening keeps the baseline: a press made meanwhile isn't one later
    hold(d, lcd::PadButton::Start);
    CHECK(reader.poll({d}, 3000, false).empty());
    CHECK(reader.poll({d}, 3016).empty());
    hold(d, lcd::PadButton::Start, false);
    reader.poll({d}, 3032);

    // Unplugged and back: a new baseline
    reader.poll({}, 4000);
    hold(d, lcd::PadButton::LeftShoulder);
    CHECK(reader.poll({d}, 4016).empty());
}

TEST_CASE("each pad button is its menu button") {
    const std::pair<lcd::PadButton, MenuButton> map[] = {
        {lcd::PadButton::DpadUp, MenuButton::Up},           {lcd::PadButton::DpadDown, MenuButton::Down},
        {lcd::PadButton::DpadLeft, MenuButton::Left},       {lcd::PadButton::DpadRight, MenuButton::Right},
        {lcd::PadButton::South, MenuButton::Accept},        {lcd::PadButton::East, MenuButton::Back},
        {lcd::PadButton::Start, MenuButton::Start},         {lcd::PadButton::LeftShoulder, MenuButton::PreviousTab},
        {lcd::PadButton::RightShoulder, MenuButton::NextTab}, {lcd::PadButton::West, MenuButton::Reset},
        {lcd::PadButton::North, MenuButton::Alt},
    };
    for (const auto& [from, to] : map) {
        lcd::InputDevice d = pad();
        hold(d, from);
        const auto held = lcd::menuButtonsOf(d);
        REQUIRE(held);
        for (std::size_t i = 0; i < lcd::kMenuButtons; i++)
            CHECK((*held)[i] == (i == static_cast<std::size_t>(to)));
    }
    lcd::InputDevice d = pad();
    d.axes[static_cast<std::size_t>(lcd::GamepadAxis::LeftTrigger)].value = 0.5;
    CHECK((*lcd::menuButtonsOf(d))[static_cast<std::size_t>(MenuButton::PageBack)]);
    d.axes[static_cast<std::size_t>(lcd::GamepadAxis::LeftY)].value = -0.7;
    CHECK((*lcd::menuButtonsOf(d))[static_cast<std::size_t>(MenuButton::Up)]);
    // The back and guide buttons and the sticks' clicks do nothing in the menus
    lcd::InputDevice other = pad();
    for (const auto b : {lcd::PadButton::Back, lcd::PadButton::Guide, lcd::PadButton::LeftStick})
        hold(other, b);
    const auto none = lcd::menuButtonsOf(other);
    REQUIRE(none);
    for (const bool held : *none)
        CHECK_FALSE(held);
}

TEST_CASE("wheels move the cursor by their hat, and nothing else does") {
    lcd::InputDevice wheel;
    wheel.id = 7;
    wheel.name = "Logitech G29 Driving Force Racing Wheel";
    wheel.vendor = 0x046d;
    wheel.product = 0xc24f;
    wheel.axes.resize(4);
    wheel.buttons.resize(25);
    // Pedals at rest read as their far end: still no menu buttons without a hat
    wheel.axes[1].value = -1;
    CHECK_FALSE(lcd::menuButtonsOf(wheel));
    CHECK_FALSE(lcd::padActive(wheel));
    wheel.hats = {lcd::kHatUp | lcd::kHatRight};
    wheel.buttons[0] = true;
    wheel.buttons[6] = true;
    const auto held = *lcd::menuButtonsOf(wheel);
    CHECK(held[static_cast<std::size_t>(MenuButton::Up)]);
    CHECK(held[static_cast<std::size_t>(MenuButton::Right)]);
    CHECK(held[static_cast<std::size_t>(MenuButton::Accept)]);
    CHECK_FALSE(held[static_cast<std::size_t>(MenuButton::Start)]);

    // A G920 has an Xbox pad's buttons in its own order: 6 is Menu, 5 the left paddle
    wheel.product = 0xc262;
    wheel.hats.clear();
    wheel.buttons[5] = true;
    const auto g920 = *lcd::menuButtonsOf(wheel);
    CHECK(g920[static_cast<std::size_t>(MenuButton::Start)]);
    CHECK(g920[static_cast<std::size_t>(MenuButton::PreviousTab)]);
    CHECK_FALSE(g920[static_cast<std::size_t>(MenuButton::Up)]);
}

TEST_CASE("a pad wakes the prompts on its first use, and says its family") {
    lcd::MenuPadReader reader;
    lcd::InputDevice d = pad(3);
    reader.poll({d}, 0);
    CHECK_FALSE(reader.woke());
    d.axes[static_cast<std::size_t>(lcd::GamepadAxis::RightX)].value = 0.6;
    reader.poll({d}, 16);
    CHECK(reader.woke() == 3u);
    // Held, it doesn't keep waking: the keyboard can take the prompts back
    reader.poll({d}, 32);
    CHECK_FALSE(reader.woke());

    CHECK(lcd::padFamilyOf(d) == lcd::PadFamily::Xbox);
    lcd::InputDevice ps = pad();
    ps.vendor = 0x054c;
    ps.name = "PS4 Controller";
    CHECK(lcd::padFamilyOf(ps) == lcd::PadFamily::PlayStation);
    ps.vendor = 0;
    ps.name = "Wireless Controller";
    CHECK(lcd::padFamilyOf(ps) == lcd::PadFamily::PlayStation);
    ps.name = "Xbox Wireless Controller";
    CHECK(lcd::padFamilyOf(ps) == lcd::PadFamily::Xbox);
    ps.name = "8BitDo Pro 2";
    CHECK(lcd::padFamilyOf(ps) == lcd::PadFamily::Generic);
}
