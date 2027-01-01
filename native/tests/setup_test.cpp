// The engineer's garage against the web version's (tools/setup-reference.ts): saved setups read back, the Scirocco's
// setup sheet, and cars with setups on. Drives with setups are in driven_car_test.cpp.
#include "content/car_file.hpp"
#include "content/garage_file.hpp"
#include "content/setup_share.hpp"
#include "content/track_file.hpp"
#include "sim/car_setup.hpp"
#include "sim/driven_car.hpp"
#include "sim/setup_sheet.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <optional>
#include <random>
#include <string>
#include <utility>
#include <vector>

namespace {

const std::filesystem::path kRepository = LCD_REPOSITORY;
using Json = nlohmann::json;

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(kRepository / "native/tests/setup_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

/// To the bit, but for -0 (JSON can't say it); NaN is the same as NaN
bool same(double native, const Json& web) {
    if (web.is_null())
        return std::isnan(native);
    return native == web.get<double>();
}

lcd::ChassisSetup chassisOf(const Json& values) {
    lcd::ChassisSetup out;
    for (std::size_t i = 0; i < lcd::kChassisFields; i++)
        out.values[i] = values.at(i);
    return out;
}

/// null for NaN, which JSON can't write
double numberOf(const Json& value) {
    return value.is_null() ? NAN : value.get<double>();
}

lcd::TyreSetup tyresOf(const Json& values) {
    return {.pressures = {numberOf(values.at(0)), numberOf(values.at(1)), numberOf(values.at(2)),
                          numberOf(values.at(3))},
            .frontCamber = numberOf(values.at(4)),
            .rearCamber = numberOf(values.at(5))};
}

lcd::GarageTuner tunerOf(const Json& values) {
    lcd::GarageTuner out;
    for (std::size_t i = 0; i < lcd::kNumberDials; i++)
        if (!values.at(i).is_null())
            out[i] = values.at(i).get<double>();
    return out;
}

std::vector<double> valuesOf(const lcd::TyreSetup& t) {
    return {t.pressures[0], t.pressures[1], t.pressures[2], t.pressures[3], t.frontCamber, t.rearCamber};
}

const lcd::CarData& scirocco() {
    static const lcd::CarData car = lcd::ownCar("vw-scirocco-gtx");
    return car;
}

std::vector<lcd::SetupRow> rowsOf(const std::vector<lcd::SetupGroup>& sheet) {
    std::vector<lcd::SetupRow> out;
    for (const lcd::SetupGroup& group : sheet)
        out.insert(out.end(), group.rows.begin(), group.rows.end());
    return out;
}

} // namespace

TEST_CASE("the field names are the web version's") {
    const Json& names = reference().at("chassisFields");
    REQUIRE(names.size() == lcd::kChassisFields);
    for (std::size_t i = 0; i < lcd::kChassisFields; i++)
        CHECK(names[i] == lcd::kChassisFieldNames[i]);
}

TEST_CASE("an offset that isn't a number is none") {
    using F = lcd::ChassisField;
    for (const double nothing : {NAN, INFINITY, -INFINITY}) {
        CHECK(lcd::clampedChassisValue(F::SpringFrontPct, nothing) == 0.0);
        CHECK(lcd::clampedChassisValue(F::ArbRearPct, nothing) == 0.0);
    }
    CHECK(lcd::clampedChassisValue(F::ArbRearPct, -1e300) == lcd::kBarDetached);
    CHECK(lcd::clampedChassisValue(F::SpringFrontPct, 1e300) == 30.0);
}

TEST_CASE("saved setups read back as in the web version") {
    for (const Json& one : reference().at("saved").at("chassis")) {
        const std::string text = one.at("text");
        const lcd::ChassisSetup read = lcd::readChassisSetup(text);
        for (std::size_t i = 0; i < lcd::kChassisFields; i++)
            if (!same(read.values[i], one.at("read")[i])) {
                FAIL_CHECK(text << ": " << lcd::kChassisFieldNames[i] << " is " << read.values[i] << ", the web's "
                                << one.at("read")[i]);
                break;
            }
        // And it reads back as itself once written
        CHECK(lcd::readChassisSetup(lcd::chassisSetupText(read)) == read);
    }
    const lcd::TyreSetupLimits ranges = lcd::sheetTyreRanges(scirocco().garage.sheet);
    for (const Json& one : reference().at("saved").at("tyres")) {
        const std::string text = one.at("text");
        const std::optional<lcd::TyreSetup> read = lcd::readTyreSetup(text, ranges);
        INFO(text);
        REQUIRE(read.has_value() == !one.at("read").is_null());
        if (!read)
            continue;
        const std::vector<double> values = valuesOf(*read);
        for (std::size_t i = 0; i < values.size(); i++)
            CHECK(same(values[i], one.at("read")[i]));
        CHECK(lcd::readTyreSetup(lcd::tyreSetupText(*read), ranges) == read);
    }
}

TEST_CASE("the garage keeps a setup per model") {
    std::random_device random;
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() / ("lcd-garage-" + std::to_string(random()));
    std::filesystem::create_directories(folder);
    const std::filesystem::path path = folder / "garage.json";
    const lcd::TyreSetupLimits ranges;
    using F = lcd::ChassisField;

    lcd::GarageFile garage(path);
    CHECK(garage.chassis("vw-scirocco-gtx") == lcd::ChassisSetup{});
    CHECK_FALSE(garage.tyres("vw-scirocco-gtx", ranges));

    // Someone else's entry in it stays
    std::ofstream(path) << R"({"other": 3, "lc.garage.chassis.lc26": "{\"springFrontPct\":6}"})";
    lcd::ChassisSetup chassis;
    chassis[F::SpringFrontPct] = 4.5;
    chassis[F::TyreBlankets] = -1.0;
    garage.keep("vw-scirocco-gtx", chassis);
    const lcd::TyreSetup tyres{.pressures = {27.1, 27.2, 26.3, 26.4}, .frontCamber = -2.5, .rearCamber = -1.5};
    garage.keep("vw-scirocco-gtx", tyres);

