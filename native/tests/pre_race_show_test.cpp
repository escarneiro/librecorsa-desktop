#include "content/track_file.hpp"
#include "sim/circuit_stage.hpp"
#include "sim/pre_race_show.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

/// Against what the web's own code did (tools/pre-race-show-reference.ts), to the last bit
namespace {

using Json = nlohmann::json;
using lcd::PreRaceShow;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json made = [] {
        std::ifstream in(kRepository / "native/tests/pre_race_show_reference.json");
        REQUIRE(in.is_open());
        return Json::parse(in);
    }();
    return made;
}

/// The tool has -1000 for none
std::optional<double> some(const Json& of) {
    return of.get<double>() != -1000.0 ? std::optional(of.get<double>()) : std::nullopt;
}

lcd::Vector3 vector(const Json& of, std::size_t from = 0) {
    return {of[from], of[from + 1], of[from + 2]};
}

std::optional<lcd::ShowMarks> marksOf(const Json& of) {
    return of.is_null() ? std::nullopt : std::optional(lcd::ShowMarks{of[0], of[1], of[2]});
}

lcd::Track circuit(const std::string& name) {
    if (name == "pad")
        return lcd::Track(lcd::loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json"));
    std::ifstream in(kRepository / "native/tests/hilly_track.json");
    Json data = Json::parse(in);
    if (name == "climb")
        data["metadata"]["pointToPoint"] = {{"finishS", 2100}, {"endS", 2500}, {"startS", 6000}};
    return lcd::Track(lcd::parseTrack(data.dump(), "hilly"));
}

} // namespace

TEST_CASE("the show before a round: its scenes, and where a press goes") {
    for (const Json& it : reference()["timelines"]) {
        CAPTURE(it["kind"].get<int>());
        CAPTURE(it["cars"].get<int>());
        const lcd::ShowTimeline made =
            lcd::showTimeline(static_cast<lcd::ShowKind>(it["kind"].get<int>()), it["cars"],
                              marksOf(it["marks"]).value_or(lcd::ShowMarks{}));
        REQUIRE(made.scenes.size() == it["scenes"].size());
        for (std::size_t i = 0; i < made.scenes.size(); ++i) {
            const Json& of = it["scenes"][i];
            CHECK(static_cast<int>(made.scenes[i].id) == of[0]);
            CHECK(made.scenes[i].start == of[1]);
            if (const std::optional<double> end = some(of[2]))
                CHECK(made.scenes[i].end == *end);
            else
                CHECK(std::isinf(made.scenes[i].end));
            CHECK(made.scenes[i].pair.value_or(-1) == of[3]);
        }
        CHECK(made.ready == it["ready"]);
        CHECK(made.musicFrom == it["music"]);
        CHECK(made.pairLength == it["pair"]);
        for (const Json& of : it["at"]) {
            const lcd::ShowMoment at = lcd::sceneAt(made, of[0]);
            CHECK(at.index == of[2]);
            CHECK(at.local == of[3]);
            CHECK(at.progress == of[4]);
            const int mine = of[1];
            CHECK(lcd::nextStop(made, of[0], mine < 0 ? std::nullopt : std::optional(mine)) == of[5]);
        }
    }
    for (const Json& it : reference()["cuts"]) {
        const lcd::AerialCut cut = lcd::aerialCut(it[0], it[1]);
        CHECK(cut.shot == it[2]);
        CHECK(cut.local == it[3]);
        CHECK(cut.length == it[4]);
    }
    for (std::size_t n = 0; n < reference()["pairs"].size(); ++n)
        CHECK(lcd::gridPairs(n) == reference()["pairs"][n].get<std::vector<std::vector<std::size_t>>>());
}

TEST_CASE("the show before a round: the circuit as it is drawn") {
    for (const Json& of : reference()["circuits"]) {
        CAPTURE(of["name"].get<std::string>());
        const Json& it = of["stage"];
        const std::optional<lcd::CircuitStage> made = lcd::circuitStage(circuit(of["name"]));
        REQUIRE(made);
        CHECK(made->radius == it["radius"]);
        CHECK(made->rise == it["rise"]);
        CHECK(made->closed == it["closed"]);
        REQUIRE(made->points.size() == it["points"].size());
        for (std::size_t i = 0; i < made->points.size(); ++i) {
            const Json& point = it["points"][i];
            CHECK(made->points[i].at == vector(point));
            CHECK(made->points[i].s == point[3]);
            CHECK(made->points[i].u == point[4]);
            CHECK(made->points[i].sector == point[5]);
        }
        REQUIRE(made->turns.size() == it["turns"].size());
        for (std::size_t i = 0; i < made->turns.size(); ++i) {
            CHECK(made->turns[i].number == it["turns"][i][0]);
            CHECK(made->turns[i].at == it["turns"][i][1]);
        }
        const std::vector<lcd::CircuitStage::Sector> sectors = made->sectors();
        REQUIRE(sectors.size() == it["sectors"].size());
        for (std::size_t i = 0; i < sectors.size(); ++i) {
            CHECK(sectors[i].sector == it["sectors"][i][0]);
            CHECK(sectors[i].start == it["sectors"][i][1]);
            CHECK(sectors[i].middle == it["sectors"][i][2]);
        }
        for (const Json& seen : it["seen"]) {
            const double yaw = made->yaw(seen[0]);
            CHECK(yaw == seen[1]);
            const lcd::StagePoint at = lcd::projected(
                *made, {yaw, seen[2], seen[3], seen[4], seen[5], seen[6], seen[7]}, vector(seen, 8));
            CHECK(at.x == seen[11]);
            CHECK(at.y == seen[12]);
            CHECK(at.depth == seen[13]);
            CHECK(lcd::wallLight(made->points[seen[14]].at, made->points[seen[15]].at, yaw) == seen[16]);
        }
    }
}

