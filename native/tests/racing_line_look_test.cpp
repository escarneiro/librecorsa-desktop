#include "content/track_file.hpp"
#include "render/racing_line_look.hpp"

#include "fingerprint.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <vector>

/// Against the web's, as tools/racing-line-reference.ts has it

namespace {

using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

Json read(const std::string& name) {
    std::ifstream in(kRepository / name);
    REQUIRE(in.is_open());
    return Json::parse(in);
}

const Json& reference() {
    static const Json made = read("native/tests/racing_line_reference.json");
    return made;
}

struct Course {
    lcd::Track track;
    std::optional<lcd::PitLane> pits;
};

const Course& courseOf(const std::string& name) {
    static std::map<std::string, Course> made;
    if (const auto found = made.find(name); found != made.end())
        return found->second;
    const bool climb = name == "climb";
    Json raw = read(climb ? "native/tests/hilly_track.json" : "test-content/tracks/test_pad/track_data.json");
    if (climb)
        raw["metadata"]["pointToPoint"] = {{"finishS", 2100}, {"endS", 2500}, {"startS", 6000}};
    if (const std::string start = "pad, pits "; name.starts_with(start)) {
        const Json from =
            read("native/tests/pit_road_reference.json")["circuits"][std::stoul(name.substr(start.size()))];
        raw["pitLane"] = from["pitLane"];
        if (from.contains("pitboxes"))
            raw["metadata"]["pitboxes"] = from["pitboxes"];
    }
    lcd::Track track(lcd::parseTrack(raw.dump(), "course"));
    std::optional<lcd::PitLane> pits;
    if (const auto& lane = track.data().pitLane)
        pits = lcd::PitLane::build(*lane, track, track.data().pitBoxes);
    return made.emplace(name, Course{std::move(track), std::move(pits)}).first->second;
}

/// As the tool's: a little over the road or under it, and none in places
class MadeUpGround : public lcd::Ground {
public:
    bool at(lcd::GroundPoint place, double from, lcd::GroundHit& hit) override {
        if (std::sin(place.x * 0.05 + place.z * 0.03) > 0.9)
            return false;
        hit.height = from - 1.5 + 0.1 * std::sin(place.x * 0.013 + place.z * 0.021);
        return true;
    }
};

lcd::LineStyle styleOf(const Json& from) {
    const lcd::PlayerSettings settings = lcd::parsePlayerSettings(Json{{"racingLineStyle", from}}.dump());
    return lcd::lineStyle(settings.line);
}

/// The tool's cars, by the numbers they are planned with
lcd::BrakingGuide guideOf(const lcd::Track& track, const std::string& car, double grip) {
    static const std::map<std::string, std::pair<lcd::SpeedModel, lcd::RacingLine>> cars = [] {
        std::map<std::string, std::pair<lcd::SpeedModel, lcd::RacingLine>> out;
        for (const auto& [id, planned] : reference().at("cars").items()) {
            lcd::SpeedModel model;
            model.mass = planned.at("massKg");
            model.downforce = planned.at("downforceCoef");
            model.drag = planned.at("dragCoef");
            model.rearDownforce = planned.at("rearDownforceShare");
            model.rearWeight = planned.at("rearWeightFraction");
            model.frictionSideways = planned.at("muLat");
            model.frictionAlong = planned.at("muLong");
            model.mostBraking = planned.at("maxBrakeForceN");
            model.power = planned.at("maxDrivePowerW");
            model.fastest = planned.at("vMaxMs");
            model.loadLoss = planned.value("muLoadExp", 0.0);
            out[id] = {model, lcd::RacingLine::Gt3};
        }
        out["f1"] = {lcd::formula1Model(), lcd::RacingLine::F1};
        return out;
    }();
    const auto& [model, line] = cars.at(car);
    lcd::BrakingGuide out;
    lcd::rescale(lcd::brakingGuide(track.samples(), model, line), grip, 1.0, out);
    return out;
}

void check(const std::vector<lcd::LinePiece>& pieces, const Json& expected) {
    CHECK(pieces.size() == expected.at("pieces").get<std::size_t>());
    Fingerprint hash;
    for (const lcd::LinePiece& piece : pieces) {
        for (const auto& corner : piece.corners)
            for (const float value : corner)
                hash.add(value);
        for (const float value : piece.colour)
            hash.add(value);
    }
    if (!pieces.empty() && !expected.at("first").is_null())
        for (std::size_t i = 0; i < 16; i++) {
            CAPTURE(i);
            CHECK((i < 12 ? pieces[0].corners[i / 3][i % 3] : pieces[0].colour[i - 12]) ==
                  static_cast<float>(expected["first"][i].get<double>()));
        }
    CHECK(hash.matches({"", expected.at("hash")[0], expected.at("hash")[1]}));
}

} // namespace

TEST_CASE("the racing line and the road's edges are drawn as in the web version") {
    int k = 0;
    for (const Json& picture : reference().at("pictures")) {
        CAPTURE(k++);
        const std::string course = picture.at("course");
        CAPTURE(course);
        CAPTURE(picture.at("style").dump());
        const Course& on = courseOf(course);
        const lcd::BrakingGuide guide = guideOf(on.track, picture.at("car"), picture.at("grip"));
        const lcd::LineStyle style = styleOf(picture.at("style"));
        MadeUpGround ground;
        lcd::Ground* under = picture.at("onGround") ? &ground : nullptr;
        const lcd::LineCar car{picture.at("s"), picture.at("speed"), guide};

        const lcd::LineMarks line(on.track, guide.line, style.shape, under);
        std::vector<lcd::LinePiece> pieces;
        line.add(pieces, car, style);
        check(pieces, picture.at("line"));

        const lcd::EdgeMarks edges(on.track, on.pits ? &*on.pits : nullptr, under);
        pieces.clear();
        edges.add(pieces, car, style);
        check(pieces, picture.at("edges"));
    }
}