    const lcd::GarageFile again(path);
    CHECK(again.chassis("vw-scirocco-gtx") == chassis);
    const std::optional<lcd::TyreSetup> read = again.tyres("vw-scirocco-gtx", ranges);
    REQUIRE(read);
    CHECK(read->pressures == tyres.pressures);
    CHECK(read->frontCamber == tyres.frontCamber);
    CHECK(read->rearCamber == tyres.rearCamber);
    CHECK(again.chassis("lc26")[F::SpringFrontPct] == 6.0);
    CHECK(again.chassis("bmw-m1-procar") == lcd::ChassisSetup{});
    const nlohmann::json doc = nlohmann::json::parse(std::ifstream(path));
    CHECK(doc.at("other") == 3);
    CHECK(doc.contains("bugesera.tyreSetup.vw-scirocco-gtx"));
    CHECK(lcd::GarageFile::tyresKey("lc26") == "bugesera.tyreSetup");

    // A file that isn't JSON is as none, and keeping into it starts it again
    std::ofstream(path) << "not json";
    CHECK(lcd::GarageFile(path).chassis("vw-scirocco-gtx") == lcd::ChassisSetup{});
    garage.keep("vw-scirocco-gtx", chassis);
    CHECK(lcd::GarageFile(path).chassis("vw-scirocco-gtx") == chassis);

    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
}

TEST_CASE("a car keeps its setups by its base model") {
    CHECK(lcd::ownCar("vw-scirocco-gtx").model == "vw-scirocco-gtx");
    CHECK(lcd::changedCar("vw-scirocco-gtx", R"({"format": 1, "profile": {"config": {"screenName": "Made up"}}})").model ==
          "vw-scirocco-gtx");
}

/// A tyre value or dial as the reference writes it, "NaN" for one that isn't a number, as `same` takes NaN (null)
Json orNaN(const Json& value) {
    return value.is_number() ? value : Json();
}

/// The same numbers written the same way: whole ones as integers, as JSON.stringify writes them
bool sameKinds(const Json& a, const Json& b) {
    if (a.is_number() && b.is_number())
        return a.is_number_float() == b.is_number_float();
    if (a.is_object() && b.is_object()) {
        for (const auto& [key, value] : a.items())
            if (b.contains(key) && !sameKinds(value, b.at(key)))
                return false;
        return true;
    }
    if (a.is_array() && b.is_array() && a.size() == b.size()) {
        for (std::size_t i = 0; i < a.size(); i++)
            if (!sameKinds(a[i], b[i]))
                return false;
        return true;
    }
    return true;
}

