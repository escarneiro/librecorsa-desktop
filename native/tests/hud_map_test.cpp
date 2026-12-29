// The HUD's circuit map against the web's own, the Blade's map rendered (tools/hud-map-reference.ts)
#include "content/track_file.hpp"
#include "core/js_text.hpp"
#include "hud/hud_map.hpp"
#include "hud/race_tables.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <string>

namespace {

using namespace lcd;
using namespace lcd::hud;
using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(kRepository / "native/tests/hud_map_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

double numberOf(const Json& value) {
    return value.is_number() ? value.get<double>() : -0.0;
}

std::string text(double x) {
    return js::text(x);
}

/// The Blade map as the reference reads it out of the web's SVG
Json shown(const BladeMapView& v) {
    Json out;
    out["viewBox"] = text(v.viewBox[0]) + " " + text(v.viewBox[1]) + " " + text(v.viewBox[2]) + " " + text(v.viewBox[3]);
    out["width"] = text(v.width);
    out["height"] = text(v.height);
    out["rotation"] = v.local ? Json(v.rotation) : Json(nullptr);
    out["strokes"] = Json::array({text(v.outlineWidth), text(v.roadWidth)});
    const Json line = Json::array({text(v.startLine[0]), text(v.startLine[1]), text(v.startLine[2]), text(v.startLine[3])});
    Json outlined = line;
    outlined.push_back(text(v.startOutlineWidth));
    Json drawn = line;
    drawn.push_back(text(v.startWidth));
    out["startLine"] = Json::array({outlined, drawn});
    const Json round = Json::array({text(v.car[0]), text(v.car[1]), text(v.radius * 0.98)});
    out["clip"] = v.local ? round : Json(nullptr);
    Json ring = round;
    ring.push_back(text(v.ringWidth));
    out["ring"] = v.local ? ring : Json(nullptr);
    out["car"] = Json::array({text(v.car[0]), text(v.car[1]), text(v.carRadius), text(v.carEdge)});
    return out;
}

} // namespace

TEST_CASE("the HUD map is the web's, and the Blade draws it as the web's") {
    int views = 0;
    int hidden = 0;
    for (const Json& circuit : reference()) {
        const std::string id = circuit.at("id").get<std::string>();
        INFO("circuit ", id);
        const Track track(parseTrack(circuit.at("track").get<std::string>(), id));
        const HudMap map = buildHudMap(track);
        const Json& want = circuit.at("map");
        CHECK(map.w == want.at("w").get<double>());
        CHECK(map.h == want.at("h").get<double>());
        CHECK(map.lengthM == want.at("lengthM").get<double>());
        CHECK(map.unitsPerM == want.at("unitsPerM").get<double>());
        CHECK(map.path == want.at("path").get<std::string>());
        CHECK(map.sectorPaths == want.at("sectorPaths").get<std::array<std::string, 3>>());
        REQUIRE(map.points.size() == want.at("points").size());
        for (std::size_t i = 0; i < map.points.size(); i++) {
            CHECK(map.points[i][0] == want.at("points")[i][0].get<double>());
            CHECK(map.points[i][1] == want.at("points")[i][1].get<double>());
        }
        for (const Json& lane : circuit.at("lanes"))
            CHECK(mapLine(map, lane.at("px").get<std::vector<double>>(),
                          lane.at("pz").get<std::vector<double>>()) == lane.at("path").get<std::string>());
        CHECK(mapLine(map, {}, {}).empty());
        for (const Json& place : circuit.at("places")) {
            const double progress = numberOf(place.at("progress"));
            INFO("progress ", place.at("progress").dump());
            const auto point = mapPoint(map, progress);
            CHECK(point[0] == place.at("point")[0].get<double>());
            CHECK(point[1] == place.at("point")[1].get<double>());
            CHECK(mapHeading(map, progress) == place.at("heading").get<double>());
        }
        for (const Json& view : circuit.at("views")) {
            const double progress = numberOf(view.at("progress"));
            const bool local = view.at("local").get<bool>();
            const Json mine = shown(bladeMap(map, progress, local));
            for (const auto& [key, value] : view.at("shown").items()) {
                INFO("progress ", view.at("progress").dump(), local ? ", zoomed, " : ", whole, ", key);
                CHECK(mine.at(key).dump() == value.dump());
            }
            // A race's other cars, the last one first
            const Json& cars = view.at("cars");
            const Json& dots = view.at("dots");
            const double unit = bladeMap(map, progress, local).unitsPerPx;
            std::vector<double> others;
            std::vector<std::size_t> order;
            for (std::size_t i = cars.size(); i-- > 0;) {
                if (cars[i][1].get<bool>()) {
                    CHECK(view.at("own")[0][0] == text(dotNumberSize(static_cast<int>(i) + 1, true) * unit));
                    continue;
                }
                order.push_back(i);
                others.push_back(cars[i][0].get<double>() / track.length());
            }
            const std::vector<BladeDot> mineToo = bladeDots(map, progress, local, others);
            REQUIRE(mineToo.size() == dots.size());
            for (std::size_t k = 0; k < dots.size(); k++) {
                INFO("progress ", view.at("progress").dump(), local ? ", zoomed, car " : ", whole, car ",
                     order[k]);
                const Json& theirs = dots[k];
                CHECK(js::toFixed(mineToo[k].at[0], 2) == theirs[0].get<std::string>());
                CHECK(js::toFixed(mineToo[k].at[1], 2) == theirs[1].get<std::string>());
                CHECK(mineToo[k].shown == theirs[2].get<bool>());
                CHECK(text(kDotRadius * unit) == theirs[4].get<std::string>());
                CHECK(text(kDotEdge * unit) == theirs[6].get<std::string>());
                const int position = static_cast<int>(order[k]) + 1;
                CHECK(text(dotNumberSize(position, false) * unit) == theirs[7].get<std::string>());
                const std::string colour = theirs[5].get<std::string>();
                CHECK(darkInkOn(static_cast<std::uint32_t>(std::stoul(colour.substr(1), nullptr, 16))) ==
                      theirs[8].get<bool>());
                CHECK(std::to_string(position) == theirs[9].get<std::string>());
                hidden += theirs[2].get<bool>() ? 0 : 1;
            }
            views++;
        }
    }
    CHECK(views == 6 * 300);
    CHECK(hidden > 100);
}
