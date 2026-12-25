// Keys and buttons given to actions, against the web version (tests/bindings_reference.json, from
// tools/bindings-reference.ts), and the port's own
#include "content/bindings.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <set>
#include <string>

using namespace lcd;

namespace {

using Json = nlohmann::json;

const Json& reference() {
    static const Json json = [] {
        std::ifstream in(std::string(LCD_REPOSITORY) + "/native/tests/bindings_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return json;
}

/// The web's actions only
Json jsonOf(const KeyBindings& keys) {
    Json out = Json::object();
    for (std::size_t i = 0; i < kWebKeyActions; i++)
        out[idOf(static_cast<KeyAction>(i))] = keys[i];
    return out;
}

Json jsonOf(const PadButtons& buttons) {
    Json out = Json::object();
    for (std::size_t i = 0; i < kPadActions; i++)
        out[idOf(static_cast<PadAction>(i))] = buttons[i] ? Json(*buttons[i]) : Json(nullptr);
    return out;
}

Json jsonOf(const std::optional<PedalSource>& s) {
    if (!s)
        return nullptr;
    return s->axis ? Json{{"kind", "axis"}, {"axis", s->number}, {"sign", s->sign}}
                   : Json{{"kind", "button"}, {"button", s->number}};
}

Json jsonOf(const PedalSources& s) {
    return {{"throttle", jsonOf(s.throttle)}, {"brake", jsonOf(s.brake)}, {"clutch", jsonOf(s.clutch)}};
}

std::optional<PedalSource> sourceIn(const Json& v) {
    if (v.is_null())
        return std::nullopt;
    if (v["kind"] == "axis")
        return PedalSource{true, v["axis"], v["sign"]};
    return PedalSource{false, v["button"], 0};
}

const char* nameOf(PadPedal pedal) {
    return pedal == PadPedal::Throttle ? "throttle" : pedal == PadPedal::Brake ? "brake" : "clutch";
}

PadPedal pedalOf(const std::string& name) {
    return name == "throttle" ? PadPedal::Throttle : name == "brake" ? PadPedal::Brake : PadPedal::Clutch;
}

const PadLayout& layoutOf(const std::string& id) {
    for (const PadLayout& layout : padLayouts())
        if (layout.id == id)
            return layout;
    FAIL("no layout " << id);
    return padLayouts().front();
}

} // namespace

TEST_CASE("the actions and layouts are the web's, in its order") {
    const Json& ref = reference();
    REQUIRE(ref["keyActions"].size() == kWebKeyActions);
    for (std::size_t i = 0; i < kWebKeyActions; i++) {
        CHECK(ref["keyActions"][i] == idOf(static_cast<KeyAction>(i)));
        CHECK(keyActionOf(ref["keyActions"][i]) == static_cast<KeyAction>(i));
    }
    CHECK(keyActionOf("usage") == KeyAction::Usage);
    CHECK(keyActionOf("odometer") == KeyAction::Odometer);
    CHECK_FALSE(keyActionOf("fly"));
    REQUIRE(ref["padActions"].size() == kPadActions);
    for (std::size_t i = 0; i < kPadActions; i++) {
        CHECK(ref["padActions"][i] == idOf(static_cast<PadAction>(i)));
        CHECK(padActionOf(ref["padActions"][i]) == static_cast<PadAction>(i));
    }
    CHECK_FALSE(padActionOf(""));
    CHECK(jsonOf(keyLayout(KeyLayout::Wasd)) == ref["keyLayouts"]["wasd"]);
    CHECK(jsonOf(keyLayout(KeyLayout::Arrows)) == ref["keyLayouts"]["arrows"]);
    REQUIRE(ref["padLayouts"].size() + 1 == padLayouts().size());
    for (const auto& [id, theirs] : ref["padLayouts"].items()) {
        const PadLayout& layout = layoutOf(id);
        CHECK(theirs["label"] == layout.label);
        CHECK((theirs["pedals"] == "stick") == (layout.pedals == PedalSet::Stick));
        CHECK(jsonOf(layout.buttons) == theirs["buttons"]);
    }
    for (const auto& name : ref["names"]) {
        CAPTURE(name[0]);
        CHECK(keyLabel(name[0]) == name[1].get<std::string>());
    }
}

TEST_CASE("keys are given and taken as the web's rebindKey and clearKey do") {
    int steps = 0;
    for (const Json& run : reference()["keyRuns"]) {
        KeyBindings keys = keyLayout(run["layout"] == "arrows" ? KeyLayout::Arrows : KeyLayout::Wasd);
        for (const Json& more : run["shared"])
            if (auto& own = keysOf(keys, *keyActionOf(more[0])); own.size() < 4)
                own.push_back(more[1]);
        Json expected = jsonOf(keys);
        for (const Json& step : run["steps"]) {
            expected.update(step["changed"]);
            const KeyAction action = *keyActionOf(step["action"]);
            const std::size_t slot = step["slot"];
            keys = step["code"].is_null() ? clearKey(keys, action, slot)
                                          : rebindKey(keys, action, slot, step["code"]);
            REQUIRE(jsonOf(keys) == expected);
            const auto layout = matchKeyLayout(keys);
            CHECK(step["layout"] == (!layout                        ? Json(nullptr)
                                     : *layout == KeyLayout::Arrows ? "arrows"
                                                                    : "wasd"));
            steps++;
            if (!step.contains("lookup"))
                continue;
            Json lookup = Json::object();
            for (const auto& [code, does] : keyLookup(keys))
                if (static_cast<std::size_t>(does) < kWebKeyActions)
                    lookup[code] = idOf(does);
            CHECK(lookup == step["lookup"]);
        }
    }
    CHECK(steps == 1800);
}

TEST_CASE("the port's own keys are swapped and taken like the web's") {
    const KeyBindings& usual = keyLayout(KeyLayout::Wasd);
    KeyBindings keys = rebindKey(usual, KeyAction::Camera, 0, "F9");
    CHECK(keysOf(keys, KeyAction::Camera) == std::vector<std::string>{"F9"});
    CHECK(keysOf(keys, KeyAction::Usage) == std::vector<std::string>{"KeyC"});
    CHECK(keyLookup(keys).at("KeyC") == KeyAction::Usage);
    CHECK_FALSE(matchKeyLayout(keys));
    CHECK(rebindKey(usual, KeyAction::Usage, 0, "F11") == usual);
    CHECK(keysOf(rebindKey(usual, KeyAction::Clutch, 0, "F10"), KeyAction::Odometer).empty());
    // As this keyboard prints it
    CHECK(keyLabel("Semicolon", "Ç") == "Ç");
    CHECK(keyLabel("Digit1", "&") == "1");
}

TEST_CASE("a gamepad's buttons and pedals move as the web's do") {
    int steps = 0;
    std::set<std::string> refusals;
    for (const Json& run : reference()["padRuns"]) {
        PadButtons buttons = layoutOf(run["layout"]).buttons;
        bool right = run["start"]["steer"] == "right";
        // The web's default clutch is none
        PedalSources sources = withPedalSet({}, layoutOf(run["layout"]).pedals, right);
        REQUIRE(jsonOf(sources) == run["start"]["sources"]);
        Json expected = jsonOf(buttons);
        for (const Json& step : run["steps"]) {
            expected.update(step["changed"]);
            const std::string way = step["way"];
            if (way == "button") {
                const auto on = pedalOnButton(sources, step["button"]);
                CHECK(step["onPedal"] == (on ? Json(nameOf(*on)) : Json(nullptr)));
                buttons = rebindPadButton(buttons, *padActionOf(step["action"]), step["button"]);
            } else if (way == "clear") {
                buttons = clearPadButton(buttons, *padActionOf(step["action"]));
            } else if (way == "pedal") {
                const PedalRebound done =
                    rebindPedal(sources, buttons, pedalOf(step["pedal"]), *sourceIn(step["to"]), right);
                const std::string refused = done.refused == PedalRebound::Refused::No ? ""
                                            : done.refused == PedalRebound::Refused::SteeringStick
                                                ? "steerStick"
                                                : nameOf(done.other);
                CHECK(step["refused"] == (refused.empty() ? Json(nullptr) : Json(refused)));
                refusals.insert(refused);
                sources = done.sources;
                buttons = done.buttons;
            } else if (way == "set") {
                sources = withPedalSet(sources, step["set"] == "stick" ? PedalSet::Stick : PedalSet::Triggers,
                                       right);
                buttons = freePedalButtons(buttons, sources);
            } else {
                right = !right;
                sources = pedalsOffSteeringStick(sources, right);
            }
            CAPTURE(step);
            REQUIRE(jsonOf(buttons) == expected);
            REQUIRE(jsonOf(sources) == step["sources"]);
            CHECK(right == (step["steer"] == "right"));
            const PadLayout* layout = matchPadLayout(buttons, sources, right);
            CHECK(step["layout"] ==
                  (layout && layout != &padLayouts().front() ? Json(layout->id) : Json(nullptr)));
            const auto set = matchPedalSet(sources, right);
            CHECK(step["set2"] == (!set ? Json(nullptr) : *set == PedalSet::Stick ? "stick" : "triggers"));
            CHECK(Json(pedalStickClicks(sources)) == step["clicks"]);
            const std::vector<int> clicks = pedalStickClicks(sources);
            CHECK(pedalOnRightStick(sources) == (std::ranges::find(clicks, 11) != clicks.end()));
            steps++;
        }
    }
    CHECK(steps == 2400);
    CHECK(refusals == std::set<std::string>{"", "steerStick", "throttle", "brake"});
}

TEST_CASE("the port's own gamepad layout: the pedals on the right stick, the view on the top button") {
    const PadLayout& own = padLayouts().front();
    CHECK(matchPadLayout(defaultPadButtons(), defaultPedals(), false) == &own);
    CHECK(matchPadLayout(defaultPadButtons(), pedalSet(PedalSet::Stick, true), true) == &own);
    CHECK(matchPadLayout(defaultPadButtons(), pedalSet(PedalSet::Triggers), false) == nullptr);
    CHECK(buttonOf(own.buttons, PadAction::ShiftUp) == 0);
    CHECK(buttonOf(own.buttons, PadAction::ShiftDown) == 2);
    CHECK(buttonOf(own.buttons, PadAction::Camera) == 3);
    CHECK(buttonOf(own.buttons, PadAction::Pause) == 9);
    CHECK(buttonOf(own.buttons, PadAction::Restart) == 8);
    CHECK(buttonOf(own.buttons, PadAction::Headlights) == 10);
    CHECK(buttonOf(own.buttons, PadAction::Hud) == 4);
    // One action each
    for (const PadLayout& layout : padLayouts()) {
        std::set<int> seen;
        for (const auto& button : layout.buttons)
            if (button)
                CHECK(seen.insert(*button).second);
    }
}

TEST_CASE("a wheel's buttons are bound as the web's captureWheelButton binds them") {
    const auto jsonOfButton = [](const std::optional<WheelButton>& b) -> Json {
        if (!b)
            return nullptr;
        const char* direction = b->direction == 1   ? "up"
                                : b->direction == 2 ? "right"
                                : b->direction == 4 ? "down"
                                                    : "left";
        return b->button >= 0 ? Json{{"padId", b->device}, {"button", b->button}}
                              : Json{{"padId", b->device},
                                     {"button", -1},
                                     {"hat", {{"axis", b->hat}, {"dir", direction}}}};
    };
    int gears = 0;
    for (const Json& run : reference()["wheelRuns"]) {
        WheelButtons buttons;
        Json expected = Json::object();
        for (std::size_t i = 0; i < kPadActions; i++)
            expected[idOf(static_cast<PadAction>(i))] = nullptr;
        for (const Json& step : run) {
            expected.update(step["changed"]);
            const Json& to = step["binding"];
            WheelButton button{to["padId"], to["button"], -1, 0};
            if (to.contains("hat")) {
                const std::string way = to["hat"]["dir"];
                button.hat = to["hat"]["axis"];
                button.direction = way == "up" ? 1 : way == "right" ? 2 : way == "down" ? 4 : 8;
            }
            const WheelRebound done = rebindWheelButton(buttons, *padActionOf(step["action"]), button);
            CHECK(done.gearForNeutral == (step["movedFrom"] == "gear"));
            gears += done.gearForNeutral ? 1 : 0;
            if (!done.gearForNeutral)
                CHECK(step["movedFrom"] == (done.movedFrom ? Json(idOf(*done.movedFrom)) : Json(nullptr)));
            buttons = done.buttons;
            for (std::size_t i = 0; i < kPadActions; i++)
                REQUIRE(jsonOfButton(buttons[i]) == expected[idOf(static_cast<PadAction>(i))]);
        }
    }
    CHECK(gears > 5);
}

TEST_CASE("a clutch that would land on a pedal as the sticks swap is let go") {
    // The throttle and the clutch on the two sticks' same half: off the left one, the clutch comes onto the
    // throttle
    const PedalSources sources{.throttle = PedalSource{true, 3, -1},
                               .brake = PedalSource{false, 6, 0},
                               .clutch = PedalSource{true, 1, -1}};
    const PedalSources now = pedalsOffSteeringStick(sources, false);
    CHECK(now.throttle == sources.throttle);
    CHECK(now.brake == sources.brake);
    CHECK_FALSE(now.clutch.has_value());
}

TEST_CASE("a G29 starts with its paddles for the gears, Share for a new run and Options for the pause menu") {
    const auto at = [](PadAction action) {
        return defaultWheelButtons()[static_cast<std::size_t>(action)].value_or(WheelButton{}).button;
    };
    CHECK(at(PadAction::ShiftUp) == 4);
    CHECK(at(PadAction::ShiftDown) == 5);
    CHECK(at(PadAction::Camera) == 3);
    CHECK(at(PadAction::Restart) == 8);
    CHECK(at(PadAction::Pause) == 9);
}