TEST_CASE("saved setups are read, written and loaded as in the web version") {
    const lcd::GarageData& garage = scirocco().garage;
    std::size_t lists = 0;
    std::size_t loads = 0;
    for (const Json& one : reference().at("presets")) {
        CAPTURE(lists);
        const std::vector<lcd::GaragePreset> read = lcd::readGaragePresets(one.at("text").get<std::string>(), garage);
        const Json& web = one.at("loaded");
        REQUIRE(read.size() == web.size());
        const std::vector<lcd::SetupGroup> sheet = lcd::sheetFor(garage.sheet, tyresOf(one.at("own")));
        const Json& now = one.at("current");
        const lcd::SetupState current{
            .chassis = chassisOf(now.at("chassis")), .tyres = tyresOf(now.at("tyres")), .tuner = tunerOf(now.at("tuner"))};
        for (std::size_t k = 0; k < read.size(); k++) {
            const lcd::GaragePreset& preset = read[k];
            const Json& their = web[k];
            CAPTURE(k);
            CHECK(preset.name == their.at("name").get<std::string>());
            for (std::size_t i = 0; i < lcd::kChassisFields; i++)
                CHECK(same(preset.chassis.values[i], their.at("chassis")[i]));
            CHECK(preset.tyres.has_value() == !their.at("tyres").is_null());
            if (preset.tyres && !their.at("tyres").is_null()) {
                const std::vector<double> values = valuesOf(*preset.tyres);
                for (std::size_t i = 0; i < values.size(); i++)
                    CHECK(same(values[i], orNaN(their.at("tyres")[i])));
            }
            for (std::size_t i = 0; i < lcd::kNumberDials; i++) {
                const Json& dial = their.at("tuner")[i];
                CHECK(preset.tuner[i].has_value() == !dial.is_null());
                if (preset.tuner[i] && !dial.is_null())
                    CHECK(same(*preset.tuner[i], orNaN(dial)));
            }
            // Loaded onto the car: where the web's own throws (damaged tyres), the car's own values instead
            const lcd::SetupState loaded = lcd::withPreset(sheet, current, preset.chassis, preset.tyres, preset.tuner);
            if (their.at("applied").is_string())
                continue;
            const Json& applied = their.at("applied");
            for (std::size_t i = 0; i < lcd::kChassisFields; i++)
                CHECK(same(loaded.chassis.values[i], applied.at("chassis")[i]));
            CHECK(valuesOf(loaded.tyres) == applied.at("tyres").get<std::vector<double>>());
            for (std::size_t i = 0; i < lcd::kNumberDials; i++)
                CHECK(same(loaded.tuner[i].value_or(NAN), applied.at("tuner")[i]));
            loads++;
        }
        // Written back as the web writes them (the same JSON, whatever its order)
        const Json written = Json::parse(lcd::garagePresetsText(read, "vw-scirocco-gtx"));
        const Json theirs = Json::parse(one.at("written").get<std::string>());
        CHECK(written == theirs);
        CHECK(sameKinds(written, theirs));
        lists++;
    }
    CHECK(lists == 400);
    CHECK(loads > 800);
}

namespace {

void checkAids(const std::string& model, const lcd::GarageData& garage, const Json& all) {
    std::random_device random;
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() / ("lcd-aids-" + std::to_string(random()));
    std::filesystem::create_directories(folder);
    const std::filesystem::path path = folder / "garage.json";
    const std::string key = lcd::GarageFile::aidsKey(model);
    // The entry as the file holds it, null for none
    const auto entry = [&path, &key]() {
        const Json doc = Json::parse(std::ifstream(path), nullptr, false);
        return doc.is_object() && doc.contains(key) ? doc.at(key) : Json();
    };
    // Text that isn't JSON (left as it was) as itself
    const auto parsedOrNull = [](const Json& text) {
        if (!text.is_string())
            return Json();
        const Json doc = Json::parse(text.get<std::string>(), nullptr, false);
        return doc.is_discarded() ? text : doc;
    };
    lcd::GarageFile file(path);
    std::size_t cases = 0;
    for (const Json& one : all) {
        CAPTURE(cases);
        std::ofstream(path) << Json{{key, one.at("text")}}.dump();
        for (std::size_t p = 0; p < 3; p++) {
            const std::string preset = std::array{"pro", "semi_pro", "assisted"}[p];
            const lcd::GarageTuner levels = file.aidLevels(model, preset, garage);
            for (std::size_t i = 0; i < lcd::kNumberDials; i++) {
                const Json& web = one.at("read")[p][i];
                CHECK(levels[i].has_value() == !web.is_null());
                if (levels[i] && !web.is_null())
                    CHECK(*levels[i] == web.get<double>());
            }
        }
        for (const Json& step : one.at("steps")) {
            const std::string preset = step.at("preset");
            if (step.contains("forget")) {
                file.forgetAidLevels(model, preset, garage);
            } else {
                lcd::GarageTuner levels{};
                for (std::size_t i = 0; i < lcd::kNumberDials; i++)
                    if (const Json& v = step.at("levels")[i]; !v.is_null())
                        levels[i] = v.is_number() ? v.get<double>() : NAN;
                file.keepAidLevels(model, preset, levels, garage);
            }
            // Its text the web's but for its numbers' writing: compared as JSON
            CHECK(parsedOrNull(entry()) == parsedOrNull(step.at("then")));
        }
        cases++;
    }
    CHECK(cases == 400);
    std::error_code ignored;
    std::filesystem::remove_all(folder, ignored);
}

} // namespace

