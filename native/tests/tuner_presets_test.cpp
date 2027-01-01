// The presets of the car's dials against the web's (tests/mfd_reference.json, from tools/mfd-reference.ts)
#include "content/player_settings.hpp"
#include "content/tuner_presets.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>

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
    if (const auto mode = dials.find("ersMode"); mode != dials.end())
        out[static_cast<std::size_t>(TunerDial::EnergyMode)] = energyOnDial(static_cast<EnergyMode>(
            std::ranges::find(kEnergyModeNames, mode->get<std::string>()) - kEnergyModeNames.begin()));
    return out;
}

void sameAs(const TunerPreset& preset, const Json& expected) {
    CAPTURE(expected.dump());
    CHECK(preset.id == expected["id"].get<std::string>());
    CHECK(preset.name == expected["name"].get<std::string>());
    CHECK(preset.shortLabel == expected["shortLabel"].get<std::string>());
    const Json& patch = expected["patch"];
    CHECK(preset.dials == tunerIn(patch));
    CHECK(preset.driveMode.has_value() == patch.contains("driveMode"));
    if (preset.driveMode && patch.contains("driveMode"))
        CHECK(*preset.driveMode == patch["driveMode"].get<double>());
}

} // namespace

TEST_CASE("the presets of the car's dials are read, put on, found and taken as the web's") {
    for (std::size_t i = 0; i < kTunerPresets; i++)
        sameAs(usualTunerPresets()[i], reference()["usual"][i]);
    std::size_t matched = 0;
    std::size_t n = 0;
    std::vector<Json> files = reference()["files"];
    for (const Json& c : reference()["formulaFiles"])
        files.push_back(c);
    for (const Json& c : files) {
        CAPTURE(c["raw"].dump());
        const PlayerSettings settings = parsePlayerSettings(Json{{"tunerPresets", c["raw"]}}.dump());
        const TunerPresets& presets = settings.tunerPresets;
        const GarageTuner car = tunerIn(c["tuner"]);
        for (std::size_t i = 0; i < kTunerPresets; i++) {
            sameAs(presets[i], c["presets"][i]);
            CHECK(presetFor(presets[i], car) == tunerIn(c["puts"][i]));
        }
        const auto at = matchingPreset(presets, car);
        CHECK((at ? static_cast<int>(*at) : -1) == c["at"].get<int>());
        matched += at ? 1 : 0;
        sameAs(capturedPreset(presets[n++ % kTunerPresets], car), c["captured"]);
    }
    CHECK(matched > 150);
    CHECK(matched < 480);
}

TEST_CASE("a preset is taken without an electric motor's dials, the brake bias to a tenth") {
    GarageTuner car;
    const auto put = [&car](TunerDial dial, double value) { car[static_cast<std::size_t>(dial)] = value; };
    put(TunerDial::BrakeBiasPct, 56.04);
    put(TunerDial::MotorDeployKw, 120.0);
    put(TunerDial::RegenKw, 80.0);
    GarageTuner wanted;
    wanted[static_cast<std::size_t>(TunerDial::BrakeBiasPct)] = 56.0;
    CHECK(capturedPreset(usualTunerPresets()[0], car).dials == wanted);
}

TEST_CASE("the presets, the pit plans and the menu's tab are kept in the settings file") {
    const auto folder = std::filesystem::temp_directory_path() / "lcd-presets-test";
    std::filesystem::create_directories(folder);
    SettingsFile file(folder / "settings.json");
    PlayerSettings mine;
    mine.tunerPresets[1].name = "Noite";
    mine.tunerPresets[1].dials[static_cast<std::size_t>(TunerDial::BrakeBiasPct)] = 56.5;
    mine.tunerPresets[2].dials = {};
    mine.tunerPresets[2].dials[static_cast<std::size_t>(TunerDial::TractionLevel)] = 3.0;
    mine.tunerPresets[2].dials[static_cast<std::size_t>(TunerDial::AbsLevel)] = 0.0;
    mine.tunerPresets[3].dials[static_cast<std::size_t>(TunerDial::EnergyMode)] =
        energyOnDial(EnergyMode::LiftAndCoast);
    mine.tunerPresets[3].driveMode = 2.0;
    mine.mfdTab = "car";
    mine.pitPlans[0] = {.compound = lcd::CompoundSlot::Wet, .repair = false};
    mine.pitPlans[2].repair = !mine.pitPlans[2].repair;
    mine.pitGuide = false;
    mine.mfdSheet = "tyre";
    mine.mfdFolds = true;
    file.save(mine);
    CHECK(file.load() == mine);
    std::filesystem::remove_all(folder);
    // Anything else is no tab
    CHECK(parsePlayerSettings(R"({"desktop": {"mfdTab": "race", "mfdSheet": "energy"}})") == PlayerSettings{});
    CHECK(parsePlayerSettings(R"({"desktop": {"mfdTab": "pit"}})").mfdTab == "pit");
    CHECK(parsePlayerSettings(R"({"desktop": {"racingLinePage": "order"}})").racingLinePage == "order");
    CHECK(parsePlayerSettings(R"({"desktop": {"racingLinePage": "laps"}})").racingLinePage == "tyres");
    CHECK(parsePlayerSettings(R"({"desktop": {"endurancePage": "laps"}})").endurancePage == "laps");
    // And no plan: the usual ones stand in for what can't be read, each for itself
    const auto plans = [](const char* json) { return parsePlayerSettings(json).pitPlans; };
    CHECK(plans(R"({"desktop": {"pitPlans": 3}})") == lcd::kUsualPitPlans);
    lcd::PitPlans second = lcd::kUsualPitPlans;
    second[1] = {.compound = lcd::CompoundSlot::Soft, .repair = true};
    CHECK(plans(R"({"desktop": {"pitPlans": [7, {"compound": "soft", "repair": true}]}})") == second);
    second[1].compound = lcd::kUsualPitPlans[1].compound;
    CHECK(plans(R"({"desktop": {"pitPlans": [null, {"compound": "slick", "repair": true}]}})") == second);
}