TEST_CASE("the show before a round: from frame to frame, with its cameras") {
    for (const Json& of : reference()["circuits"]) {
        const lcd::Track track = circuit(of["name"]);
        CAPTURE(of["name"].get<std::string>());
        for (std::size_t n = 0; n < of["shows"].size(); ++n) {
            const Json& it = of["shows"][n];
            CAPTURE(n);
            PreRaceShow show;
            show.setCircuit(&track);
            const Json& places = it["places"];
            const int mine = it["mine"];
            std::vector<PreRaceShow::GridRow> grid;
            for (std::size_t i = 0; i < places.size(); ++i)
                grid.push_back({.car = i, .player = static_cast<int>(i) == mine});
            PreRaceShow::Cars cars{.haze = it["haze"]};
            if (const Json& player = it["player"]; !player.is_null())
                cars.player = {vector(player), {player[3], player[4], player[5], player[6]}};
            if (!it["wheel"].is_null())
                cars.frontWheel = vector(it["wheel"]);
            cars.placeOf = [&](std::size_t car) {
                return places[car].is_null() ? std::nullopt : std::optional(vector(places[car]));
            };
            int ended = 0;
            double jump = -1000.0;
            for (std::size_t i = 0; i < it["steps"].size(); ++i) {
                CAPTURE(i);
                const Json& step = it["steps"][i];
                const double now = step[1];
                for (const Json& order : step[0]) {
                    const std::string what = order[0];
                    if (what == "arm") {
                        const Json& round = order[1];
                        show.arm(round.is_null() ? std::nullopt
                                                 : std::optional(PreRaceShow::Round{
                                                       "s" + std::to_string(round[0].get<int>()), round[1],
                                                       round[2] == 1, round[3]}),
                                 order[2] == 1 ? marksOf(it["marks"]) : std::nullopt);
                    } else if (what == "press") {
                        show.press(now);
                    } else if (what == "again") {
                        show.press(now + 0.2);
                    } else if (what == "next") {
                        show.next();
                    } else if (what == "skip") {
                        show.skip();
                    } else {
                        show.start();
                    }
                }
                const Json& given = step[2];
                const bool atLights = given[4] == 1;
                show.update({.seconds = given[0],
                             .allowed = given[1] == 1,
                             .suppressed = given[2] == 1,
                             .qualifying = given[3] == 1,
                             .atLights = atLights,
                             .practice = static_cast<PreRaceShow::Frame::Practice>(given[5].get<int>()),
                             .grid = atLights ? grid : std::vector<PreRaceShow::GridRow>(),
                             .playerS = given[6],
                             .music = some(given[7]),
                             .musicExpected = given[8] == 1});
                ended += show.takeEnd() ? 1 : 0;
                jump = show.takeJump().value_or(jump);
                const Json& then = step[3];
                CHECK(show.playing() == (then[0] == 1));
                CHECK((show.clock() ? show.clock()->time() : 0.0) == then[1]);
                const std::optional<lcd::ShowMoment> at =
                    show.clock() ? std::optional(show.clock()->at()) : std::nullopt;
                CHECK((at ? static_cast<int>(at->index) : -1) == then[2]);
                CHECK((at ? at->scene.pair.value_or(-1) : -1) == then[3]);
                CHECK(show.count() == then[4]);
                CHECK(show.wantsGrid() == (then[5] == 1));
                CHECK(show.gridShowNext() == (then[6] == 1));
                CHECK(ended == then[7]);
                CHECK(jump == then[8]);
                // The web's test camera: a 50 degree one of 1.78
                const std::optional<lcd::ShowView> view = show.view(1.78, cars);
                const Json& seen = step[4];
                CHECK(view.has_value() == (seen.is_array() || seen == 1));
                if (view && seen.is_array()) {
                    CHECK(view->position == vector(seen));
                    CHECK(view->lookAt == vector(seen, 3));
                    CHECK(view->fieldOfViewDeg == seen[6]);
                }
            }
        }
    }
}