TEST_CASE("the player's own aid levels are kept per car and preset as in the web version") {
    checkAids("vw-scirocco-gtx", scirocco().garage, reference().at("aids"));
    checkAids("amg-gt3", lcd::ownCar("amg-gt3").garage, reference().at("gt3Aids"));
    checkAids("nissan-r33-jgtc", lcd::ownCar("nissan-r33-jgtc").garage, reference().at("r33Aids"));
}

TEST_CASE("each assist preset shows the aids that the car can have on it") {
    std::size_t cases = 0;
    for (const Json& one : reference().at("presetRows")) {
        const std::string id = one.at("car");
        const std::string preset = one.at("preset");
        CAPTURE(id);
        CAPTURE(preset);
        const lcd::ShareCar* car = lcd::shareCar(id);
        REQUIRE(car);
        Json pages = Json::array();
        for (const lcd::SetupGroup& group : lcd::sheetOnPreset(car->garage.sheet, car->garage, preset)) {
            Json page = Json::array({group.id});
            for (const lcd::SetupRow& row : group.rows)
                page.push_back(row.id);
            pages.push_back(page);
        }
        CHECK(pages == one.at("pages"));
        cases++;
    }
    CHECK(cases == 24);
}

TEST_CASE("a bar that comes off is off at a click of 0 or less") {
    // As the web's arbParam: a hosted car's sheet starts the bar's row at 0 where the car allows it
    lcd::SetupRow row;
    row.id = "arbRearPct";
    row.kind = lcd::SetupRow::Kind::AntiRollBar;
    row.field = static_cast<std::size_t>(lcd::ChassisField::ArbRearPct);
    row.min = 0.0;
    row.max = 21.0;
    row.step = 1.0;
    const lcd::SetupState state{.chassis = {}, .tyres = {}, .tuner = {}};
    const auto written = [&](double click) {
        return lcd::withRowValue(row, state, click).chassis[lcd::ChassisField::ArbRearPct];
    };
    CHECK(written(0.0) == lcd::kBarDetached);
    CHECK(written(0.4) == lcd::kBarDetached);
    CHECK(written(-3.0) == lcd::kBarDetached);
    CHECK(written(0.6) == -50.0);
    CHECK(written(11.0) == 0.0);
    CHECK(lcd::rowValue(row, lcd::withRowValue(row, state, 0.0)) == 0.0);
    // Where it can't come off, 0 is the softest
    row.min = 1.0;
    CHECK(written(0.0) == -50.0);
}

namespace {

void checkSheet(const lcd::CarData& car, const Json& all) {
    std::size_t states = 0;
    for (const Json& one : all) {
        const std::vector<lcd::SetupGroup> sheet = lcd::sheetFor(car.garage.sheet, tyresOf(one.at("own")));
        const std::vector<lcd::SetupRow> rows = rowsOf(sheet);
        const lcd::SetupState state{
            .chassis = chassisOf(one.at("chassis")), .tyres = tyresOf(one.at("tyres")), .tuner = tunerOf(one.at("tuner"))};
        REQUIRE(rows.size() == one.at("values").size());
        CAPTURE(states);
        for (std::size_t k = 0; k < rows.size(); k++) {
            const lcd::SetupRow& row = rows[k];
            CAPTURE(row.id);
            CHECK(same(lcd::rowValue(row, state), one.at("values")[k]));
            // What the garage shows of it once in the sheet; a dial the state hasn't set has no text
            if (const double shown = lcd::rowValue(row, lcd::clampedToSheet(sheet, state)); std::isfinite(shown))
                CHECK(lcd::rowText(row, shown) == one.at("texts")[k].get<std::string>());
            const double value = one.at("sets")[k][0];
            const lcd::SetupState after = lcd::withRowValue(row, state, value);
            const double written = row.kind == lcd::SetupRow::Kind::Tuner ? after.tuner[row.field].value_or(NAN)
                                   : row.kind == lcd::SetupRow::Kind::Tyre ? valuesOf(after.tyres)[row.field]
                                                                           : after.chassis.values[row.field];
            CAPTURE(value);
            CHECK(same(written, one.at("sets")[k][1]));
        }
        const lcd::SetupState clamped = lcd::clampedToSheet(sheet, state);
        const Json& web = one.at("clamped");
        for (std::size_t i = 0; i < lcd::kChassisFields; i++) {
            CAPTURE(lcd::kChassisFieldNames[i]);
            CHECK(same(clamped.chassis.values[i], web.at("chassis")[i]));
            CHECK(same(lcd::clampedToSheet(sheet, state.chassis).values[i], one.at("chassisClamped")[i]));
        }
        CHECK(valuesOf(clamped.tyres) == web.at("tyres").get<std::vector<double>>());
        for (std::size_t i = 0; i < lcd::kNumberDials; i++) {
            CAPTURE(lcd::kTunerDialNames[i]);
            CHECK(clamped.tuner[i].has_value() == !web.at("tuner")[i].is_null());
            if (clamped.tuner[i])
                CHECK(same(*clamped.tuner[i], web.at("tuner")[i]));
        }
        states++;
    }
}

} // namespace

