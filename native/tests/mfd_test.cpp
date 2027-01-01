// The in-car menu's rules against the web's (tests/mfd_reference.json, from tools/mfd-reference.ts)
#include "content/player_settings.hpp"
#include "input/extra_switches.hpp"
#include "input/mfd.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>

using namespace lcd;

namespace {

using Json = nlohmann::json;

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/mfd_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

GarageTuner tunerIn(const Json& dials) {
    GarageTuner out;
    for (std::size_t i = 0; i < kNumberDials; i++)
        if (const auto found = dials.find(kTunerDialNames[i]); found != dials.end())
            out[i] = found->get<double>();
    if (const auto mode = dials.find("ersMode"); mode != dials.end()) {
        const auto at = std::ranges::find(kEnergyModeNames, mode->get<std::string>());
        REQUIRE(at != kEnergyModeNames.end());
        out[static_cast<std::size_t>(TunerDial::EnergyMode)] =
            energyOnDial(static_cast<EnergyMode>(at - kEnergyModeNames.begin()));
    }
    return out;
}

const std::map<std::string, MfdPress> kPresses{{"up", MfdPress::Up},        {"down", MfdPress::Down},
                                               {"left", MfdPress::Left},    {"right", MfdPress::Right},
                                               {"page", MfdPress::NextTab}, {"toggle", MfdPress::Toggle},
                                               {"mfdUp", MfdPress::Up},     {"mfdDown", MfdPress::Down},
                                               {"mfdPrev", MfdPress::Left}, {"mfdNext", MfdPress::Right}};

ButtonActions::Frame frameOf(const Json& held, const Json& pressed) {
    ButtonActions::Frame out;
    for (const Json& id : held)
        add(out.held, *padActionOf(id.get<std::string>()));
    for (const Json& id : pressed)
        add(out.pressed, *padActionOf(id.get<std::string>()));
    return out;
}

} // namespace

TEST_CASE("the menu lists a car's own dials, and each steps, fills its bar and is written as the web's") {
    std::size_t ends = 0;
    std::size_t off = 0;
    std::vector<Json> cars = reference()["cars"];
    for (const char* more : {"hybrids", "formulas"})
        for (const Json& car : reference()[more])
            cars.push_back(car);
    REQUIRE(cars.size() == 280);
    for (const Json& car : cars) {
        const GarageTuner tuner = tunerIn(car["tuner"]);
        MotorSteps motor;
        if (car.contains("steps"))
            motor = {car["steps"][0].get<std::vector<double>>(), car["steps"][1].get<std::vector<double>>()};
        const std::vector<CarDial> dials = carDials(tuner, car["presets"].get<bool>(), motor);
        REQUIRE(dials.size() == car["dials"].size());
        for (std::size_t i = 0; i < dials.size(); i++) {
            const Json& expected = car["dials"][i];
            const CarDial dial = dials[i];
            CAPTURE(expected.dump());
            CHECK(idOf(dial) == expected["id"].get<std::string>());
            CHECK(isRare(dial) == expected["rare"].get<bool>());
            CHECK(dialText(tuner, dial) == expected["text"].get<std::string>());
            CHECK(isOff(tuner, dial) == (expected["text"] == "OFF"));
            off += isOff(tuner, dial) ? 1 : 0;
            CHECK(dialFill(tuner, dial, motor).share == expected["fill"]["frac"].get<double>());
            CHECK(dialFill(tuner, dial, motor).pieces == expected["fill"]["segments"].get<int>());
            for (std::size_t way = 0; way < 2; way++) {
                const auto step = dialStep(tuner, dial, way == 0 ? -1 : 1, motor);
                CHECK(step.has_value() == !expected["steps"][way].is_null());
                if (step && !expected["steps"][way].is_null())
                    CHECK(*step == tunerIn(expected["steps"][way]));
                ends += step ? 0 : 1;
            }
        }
    }
    CHECK(ends > 200);
    CHECK(off > 20);
}

TEST_CASE("the dials are called as the web's") {
    for (const CarDial dial :
         {CarDial::MotorDrive, CarDial::MotorCharge, CarDial::BrakeBias, CarDial::Traction, CarDial::Abs,
          CarDial::EngineMap, CarDial::Energy, CarDial::TractionCut, CarDial::TractionSlip,
          CarDial::DiffEntry, CarDial::DiffMid, CarDial::DiffExit, CarDial::Preset}) {
        const Json& expected = reference()["words"][idOf(dial)];
        const DialWords& words = wordsOf(dial);
        CHECK(words.title == expected["title"].get<std::string>());
        CHECK(words.brief == expected["short"].get<std::string>());
        CHECK(words.low == expected["low"].get<std::string>());
        CHECK(words.high == expected["high"].get<std::string>());
    }
    std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/mfd_sheets_reference.json");
    const Json sheets = Json::parse(in);
    REQUIRE(sheets["closed"].size() == 80);
    for (const Json& c : sheets["closed"]) {
        std::vector<std::string> line{"MFD", "Car"};
        for (const std::string& part : dialsSummary(tunerIn(c["tuner"])))
            line.push_back(part);
        CHECK(line == c["car"].get<std::vector<std::string>>());
    }
    // A car without them
    CHECK(dialsSummary({}).empty());
}

