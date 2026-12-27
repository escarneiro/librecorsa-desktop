#include "content/track_file.hpp"
#include "render/pit_marks_look.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

/// Against the web's, as tools/pit-marks-reference.ts has it

namespace {

using Json = nlohmann::json;

Json read(const std::string& name) {
    std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / name);
    REQUIRE(in.is_open());
    return Json::parse(in);
}

const Json& reference() {
    static const Json made = read("native/tests/pit_marks_reference.json");
    return made;
}

lcd::Track trackWith(std::size_t pits) {
    Json raw = read("test-content/tracks/test_pad/track_data.json");
    const Json from = read("native/tests/pit_road_reference.json")["circuits"][pits];
    raw["pitLane"] = from["pitLane"];
    if (from.contains("pitboxes"))
        raw["metadata"]["pitboxes"] = from["pitboxes"];
    return lcd::Track(lcd::parseTrack(raw.dump(), "course"));
}

/// As the tool's
class MadeUpGround : public lcd::Ground {
public:
    /// None where x + z is more
    double end = 1e9;

    bool at(lcd::GroundPoint p, double, lcd::GroundHit& hit) override {
        if (std::sin(p.x * 0.05 + p.z * 0.03) > 0.9 || p.x + p.z > end)
            return false;
        hit.height =
            0.1 * std::sin(p.x * 0.013 + p.z * 0.021) + 0.02 * p.x * 0.3 + 0.004 * p.z * std::sin(p.x);
        return true;
    }
};

lcd::PitPhase phaseOf(const std::string& name) {
    static const std::vector<std::string> names{"track", "approach", "lane", "box", "servicing", "released"};
    const auto at = std::ranges::find(names, name);
    REQUIRE(at != names.end());
    return static_cast<lcd::PitPhase>(at - names.begin());
}

double farthest(const lcd::LinePiece& piece, const Json& numbers, std::size_t from) {
    double most = 0.0;
    for (std::size_t k = 0; k < 12; k++)
        most = std::max(most, std::abs(piece.corners[k / 3][k % 3] - numbers.at(from + k).get<double>()));
    return most;
}

} // namespace

TEST_CASE("the way into the pit box is painted as the web paints it") {
    MadeUpGround ground;
    for (const Json& circuit : reference()["circuits"]) {
        const auto pits = circuit["pits"].get<std::size_t>();
        CAPTURE(pits);
        const lcd::Track track = trackWith(pits);
        const auto lane = lcd::PitLane::build(*track.data().pitLane, track, track.data().pitBoxes);
        REQUIRE(lane);
        const lcd::PitGuide way =
            lcd::pitGuide(track, *lane, lane->boxes[lcd::playersBox(*lane)], lcd::RacingLine::Gt3);
        for (const Json& guide : circuit["guides"]) {
            const auto pieces = lcd::pitGuidePieces(way, guide["seated"].get<bool>() ? &ground : nullptr);
            const Json& positions = guide["positions"];
            REQUIRE(pieces.size() * 12 == positions.size());
            REQUIRE(pieces.size() > 20);
            double away = 0.0;
            double colours = 0.0;
            for (std::size_t i = 0; i < pieces.size(); i++) {
                away = std::max(away, farthest(pieces[i], positions, 12 * i));
                for (std::size_t c = 0; c < 3; c++)
                    colours = std::max(colours, std::abs(pieces[i].colour[c] -
                                                         guide["colours"].at(12 * i + c).get<double>()));
                CHECK(pieces[i].colour[3] == 0.78F);
            }
            CHECK(away < 1e-6);
            CHECK(colours < 1e-6);
        }
    }
}

TEST_CASE("the player's pit box lies and is coloured as the web's") {
    MadeUpGround ground;
    for (const Json& circuit : reference()["circuits"]) {
        const auto pits = circuit["pits"].get<std::size_t>();
        CAPTURE(pits);
        const lcd::Track track = trackWith(pits);
        const auto lane = lcd::PitLane::build(*track.data().pitLane, track, track.data().pitBoxes);
        REQUIRE(lane);
        for (const Json& box : circuit["boxes"]) {
            const auto on = box["on"].get<std::string>();
            CAPTURE(on);
            const lcd::PitBox& at = lane->boxes[lcd::playersBox(*lane)];
            ground.end = on == "part" ? at.x + at.z + 1.0 : 1e9;
            const lcd::PitBoxMarks marks(at, on == "none" ? nullptr : &ground);
            std::size_t seen = 0;
            for (const Json& look : box["looks"]) {
                lcd::PitReading pit;
                pit.phase = phaseOf(look["phase"].get<std::string>());
                pit.orders.boxing = look["asked"].get<bool>();
                CAPTURE(look.dump());
                std::vector<lcd::LinePiece> pieces;
                marks.add(pieces, pit, look["t"].get<double>());
                if (!look.contains("paint")) {
                    CHECK(pieces.empty());
                    continue;
                }
                seen++;
                REQUIRE(pieces.size() > 7);
                // The web's four strips, then its fill, which is drawn under them
                for (std::size_t part = 0; part < 5; part++)
                    CHECK(farthest(pieces[part == 4 ? 0 : part + 1], box["parts"][part], 0) < 1e-4);
                for (std::size_t c = 0; c < 4; c++)
                    CHECK(pieces[1].colour[c] == doctest::Approx(look["paint"][c].get<double>()));
                CHECK(pieces[0].colour[3] == doctest::Approx(look["fill"].get<double>()));
                for (std::size_t c = 0; c < 3; c++)
                    CHECK(pieces.back().colour[c] == doctest::Approx(look["sign"][c].get<double>()));
                // The sign and its pole reach as far
                for (std::size_t c = 0; c < 3; c++) {
                    double low = 1e9;
                    double high = -1e9;
                    for (std::size_t i = 5; i < pieces.size(); i++)
                        for (const auto& corner : pieces[i].corners) {
                            low = std::min(low, static_cast<double>(corner[c]));
                            high = std::max(high, static_cast<double>(corner[c]));
                        }
                    const auto bound = [&](std::size_t k) {
                        const double a = box["sign"][0][k].get<double>();
                        const double b = box["sign"][1][k].get<double>();
                        return k < 3 ? std::min(a, b) : std::max(a, b);
                    };
                    CHECK(std::abs(low - bound(c)) < 0.02);
                    CHECK(std::abs(high - bound(c + 3)) < 0.02);
                }
            }
            CHECK(seen == 17);
        }
    }
}