TEST_CASE("the setup sheet is the web version's") {
    REQUIRE(reference().at("sheets").size() == 250);
    checkSheet(scirocco(), reference().at("sheets"));
    REQUIRE(reference().at("r33Sheets").size() == 120);
    checkSheet(lcd::ownCar("nissan-r33-jgtc"), reference().at("r33Sheets"));
    REQUIRE(reference().at("r32Sheets").size() == 120);
    checkSheet(lcd::ownCar("nissan-r32-jtcc"), reference().at("r32Sheets"));
    for (const char* id : {"amg-gt3", "lc-gt3"}) {
        CAPTURE(id);
        REQUIRE(reference().at("gt3Sheets").at(id).size() == 120);
        checkSheet(lcd::ownCar(id), reference().at("gt3Sheets").at(id));
    }
    REQUIRE(reference().at("lmdhSheets").size() == 120);
    checkSheet(lcd::ownCar("lc-lmdh"), reference().at("lmdhSheets"));
    REQUIRE(reference().at("lc25Sheets").size() == 120);
    checkSheet(lcd::ownCar("lc25"), reference().at("lc25Sheets"));
    REQUIRE(reference().at("lc26Sheets").size() == 120);
    checkSheet(lcd::ownCar("lc26"), reference().at("lc26Sheets"));
}

