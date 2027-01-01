// Shared setups against the web version's (tools/share-reference.ts): codes and JSON decoded, damaged or made up;
// setups built from a car; shared setups put on a car

#include "content/car_file.hpp"
#include "content/full_garage.hpp"
#include "content/setup_share.hpp"
#include "sim/setup_sheet.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace {

const std::filesystem::path kRepository = LCD_REPOSITORY;
using Json = nlohmann::json;

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(kRepository / "native/tests/share_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

/// Well-formed UTF-8 as UTF-16, a leading BOM kept (unlike a browser's decoder)
std::u16string wide(const std::string& text) {
    if (text.starts_with("\xEF\xBB\xBF"))
        return u"\uFEFF" + lcd::fromUtf8(text.substr(3));
    return lcd::fromUtf8(text);
}

/// A text the reference carries as it is, or as `{ utf16 }`: base64 of its code units, little-endian
std::u16string carried(const Json& value) {
    if (value.is_string())
        return wide(value.get<std::string>());
    const std::string base64 = value.at("utf16").get<std::string>();
    static constexpr std::string_view kDigits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string bytes;
    unsigned buffer = 0;
    int bits = 0;
    for (const char c : base64) {
        if (c == '=')
            break;
        buffer = buffer << 6 | static_cast<unsigned>(kDigits.find(c));
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            bytes += static_cast<char>((buffer >> bits) & 0xFF);
        }
    }
    std::u16string out;
    for (std::size_t i = 0; i + 1 < bytes.size(); i += 2)
        out += static_cast<char16_t>(static_cast<unsigned char>(bytes[i]) |
                                     static_cast<unsigned char>(bytes[i + 1]) << 8);
    return out;
}

std::optional<double> maybeNumber(const Json& value) {
    return value.is_null() ? std::nullopt : std::optional<double>(value.get<double>());
}

lcd::ChassisSetup chassisOf(const Json& values) {
    lcd::ChassisSetup out;
    for (std::size_t i = 0; i < lcd::kChassisFields; i++)
        out.values[i] = values.at(i);
    return out;
}

lcd::TyreSetup tyresOf(const Json& values) {
    return {.pressures = {values.at(0), values.at(1), values.at(2), values.at(3)},
            .frontCamber = values.at(4),
            .rearCamber = values.at(5)};
}

lcd::GarageTuner tunerOf(const Json& values) {
    lcd::GarageTuner out{};
    for (std::size_t i = 0; i < lcd::kNumberDials; i++)
        out[i] = maybeNumber(values.at(i));
    return out;
}

/// The setup written as the web writes it: JSON, the exported file, the code
void checkWritten(const std::optional<lcd::SharedSetup>& setup, const Json& web) {
    REQUIRE(setup.has_value() == !web.is_null());
    if (!setup)
        return;
    CHECK(lcd::sharedSetupJson(*setup) == web.at("json").get<std::string>());
    if (web.contains("file"))
        CHECK(lcd::sharedSetupJson(*setup, 2) == web.at("file").get<std::string>());
    CHECK(lcd::toUtf8(lcd::encodeSetupShareCode(*setup)) == web.at("code").get<std::string>());
}

} // namespace

TEST_CASE("codes and JSON are decoded as the web version decodes them") {
    int good = 0;
    for (const Json& one : reference().at("decoded")) {
        const std::u16string input = carried(one.at("input"));
        CAPTURE(lcd::toUtf8(input));
        const std::optional<lcd::SharedSetup> setup = lcd::decodeSetupShareCode(input);
        checkWritten(setup, one.at("out"));
        if (setup)
            good++;
    }
    CHECK(good > 500);
}

TEST_CASE("a car's setup is built for sharing as in the web version") {
    for (const Json& one : reference().at("built")) {
        const std::string vehicle = one.at("vehicle");
        CAPTURE(vehicle);
        const std::optional<lcd::TyreSetup> tyres =
            one.at("tyre").is_null() ? std::nullopt : std::optional(tyresOf(one.at("tyre")));
        const auto word = [&one](const char* key) {
            return one.at(key).is_null() ? std::nullopt : std::optional<std::string>(one.at(key).get<std::string>());
        };
        const lcd::SharedSetup setup =
            lcd::buildSharedSetup(vehicle, carried(one.at("name")), chassisOf(one.at("chassis")), tyres,
                                  word("compound"), word("aero"), tunerOf(one.at("tuner")));
        checkWritten(setup, one.at("out"));
    }
}