TEST_CASE("the show before a round: what it keeps from one to the next") {
    const lcd::Track track = circuit(reference()["circuits"][0]["name"]);
    PreRaceShow show;
    show.setCircuit(&track);
    const PreRaceShow::Round round{.series = "one", .round = 0, .drivers = 4};
    const PreRaceShow::Round testDay{.series = "one", .round = 0, .test = true, .drivers = 1};
    const std::vector<PreRaceShow::GridRow> grid{{.car = 1}, {.car = 0, .player = true}};
    const PreRaceShow::Frame lights{.seconds = 0.1, .allowed = true, .atLights = true, .grid = grid};
    const PreRaceShow::Frame qualifying{.seconds = 0.1, .allowed = true, .qualifying = true};
    const auto without = [](PreRaceShow::Frame frame) {
        frame.suppressed = true;
        return frame;
    };

    SUBCASE("its kind") {
        show.arm(round);
        show.update(qualifying);
        REQUIRE(show.playing());
        CHECK(show.clock()->timeline().kind == lcd::ShowKind::Qualifying);
        show.start();
        show.update(lights);
        REQUIRE(show.playing());
        CHECK(show.clock()->timeline().kind == lcd::ShowKind::Grid);
    }
    SUBCASE("one that nobody wanted counts as shown") {
        show.arm(round);
        show.update(without(qualifying));
        CHECK(show.gridShowNext());
        show.update(qualifying);
        CHECK(!show.playing());
        show.update(without(lights));
        CHECK(!show.wantsGrid());
        show.update(lights);
        CHECK(!show.playing());
        // The next round has its own
        show.arm(PreRaceShow::Round{.series = "one", .round = 1, .drivers = 4});
        show.update(lights);
        CHECK(show.playing());
    }
    SUBCASE("a test day that nobody wanted, or that is under way, has none any more") {
        PreRaceShow::Frame stands{.seconds = 0.1, .allowed = true};
        stands.practice = PreRaceShow::Frame::Practice::Standing;
        PreRaceShow::Frame moves = stands;
        moves.practice = PreRaceShow::Frame::Practice::Moving;
        moves.seconds = 0.3;
        show.arm(testDay);
        SUBCASE("not wanted") {
            show.update(without(stands));
            show.update(stands);
            CHECK(!show.playing());
        }
        SUBCASE("under way") {
            show.update(moves);
            show.update(moves);
            show.update(stands);
            CHECK(!show.playing());
        }
        SUBCASE("moved a little, and another day's begins anew") {
            show.update(moves);
            show.arm(PreRaceShow::Round{.series = "one", .round = 1, .test = true, .drivers = 1});
            show.update(moves);
            show.update(stands);
            CHECK(show.playing());
        }
    }
    SUBCASE("it waits for its music each time, and presses and jumps are of one show") {
        PreRaceShow::Frame waits = qualifying;
        waits.musicExpected = true;
        waits.seconds = 0.5;
        show.arm(round);
        // Begun, then two seconds
        for (int i = 0; i < 5; ++i)
            show.update(waits);
        CHECK(show.clock()->time() == 0.0);
        show.update(waits);
        CHECK(show.clock()->time() > 0.0);
        show.press(10.0);
        show.start();
        waits = lights;
        waits.musicExpected = true;
        waits.seconds = 0.5;
        for (int i = 0; i < 5; ++i)
            show.update(waits);
        CHECK(show.clock()->time() == 0.0);
        CHECK(!show.takeJump());
        // Soon after the other show's press, and yet the first of this one
        show.press(10.1);
        CHECK(show.clock()->at().index == 1);
    }
    SUBCASE("a scene is told of as new once") {
        lcd::ShowClock clock(lcd::showTimeline(lcd::ShowKind::Race, 4, {}));
        clock.step(0.0);
        CHECK(clock.next(std::nullopt));
        CHECK(!clock.step(0.0));
        CHECK(clock.skip());
        CHECK(!clock.step(0.0));
    }
    SUBCASE("another circuit ends it, and has a flight of its own") {
        show.arm(round);
        show.update(lights);
        const std::optional<lcd::ShowView> here = show.view(1.78, {});
        CHECK(!show.takeEnd());
        const lcd::Track other = circuit(reference()["circuits"][1]["name"]);
        show.setCircuit(&other);
        CHECK(!show.playing());
        CHECK(show.takeEnd());
        show.arm(PreRaceShow::Round{.series = "one", .round = 1, .drivers = 4});
        show.update(lights);
        const std::optional<lcd::ShowView> there = show.view(1.78, {});
        REQUIRE(here);
        REQUIRE(there);
        CHECK(!(here->position == there->position));
    }
}