namespace {

using Car = const lcd::DrivenCar&;
using Reading = std::function<double(Car)>;

/// What `readings` in the tool reads, by its names
const std::map<std::string, Reading>& readings() {
    static const std::map<std::string, Reading> all = [] {
        std::map<std::string, Reading> out;
        for (const bool front : {true, false}) {
            const std::string axle = front ? "front." : "rear.";
            const auto of = [front](Car c) -> const lcd::AxleData& {
                return front ? c.vehicle().car().front : c.vehicle().car().rear;
            };
            out[axle + "wheelRate"] = [of](Car c) { return of(c).springRate; };
            out[axle + "arb"] = [of](Car c) { return of(c).rollBar; };
            out[axle + "bumpStopRate"] = [of](Car c) { return of(c).bumpStop.rate; };
            out[axle + "bumpStopRange"] = [of](Car c) { return of(c).bumpStop.gap; };
            out[axle + "packerGap"] = [of](Car c) { return of(c).bumpStop.packers; };
            out[axle + "camber"] = [of](Car c) { return of(c).camber; };
            out[axle + "slowBump"] = [of](Car c) { return of(c).damper.slowBump; };
            out[axle + "fastBump"] = [of](Car c) { return of(c).damper.fastBump; };
            out[axle + "slowRebound"] = [of](Car c) { return of(c).damper.slowRebound; };
            out[axle + "fastRebound"] = [of](Car c) { return of(c).damper.fastRebound; };
            // NaN without a third spring
            const auto heave = [of](Car c, double lcd::HeaveSpring::* value) {
                const std::optional<lcd::HeaveSpring>& spring = of(c).heave;
                return spring ? (*spring).*value : NAN;
            };
            const auto heaveDamper = [of](Car c, double lcd::Damper::* value) {
                const std::optional<lcd::HeaveSpring>& spring = of(c).heave;
                return spring ? spring->damper.*value : NAN;
            };
            out[axle + "heaveRate"] = [heave](Car c) { return heave(c, &lcd::HeaveSpring::rate); };
            out[axle + "heavePackerGap"] = [heave](Car c) { return heave(c, &lcd::HeaveSpring::packerGap); };
            out[axle + "heaveSlowBump"] = [heaveDamper](Car c) { return heaveDamper(c, &lcd::Damper::slowBump); };
            out[axle + "heaveFastBump"] = [heaveDamper](Car c) { return heaveDamper(c, &lcd::Damper::fastBump); };
            out[axle + "heaveSlowRebound"] = [heaveDamper](Car c) {
                return heaveDamper(c, &lcd::Damper::slowRebound);
            };
            out[axle + "heaveFastRebound"] = [heaveDamper](Car c) {
                return heaveDamper(c, &lcd::Damper::fastRebound);
            };
        }
        out["brakeTorque"] = [](Car c) { return c.vehicle().car().brakes.most; };
        out["diffPreload"] = [](Car c) { return c.vehicle().car().differential.preload; };
        out["diffPower"] = [](Car c) { return c.vehicle().car().differential.power; };
        out["diffCoast"] = [](Car c) { return c.vehicle().car().differential.coast; };
        out["finalDrive"] = [](Car c) { return c.vehicle().car().gearbox.finalDrive; };
        const auto coupling = [](double lcd::FourWheelDrive::* value) {
            return [value](Car c) {
                const std::optional<lcd::FourWheelDrive>& drive = c.vehicle().car().fourWheelDrive;
                return drive ? (*drive).*value : NAN;
            };
        };
        out["couplingMost"] = coupling(&lcd::FourWheelDrive::most);
        out["couplingSlope"] = coupling(&lcd::FourWheelDrive::slope);
        out["wastegate"] = [](Car c) {
            return c.vehicle().car().engine.turbo ? c.vehicle().setup.wastegate : 1.0;
        };
        out["frontTrack"] = [](Car c) { return c.vehicle().car().front.track; };
        out["rearTrack"] = [](Car c) { return c.vehicle().car().rear.track; };
        out["upperBall"] = [](Car c) { return c.vehicle().car().front.links.upperBall.z; };
        out["upperFront"] = [](Car c) { return c.vehicle().car().front.links.upperFront.z; };
        out["upperRear"] = [](Car c) { return c.vehicle().car().front.links.upperRear.z; };
        out["lowerBall"] = [](Car c) { return c.vehicle().car().front.links.lowerBall.z; };
        out["frontHeight"] = [](Car c) { return c.vehicle().car().aero.frontHeight; };
        out["rearHeight"] = [](Car c) { return c.vehicle().car().aero.rearHeight; };
        const auto wing = [](lcd::WingData::Place place) {
            return [place](Car c) {
                for (const lcd::WingData& one : c.vehicle().car().aero.wings)
                    if (one.place == place)
                        return one.angle;
                return static_cast<double>(NAN);
            };
        };
        out["frontWing"] = wing(lcd::WingData::Place::Front);
        out["rearWing"] = wing(lcd::WingData::Place::Rear);
        out["lock"] = [](Car c) { return c.vehicle().lock(); };
        out["frontToe"] = [](Car c) { return c.vehicle().setup.frontToe; };
        out["rearToe"] = [](Car c) { return c.vehicle().setup.rearToe; };
        out["engineBraking"] = [](Car c) { return c.vehicle().setup.engineBraking; };
        out["frontDucts"] = [](Car c) { return c.vehicle().setup.frontDucts; };
        out["rearDucts"] = [](Car c) { return c.vehicle().setup.rearDucts; };
        out["blankets"] = [](Car c) {
            const std::optional<bool>& on = c.vehicle().setup.blankets;
            return on ? static_cast<double>(*on) : -1.0;
        };
        out["rideHeight"] = [](Car c) { return c.vehicle().setup.rideHeight; };
        out["fuel"] = [](Car c) { return c.vehicle().fuel(); };
        out["mass"] = [](Car c) { return c.vehicle().mass(); };
        out["brakeSteps"] = [](Car c) { return c.vehicle().setup.brakeShareSteps; };
        out["migration"] = [](Car c) {
            return c.vehicle().setup.brakeMigration.value_or(c.vehicle().car().brakes.migration.most);
        };
        out["engineMap"] = [](Car c) { return static_cast<double>(c.vehicle().setup.engineMap); };
        out["frontDuctSteps"] = [](Car c) { return c.vehicle().setup.frontDuctSteps; };
        out["rearDuctSteps"] = [](Car c) { return c.vehicle().setup.rearDuctSteps; };
        out["radiatorSteps"] = [](Car c) { return c.vehicle().setup.radiatorSteps; };
        // All of them in one, as a car may have any number of gears
        out["ratios"] = [](Car c) {
            const lcd::GearboxData& gearbox = c.vehicle().car().gearbox;
            double sum = gearbox.reverse;
            for (std::size_t i = 0; i < gearbox.ratios.size(); i++)
                sum += gearbox.ratios[i] * static_cast<double>(i + 1);
            return sum;
        };
        out["slideLevel"] = [](Car c) {
            const bool dial = c.vehicle().car().electronics.slideDial;
            return dial ? static_cast<double>(c.aids.slide.value()) : NAN;
        };
        using D = lcd::TunerDial;
        for (const D dial :
             {D::TractionLevel, D::TractionCutLevel, D::AbsLevel, D::BrakeBiasPct, D::BrakeMigrationPct,
              D::EngineMap, D::MotorDeployKw, D::RegenKw, D::DiffEntry, D::DiffMid, D::DiffExit}) {
            const auto i = static_cast<std::size_t>(dial);
            out["tuner." + std::string(lcd::kTunerDialNames[i])] = [i](Car c) { return c.tuner()[i].value_or(NAN); };
        }
        const std::vector<std::string> tyres{"psiFL", "psiFR", "psiRL", "psiRR", "camberFront", "camberRear"};
        for (std::size_t i = 0; i < tyres.size(); i++)
            out["tyres." + tyres[i]] = [i](Car c) { return valuesOf(c.tyres())[i]; };
        for (std::size_t i = 0; i < 4; i++) {
            const std::string wheel = "wheel" + std::to_string(i) + ".";
            const auto of = [i](Car c) -> const lcd::VehicleWheel& { return c.vehicle().state().wheels[i]; };
            out[wheel + "staticHubDist"] = [of](Car c) { return of(c).restLength; };
            out[wheel + "springPreload"] = [of](Car c) { return of(c).preload; };
            out[wheel + "mount"] = [of](Car c) { return of(c).mount.x; };
            out[wheel + "coldPressure"] = [of](Car c) { return of(c).coldPressure; };
            out[wheel + "pressure"] = [of](Car c) { return of(c).pressure; };
        }
        return out;
    }();
    return all;
}

const lcd::CarData& carOf(const std::string& name) {
    static const std::map<std::string, lcd::CarData> cars{
        {"vw-scirocco-gtx", scirocco()},
        {"nissan-r33-jgtc", lcd::ownCar("nissan-r33-jgtc")},
        {"nissan-r32-jtcc", lcd::ownCar("nissan-r32-jtcc")},
        {"amg-gt3", lcd::ownCar("amg-gt3")},
        {"lc-gt3", lcd::ownCar("lc-gt3")},
        {"lc-lmdh", lcd::ownCar("lc-lmdh")},
        {"lc25", lcd::ownCar("lc25")},
        {"lc26", lcd::ownCar("lc26")},
        {"flat", lcd::wholeCar(reference().at("flat").dump())},
        {"winged", lcd::wholeCar(reference().at("winged").dump())},
        {"odd", lcd::wholeCar(reference().at("odd").dump())},
        {"bonneville", lcd::carOfModel(kRepository / "test-content/cars/pontiac-bonneville-1958/cars"
                                                     "/bonneville-58/bonneville-58.glb")
                           .value()}};
    return cars.at(name);
}

} // namespace

