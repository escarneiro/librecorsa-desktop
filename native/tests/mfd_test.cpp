// The in-car menu's rules against the web's (tests/mfd_reference.json, from tools/mfd-reference.ts)
#include "input/extra_switches.hpp"
#include "input/mfd.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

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
    for (std::size_t i = 0; i < kTunerDials; i++)
        if (const auto found = dials.find(kTunerDialNames[i]); found != dials.end())
            out[i] = found->get<double>();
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
    for (const Json& car : reference()["cars"]) {
        const GarageTuner tuner = tunerIn(car["tuner"]);
        const std::vector<CarDial> dials = carDials(tuner, car["presets"].get<bool>());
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
            CHECK(dialFill(tuner, dial).share == expected["fill"]["frac"].get<double>());
            CHECK(dialFill(tuner, dial).pieces == expected["fill"]["segments"].get<int>());
            for (std::size_t way = 0; way < 2; way++) {
                const auto step = dialStep(tuner, dial, way == 0 ? -1 : 1);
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
         {CarDial::BrakeBias, CarDial::Traction, CarDial::Abs, CarDial::EngineMap, CarDial::TractionCut,
          CarDial::TractionSlip, CarDial::DiffEntry, CarDial::DiffMid, CarDial::DiffExit, CarDial::Preset}) {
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
        MfdNav nav;
        nav.folded = run["folded"].get<bool>();
        for (const Json& step : run["steps"]) {
            const MfdMove move = mfdPress(nav, kPresses.at(step[1].get<std::string>()), step[0].get<int>());
            nav = move.nav;
            CAPTURE(step.dump());
            CHECK(nav.folded == step[2].get<bool>());
            CHECK((nav.tab == MfdTab::Car ? "car" : "info") == step[3].get<std::string>());
            CHECK(nav.row == step[4].get<int>());
            CHECK(std::array{"rel", "stnd", "tyre"}[static_cast<std::size_t>(nav.sheet)] ==
                  step[5].get<std::string>());
            CHECK(move.turns == step[6].get<int>());
            turned += move.turns != 0 ? 1 : 0;
        }
    }
    CHECK(turned > 100);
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