TEST_CASE("a shared setup goes on a car as in the web version") {
    for (const Json& one : reference().at("resolved")) {
        const std::string target = one.at("target");
        const std::string shared = one.at("shared");
        CAPTURE(target);
        CAPTURE(shared);
        const std::optional<lcd::SharedSetup> setup = lcd::parseSharedSetup(wide(shared));
        REQUIRE(setup);
        const lcd::ShareCar* car = lcd::shareCar(target);
        REQUIRE(car);
        const Json& l = one.at("limits");
        const lcd::TyreSetupLimits limits{
            .pressure = {l.at(0), l.at(1)}, .frontCamber = {l.at(2), l.at(3)}, .rearCamber = {l.at(4), l.at(5)}};
        const lcd::ResolvedSetup r = lcd::resolveSetupForCar(
            *setup, target, car->garage, car->f1, tyresOf(one.at("tyre")), limits, tunerOf(one.at("tuner")),
            maybeNumber(one.at("fuel")), one.at("preset").get<std::string>());
        for (std::size_t i = 0; i < lcd::kChassisFields; i++) {
            CAPTURE(lcd::kChassisFieldNames[i]);
            CHECK(r.chassis.values[i] == one.at("chassis").at(i).get<double>());
        }
        const lcd::TyreSetup web = tyresOf(one.at("outTyre"));
        CHECK(r.tyres.pressures == web.pressures);
        CHECK(r.tyres.frontCamber == web.frontCamber);
        CHECK(r.tyres.rearCamber == web.rearCamber);
        CHECK(r.tuner == tunerOf(one.at("outTuner")));
        CHECK(r.differentCar == one.at("differentCar").get<bool>());
    }
}

TEST_CASE("every car model of the web version's is known, with its sheet") {
    for (const char* id : {"lc26", "f1-2007", "vw-scirocco-gtx", "ka100", "amg-gt3"}) {
        const lcd::ShareCar* car = lcd::shareCar(id);
        REQUIRE(car);
        CHECK(!car->garage.sheet.empty());
    }
    CHECK(lcd::shareCar("vf26") == nullptr);
    CHECK(lcd::shareCar("bogus") == nullptr);
    CHECK(lcd::shareCar("vw-scirocco-gtx")->label == "SCIROCCO");
}

TEST_CASE("a file's name is made as the web version makes it") {
    lcd::SharedSetup setup;
    setup.vehicle = "vw-scirocco-gtx";
    CHECK(lcd::setupFileName(setup, "Scirocco") == "setup-vw-scirocco-gtx-Scirocco.json");
    setup.name = u"Monza: low / wet!";
    CHECK(lcd::setupFileName(setup, "x") == "setup-vw-scirocco-gtx-Monza-low-wet.json");
    setup.name = u"??";
    CHECK(lcd::setupFileName(setup, "Fallback car") == "setup-vw-scirocco-gtx-Fallback car.json");
}

TEST_CASE("the fuller garage has back what the web version's sheets left out") {
    struct Off {
        ~Off() { lcd::offerFullGarage(false); }
    } off;
    const auto rowsOf = [](const std::vector<lcd::SetupGroup>& sheet) {
        std::vector<std::string> ids;
        for (const lcd::SetupGroup& page : sheet)
            for (const lcd::SetupRow& row : page.rows)
                ids.push_back(row.id);
        return ids;
    };
    const auto pagesOf = [](const std::vector<lcd::SetupGroup>& sheet) {
        std::vector<std::string> ids;
        for (const lcd::SetupGroup& page : sheet)
            ids.push_back(page.id);
        return ids;
    };
    for (const auto& [id, more] :
         {std::pair{"vw-scirocco-gtx", 27}, {"nissan-r33-jgtc", 3}, {"nissan-r32-jtcc", 4}, {"amg-gt3", 0}}) {
        CAPTURE(std::string(id));
        const auto& sheet = lcd::shareCar(id)->garage.sheet;
        const auto rows = rowsOf(lcd::fullSheet(id, sheet));
        CHECK(rows.size() == rowsOf(sheet).size() + static_cast<std::size_t>(more));
        // None twice
        CHECK(std::set(rows.begin(), rows.end()).size() == rows.size());
    }
    CHECK(pagesOf(lcd::fullSheet("vw-scirocco-gtx", lcd::ownCar("vw-scirocco-gtx").garage.sheet)) ==
          std::vector<std::string>{"tyres", "electronics", "mechanical", "dampers", "aero", "fuel"});

    // A mod's car on the Scirocco, and what a code keeps of its springs, only with the option
    const std::filesystem::path model =
        LCD_REPOSITORY "/test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/bonneville-58.glb";
    lcd::ChassisSetup springs;
    springs[lcd::ChassisField::SpringFrontPct] = 10.5; // on its slider's steps
    springs[lcd::ChassisField::FuelDeltaKg] = 5.0;
    for (const bool full : {false, true, false}) {
        CAPTURE(full);
        lcd::offerFullGarage(full);
        const lcd::CarData car = lcd::carOfModel(model).value();
        CHECK(lcd::clampedToSheet(car.garage.sheet, springs)[lcd::ChassisField::SpringFrontPct] ==
              (full ? 10.5 : 0.0));
        const lcd::SharedSetup shared =
            lcd::buildSharedSetup("vw-scirocco-gtx", u"Mine", springs, {}, {}, {}, {});
        CHECK(shared.chassis.size() == (full ? 2 : 1));
        const auto back = lcd::decodeSetupShareCode(lcd::encodeSetupShareCode(shared));
        REQUIRE(back);
        CHECK(*back == shared);
    }
}