TEST_CASE("a press moves round the menu as the web's does") {
    std::size_t turned = 0;
    for (const Json& run : reference()["navRuns"]) {
        constexpr std::array kNames{"rel", "stnd", "tyre", "energy", "radar"};
        std::vector<MfdSheet> sheets;
        for (const Json& name : run["sheets"])
            sheets.push_back(
                static_cast<MfdSheet>(std::ranges::find(kNames, name.get<std::string>()) - kNames.begin()));
        MfdNav nav;
        nav.folded = run["folded"].get<bool>();
        for (const Json& step : run["steps"]) {
            const MfdMove move =
                mfdPress(nav, kPresses.at(step[1].get<std::string>()), step[0].get<int>(), false, {}, sheets);
            nav = move.nav;
            CAPTURE(step.dump());
            CHECK(nav.folded == step[2].get<bool>());
            CHECK((nav.tab == MfdTab::Car ? "car" : "info") == step[3].get<std::string>());
            CHECK(nav.row == step[4].get<int>());
            CHECK(kNames[static_cast<std::size_t>(nav.sheet)] == step[5].get<std::string>());
            CHECK(move.turns == step[6].get<int>());
            turned += move.turns != 0 ? 1 : 0;
        }
    }
    CHECK(turned > 100);
}

TEST_CASE("with a pit lane the menu has a Pit tab") {
    constexpr std::array kTabs{"car", "pit", "info"};
    std::size_t turned = 0;
    std::size_t gone = 0;
    std::size_t scrolled = 0;
    for (const Json& run : reference()["pitRuns"]) {
        MfdNav nav;
        for (const Json& step : run) {
            const bool pit = step[1].get<bool>();
            gone += nav.tab == MfdTab::Pit && !pit ? 1 : 0;
            const MfdMove move = mfdPress(nav, kPresses.at(step[2].get<std::string>()), step[0].get<int>(),
                                          pit, {step[9].get<int>(), step[10].get<int>()});
            nav = move.nav;
            CAPTURE(step.dump());
            CHECK(nav.folded == step[3].get<bool>());
            CHECK(kTabs[static_cast<std::size_t>(nav.tab)] == step[4].get<std::string>());
            CHECK(nav.row == step[5].get<int>());
            CHECK(nav.pitRow == step[6].get<int>());
            CHECK(std::array{"rel", "stnd", "tyre"}[static_cast<std::size_t>(nav.sheet)] ==
                  step[7].get<std::string>());
            CHECK(move.turns == step[8].get<int>());
            CHECK(nav.scroll == step[11].get<int>());
            scrolled += nav.scroll != 0 ? 1 : 0;
            turned += nav.tab == MfdTab::Pit && move.turns != 0 ? 1 : 0;
        }
    }
    CHECK(turned > 100);
    CHECK(gone > 5);
    CHECK(scrolled > 100);
}

namespace {

CompoundSlot slotOf(const Json& name) {
    const auto at = std::ranges::find(kCompoundSlotNames, name.get<std::string>());
    REQUIRE(at != kCompoundSlotNames.end());
    return static_cast<CompoundSlot>(at - kCompoundSlotNames.begin());
}
PitPlans plansIn(const Json& list) {
    PitPlans out;
    REQUIRE(list.size() == out.size());
    for (std::size_t i = 0; i < out.size(); i++)
        out[i] = {slotOf(list[i]["compound"]), list[i]["repair"].get<bool>()};
    return out;
}
PitOrders ordersIn(const Json& from) {
    return {slotOf(from["nextCompound"]), from["repairDamage"].get<bool>(), from["boxRequested"].get<bool>()};
}

} // namespace

TEST_CASE("the Pit tab's rows change a stop and its plans as the web's do") {
    std::size_t edited = 0;
    for (const Json& run : reference()["planRuns"]) {
        PitPlans plans = plansIn(run["start"]["plans"]);
        PitOrders orders = ordersIn(run["start"]["orders"]);
        for (const Json& step : run["steps"]) {
            CAPTURE(step.dump());
            const PitPlans before = plans;
            const PitOrders was = orders;
            const bool changed =
                pitStep(static_cast<PitRow>(step["row"].get<int>()), step["dir"].get<int>(), orders, plans);
            // The web's says so of a step to a plan just like the last, too
            CHECK((!changed || step["changed"].get<bool>()));
            CHECK(changed == (orders != was));
            CHECK(orders == ordersIn(step["orders"]));
            CHECK(plans == plansIn(step["plans"]));
            const auto at = matchingPlan(plans, orders);
            CHECK((at ? static_cast<int>(*at) : -1) == step["at"].get<int>());
            edited += plans == before ? 0 : 1;
        }
    }
    CHECK(edited > 100);
}