namespace {

/// @return how many cars there were
std::size_t checkSetups(const Json& cars) {
    const lcd::Track pad(lcd::loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json"), 1200);
    const Json& names = reference().at("names");
    for (const auto& name : names)
        REQUIRE_MESSAGE(readings().contains(name), name);
    std::size_t index = 0;
    for (const Json& one : cars) {
        const std::string carName = one.at("car");
        lcd::DrivenCar car(carOf(carName), pad);
        car.toGrid();
        std::size_t step = 0;
        for (const Json& then : one.at("steps")) {
            if (then.contains("tyres"))
                car.setTyres(tyresOf(then["tyres"]));
            if (then.contains("chassis"))
                car.setChassis(chassisOf(then["chassis"]));
            if (then.contains("tuner"))
                car.setTuner(tunerOf(then["tuner"]));
            if (then.contains("aero")) {
                const auto& packages = lcd::kAeroPackageNames;
                const auto found = std::ranges::find(packages, then["aero"].get<std::string>());
                REQUIRE(found != packages.end());
                car.setAeroPackage(static_cast<lcd::AeroPackage>(found - packages.begin()));
            }
            if (then.contains("compound")) {
                const auto& slots = lcd::kCompoundSlotNames;
                const auto found = std::ranges::find(slots, then["compound"].get<std::string>());
                REQUIRE(found != slots.end());
                car.fitCompound(static_cast<lcd::CompoundSlot>(found - slots.begin()));
            }
            if (then.at("grid"))
                car.toGrid();
            for (std::size_t k = 0; k < names.size(); k++) {
                const double native = readings().at(names[k])(car);
                if (!same(native, then.at("then")[k]))
                    FAIL_CHECK(carName << " " << index << ", setup " << step << ": " << names[k].get<std::string>()
                                       << " is " << native << ", the web's " << then.at("then")[k]);
            }
            step++;
        }
        index++;
    }
    return index;
}

} // namespace

TEST_CASE("a setup changes the car as in the web version") {
    CHECK(checkSetups(reference().at("cars")) == 150);
}

TEST_CASE("the garage tells what a wing package does as the web version does") {
    std::size_t effects = 0;
    for (const Json& one : reference().at("packageEffects")) {
        const std::string name = one.at("car");
        const lcd::CarData& car = carOf(name);
        for (std::size_t i = 0; i < lcd::kAeroPackages; i++) {
            const lcd::PackageEffect made =
                lcd::packageEffect(car, chassisOf(one.at("chassis")), static_cast<lcd::AeroPackage>(i));
            CHECK(same(made.downforce, one.at("effects")[i][0]));
            CHECK(same(made.drag, one.at("effects")[i][1]));
            effects += made.downforce != 0.0;
        }
    }
    CHECK(effects > 80);
    CHECK(lcd::hasOneAeroPackage(scirocco()));
    CHECK_FALSE(lcd::hasOneAeroPackage(carOf("nissan-r33-jgtc")));
    // One that differs in one wing is a choice
    lcd::CarData car = scirocco();
    car.aeroPackages[2][1] = 1.0;
    CHECK_FALSE(lcd::hasOneAeroPackage(car));
}

TEST_CASE("wing clicks and aero packages turn the wings as in the web version") {
    CHECK(checkSetups(reference().at("r33Cars")) == 100);
    CHECK(checkSetups(reference().at("r32Cars")) == 50);
    CHECK(checkSetups(reference().at("gt3Cars")) == 100);
    CHECK(checkSetups(reference().at("lmdhCars")) == 50);
    CHECK(checkSetups(reference().at("lc25Cars")) == 50);
    CHECK(checkSetups(reference().at("lc26Cars")) == 50);
    // The web's cars so far have one step for both wings
    lcd::CarData car = carOf("nissan-r33-jgtc");
    car.garage.frontWingClick = 0.5;
    car.garage.rearWingClick = 2.0;
    lcd::ChassisSetup setup{};
    setup[lcd::ChassisField::FrontWingClicks] = 3.0;
    setup[lcd::ChassisField::RearWingClicks] = -1.0;
    const lcd::CarData turned = lcd::withChassis(car, setup, lcd::AeroPackage::Balanced);
    for (std::size_t i = 0; i < car.aero.wings.size(); i++) {
        const auto place = car.aero.wings[i].place;
        CHECK(turned.aero.wings[i].angle - car.aero.wings[i].angle ==
              doctest::Approx(place == lcd::WingData::Place::Front  ? 1.5
                              : place == lcd::WingData::Place::Rear ? -2.0
                                                                    : 0.0));
    }
}

TEST_CASE("gear sets change the whole gearbox, and only a car with the dial for slides shows it") {
    lcd::CarData car = carOf("lc-gt3");
    REQUIRE(car.gearSets.size() == 2);
    // The real sets have one reverse gear between them
    car.gearSets[1].reverse = 1.5;
    lcd::ChassisSetup setup{};
    setup[lcd::ChassisField::GearRatioSet] = 1.0;
    const lcd::CarData turned = lcd::withChassis(car, setup, lcd::AeroPackage::Balanced);
    CHECK(turned.gearbox.ratios == car.gearSets[1].ratios);
    CHECK(turned.gearbox.reverse == 1.5);
    CHECK(turned.gearbox.finalDrive == car.gearSets[1].finalDrive);

    const auto slide = static_cast<std::size_t>(lcd::TunerDial::TractionSlipAngleLevel);
    const auto dialOf = [&](const lcd::CarData& of) {
        return lcd::tunerOf(of, of.semiPro, lcd::VehicleSetup{})[slide];
    };
    CHECK(dialOf(car) == car.semiPro.slide);
    CHECK_FALSE(dialOf(scirocco()));
    car.semiPro.slide.reset();
    CHECK(dialOf(car) == car.semiPro.traction);
}

TEST_CASE("a car's own tyres and dials are a new car's") {
    const lcd::Track pad(lcd::loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json"), 1200);
    for (const std::string name : {"vw-scirocco-gtx", "odd", "bonneville", "nissan-r33-jgtc",
                                   "nissan-r32-jtcc", "amg-gt3", "lc-gt3", "lc-lmdh", "lc25", "lc26"}) {
        CAPTURE(name);
        const lcd::CarData data = carOf(name);
        const lcd::DrivenCar car(data, pad);
        CHECK(valuesOf(lcd::ownTyreSetup(data)) == valuesOf(car.tyres()));
        CHECK(lcd::tunerOf(data, data.semiPro, lcd::VehicleSetup{}) == car.tuner());
        // And on another compound, one that was never on the first's
        lcd::DrivenCar other(data, pad);
        other.fitCompound(lcd::CompoundSlot::Hard);
        CHECK(other.compound() == lcd::CompoundSlot::Hard);
        CHECK(valuesOf(lcd::ownTyreSetup(data, lcd::CompoundSlot::Hard)) == valuesOf(other.tyres()));
        lcd::DrivenCar wet(data, pad);
        wet.fitCompound(lcd::CompoundSlot::Wet);
        CHECK(valuesOf(lcd::ownTyreSetup(data, lcd::CompoundSlot::Wet)) == valuesOf(wet.tyres()));
    }
}