TEST_CASE("the plans are kept in the settings, and a compound that no car has is the usual one") {
    for (const Json& c : reference()["keptPlans"]) {
        CAPTURE(c.dump());
        const PlayerSettings settings = parsePlayerSettings(Json{{"desktop", {{"pitPlans", c["raw"]}}}}.dump());
        CHECK(settings.pitPlans == plansIn(c["plans"]));
    }
    CHECK(parsePlayerSettings("{}").pitPlans == kUsualPitPlans);
}

TEST_CASE("held, the menu's ways repeat and its button opens or closes it") {
    std::size_t repeats = 0;
    std::size_t pages = 0;
    std::size_t toggles = 0;
    for (const Json& run : reference()["buttonRuns"]) {
        MfdRepeat repeat;
        MfdButton button;
        for (const Json& f : run) {
            const ButtonActions::Frame frame = frameOf(f[2], f[3]);
            const double now = f[0].get<double>();
            CAPTURE(f.dump());
            const std::vector<MfdPress> fired = repeat.update(frame, now, f[1].get<bool>());
            REQUIRE(fired.size() == f[4].size());
            for (std::size_t i = 0; i < fired.size(); i++)
                CHECK(fired[i] == kPresses.at(f[4][i].get<std::string>()));
            repeats += fired.size() > f[3].size() ? 1 : 0;
            const auto page = button.update(frame, now, f[1].get<bool>());
            CHECK(page.has_value() == !f[5].is_null());
            if (page && !f[5].is_null())
                CHECK(*page == kPresses.at(f[5].get<std::string>()));
            pages += page == MfdPress::NextTab ? 1 : 0;
            toggles += page == MfdPress::Toggle ? 1 : 0;
        }
    }
    CHECK(repeats > 50);
    CHECK(pages > 5);
    CHECK(toggles > 5);
}

TEST_CASE("a dial left on its original key goes by the character typed") {
    std::size_t found = 0;
    for (const Json& c : reference()["typed"]) {
        KeyBindings keys = keyLayout(KeyLayout::Wasd);
        for (const auto& [id, codes] : c["keys"].items())
            keysOf(keys, *keyActionOf(id)) = codes.get<std::vector<std::string>>();
        CAPTURE(c.dump());
        const auto press = pressTyped(keys, c["character"].get<std::string>(), c["code"].get<std::string>());
        CHECK(press.has_value() == !c["dial"].is_null());
        if (press && !c["dial"].is_null())
            CHECK(*press == kPresses.at(c["dial"].get<std::string>()));
        found += press ? 1 : 0;
    }
    CHECK(found > 40);
    for (const Json& c : reference()["labels"])
        CHECK(originalDialLabel(*keyActionOf(c[0].get<std::string>()), c[1].get<std::string>()) ==
              c[2].get<std::string>());
    CHECK(originalDialLabel(KeyAction::Camera, "Equal").empty());
}

TEST_CASE("a car's extra switches open its panels only at rest") {
    const auto setOf = [](const Json& list) {
        ExtraSwitches::Set out;
        for (std::size_t i = 0; i < out.size(); i++)
            out[i] = list[i].get<bool>();
        return out;
    };
    std::size_t refused = 0;
    for (const Json& run : reference()["switchRuns"]) {
        ExtraSwitches switches(setOf(run["there"]), setOf(run["opens"]), setOf(run["start"]));
        for (const Json& step : run["steps"]) {
            CAPTURE(step.dump());
            if (step[0] == "press") {
                const auto now = switches.press(step[1].get<std::size_t>(), step[2].get<double>());
                CHECK(now.has_value() == !step[3].is_null());
                if (now && !step[3].is_null())
                    CHECK(*now == step[3].get<bool>());
                refused += now ? 0 : 1;
            } else if (step[0] == "move") {
                switches.move(step[2].get<double>());
            } else if (step[0] == "shut") {
                switches.shut();
            }
            CHECK(switches.on() == setOf(step[4]));
        }
    }
    CHECK(refused > 100);
    CHECK_FALSE(ExtraSwitches().press(0, 0.0));
    CHECK_FALSE(ExtraSwitches({true}, {}, {}).press(8, 0.0));
}
