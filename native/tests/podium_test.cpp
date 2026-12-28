#include "content/car_rig.hpp"
#include "content/car_wheels.hpp"
#include "content/standing_car.hpp"
#include "content/track_file.hpp"
#include "hud/hud_format.hpp"
#include "hud/podium_board.hpp"
#include "sim/podium.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

/// Against what the web's own code did (tools/podium-reference.ts), to the last bit
namespace {

using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json made = [] {
        std::ifstream in(kRepository / "native/tests/podium_reference.json");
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

lcd::Quaternion turn(const Json& of, std::size_t from = 0) {
    return {of[from], of[from + 1], of[from + 2], of[from + 3]};
}

lcd::Track circuit(const std::string& name) {
    if (name == "pad")
        return lcd::Track(lcd::loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json"));
    if (name.starts_with("wide")) {
        std::ifstream pad(kRepository / "test-content/tracks/test_pad/track_data.json");
        Json data = Json::parse(pad);
        const auto larger = [by = std::stod(name.substr(4))](Json& of) { of = of.get<double>() * by; };
        larger(data["metadata"]["lengthMeters"]);
        larger(data["metadata"]["sampleSpacingM"]);
        for (Json& slot : data["spawnGrid"])
            larger(slot["s"]);
        for (Json& it : data["samples"]) {
            larger(it["s"]);
            for (const char* place : {"p", "r"})
                std::ranges::for_each(it[place], larger);
        }
        return lcd::Track(lcd::parseTrack(data.dump(), name));
    }
    if (name == "round") {
        std::ifstream pad(kRepository / "test-content/tracks/test_pad/track_data.json");
        Json data = Json::parse(pad);
        data["metadata"]["lengthMeters"] = 3150;
        data["metadata"]["sampleSpacingM"] = 8.75;
        const Json slot = data["spawnGrid"][0];
        data["spawnGrid"] = Json::array({slot});
        data["spawnGrid"][0]["s"] = 3120;
        const Json samples = data["samples"];
        data["samples"] = Json::array();
        for (int i = 0; i < 360; i++) {
            const double x = 500.0 * lcd::js::sin(i / 57.29577951308232);
            const double z = 500.0 * lcd::js::cos(i / 57.29577951308232);
            Json it = samples[static_cast<std::size_t>(i)];
            it["s"] = i * 8.75;
            it["p"] = it["r"] = {x, 0.0, z};
            it["t"] = {z / 500.0, 0.0, -x / 500.0};
            data["samples"].push_back(it);
        }
        return lcd::Track(lcd::parseTrack(data.dump(), name));
    }
    std::ifstream in(kRepository / "native/tests/hilly_track.json");
    Json data = Json::parse(in);
    // Its way up a hill, as the tool's
    if (name == "climb")
        data["metadata"]["pointToPoint"] = {{"finishS", 2100}, {"endS", 2500}, {"startS", 6000}};
    return lcd::Track(lcd::parseTrack(data.dump(), name));
}

/// The tool's made-up ground
class Lay : public lcd::Ground {
public:
    explicit Lay(const Json& of)
        : at_{of["x"], of["y"], of["z"]}, fx_(of["fx"]), fz_(of["fz"]), bank_(of["bank"]), flat_(of["flat"]),
          grade_(of["grade"]), ripple_(of["ripple"]), hole_(of["hole"]) {}

    bool at(lcd::GroundPoint p, double from, lcd::GroundHit& hit) override {
        const double along = (p.x - at_.x) * fx_ + (p.z - at_.z) * fz_;
        const double across = (p.x - at_.x) * fz_ - (p.z - at_.z) * fx_;
        if (std::abs(along - hole_) < 2.0)
            return false;
        const double share = lcd::js::max(0.0, lcd::js::min(1.0, (flat_ - std::abs(along)) / 20.0));
        const double y = at_.y + bank_ * across * share + grade_ * along +
                         ripple_ * lcd::js::sin(p.x * 0.9) * lcd::js::sin(p.z * 0.7);
        if (y > from)
            return false;
        hit.height = y;
        return true;
    }

private:
    lcd::Vector3 at_;
    double fx_, fz_, bank_, flat_, grade_, ripple_, hole_;
};

std::vector<lcd::RaceResult> results(const Json& rows) {
    std::vector<lcd::RaceResult> out;
    for (const Json& row : rows)
        out.push_back({.car = row[0],
                       .player = row[1] == 1,
                       .time = some(row[2]),
                       .gap = some(row[3]),
                       .lapsDown = row[4],
                       .best = some(row[5]),
                       .out = row[6] == 1,
                       .disqualified = row[7] == 1});
    return out;
}

} // namespace

TEST_CASE("the show: the start's camera films when the web's does") {
    int films = 0;
    for (const Json& frames : reference()["starts"]) {
        lcd::StartCamera camera;
        for (const Json& web : frames) {
            if (web[0] == 1)
                camera.reset();
            const std::optional<double> progress = camera.update({.wanted = web[1] == 1,
                                                                  .atLights = web[2] == 1,
                                                                  .lights = web[3],
                                                                  .toLights = some(web[4]),
                                                                  .seconds = web[5]});
            REQUIRE(progress == some(web[6]));
            REQUIRE(camera.films() == progress.has_value());
            films += camera.films();
        }
    }
    CHECK(films > 500);
}

TEST_CASE("the show: the start's camera gives the view back in time, once") {
    lcd::StartCamera camera;
    lcd::StartCamera::Frame frame{.wanted = true, .atLights = true, .toLights = 8.0, .seconds = 0.05};
    double last = 0.0;
    int films = 0;
    for (; *frame.toLights > 0.0; *frame.toLights -= frame.seconds)
        if (camera.update(frame)) {
            last = *frame.toLights;
            films++;
        }
    CHECK(films > 100);
    CHECK(last > lcd::StartCamera::kEndsBefore);
    // Whatever the clock says now
    frame.toLights = 8.0;
    CHECK(!camera.update(frame));
    camera.reset();
    CHECK(camera.update(frame));
}

TEST_CASE("the show: the cameras round the car, and the sound behind the result, are the web's") {
    for (const Json& of : reference()["orbits"]) {
        const lcd::Vector3 place = vector(of["place"]);
        const lcd::Quaternion turned = turn(of["turn"]);
        const bool result = of["results"] == 1;
        const lcd::ShowView view =
            result ? lcd::resultsOrbit(of["t"], place, turned) : lcd::startOrbit(of["t"], place, turned);
        CHECK(view.position == vector(of["at"]));
        CHECK(view.lookAt == vector(of["look"]));
        CHECK(view.fieldOfViewDeg == (result ? 38.0 : 40.0));
    }
    lcd::ResultsHush hush;
    for (const Json& of : reference()["hush"])
        REQUIRE(hush.update(of[0] == 1, of[1]) == of[2].get<double>());
}

TEST_CASE("the show: the circuit from the air is the web's") {
    for (const Json& of : reference()["circuits"]) {
        const std::string name = of["name"];
        CAPTURE(name);
        const lcd::Track track = circuit(name);
        lcd::AerialTour tour(track);
        for (const Json& web : of["tours"]) {
            tour.restart(web["from"]);
            for (const Json& at : web["views"]) {
                CAPTURE(at[0].get<double>());
                const lcd::ShowView view = tour.view(at[0], at[1], at[2]);
                REQUIRE(view.position == vector(at, 3));
                REQUIRE(view.lookAt == vector(at, 6));
                REQUIRE(view.fieldOfViewDeg == at[9].get<double>());
            }
            // Through a matrix there: which places are in the picture is the same, but for one on its edge
            for (int i = 0; i < 12; i++)
                CHECK(tour.clearOfMenu(i) == web["clear"][static_cast<std::size_t>(i)].get<double>());
        }
    }
}

TEST_CASE("the show: where the first three stand, and their camera, are the web's") {
    int stood = 0;
    int moved = 0;
    for (const Json& of : reference()["circuits"]) {
        const std::string name = of["name"];
        CAPTURE(name);
        const lcd::Track track = circuit(name);
        for (const Json& web : of["sets"]) {
            Lay ground(web["lay"]);
            const double s = web["s"];
            CAPTURE(s);
            const auto stretch = lcd::podiumStretch(track, ground, s);
            REQUIRE(stretch.has_value() == !web["stretch"].is_null());
            if (stretch) {
                CHECK(stretch->bank == web["stretch"][0].get<double>());
                CHECK(stretch->tilt == web["stretch"][1].get<double>());
            }
            const double distance = lcd::podiumDistance(track, ground, s);
            CHECK(distance == web["distance"].get<double>());
            moved += distance != s;
            const auto set = lcd::podiumSet(track, ground);
            REQUIRE(set.has_value() == !web["set"].is_null());
            if (!set)
                continue;
            stood++;
            for (std::size_t i = 0; i < 3; i++) {
                CHECK(set->stands[i].position == vector(web["set"]["slots"][i]));
                CHECK(set->stands[i].turn == turn(web["set"]["slots"][i], 3));
            }
            CHECK(set->forward == vector(web["set"]["forward"]));
            CHECK(set->left == vector(web["set"]["left"]));
            const lcd::ShowView view = lcd::podiumView(*set, web["u"], web["aspect"]);
            lcd::Vector3 camera = vector(web["camera"]);
            // Then lowered in the tool, some of them
            CHECK(view.position.x == camera.x);
            CHECK(view.position.y == web["height"].get<double>());
            CHECK(view.position.z == camera.z);
            CHECK(view.lookAt == vector(web["look"]));
            lcd::liftOverGround(camera, ground);
            CHECK(camera == vector(web["lifted"]));
        }
    }
    CHECK(stood > 100);
    CHECK(moved > 5);
}

TEST_CASE("the show: when the podium comes and goes is the web's") {
    std::array<int, 5> seen{};
    for (const Json& of : reference()["flows"]) {
        lcd::PodiumFlow flow;
        for (const Json& web : of["frames"]) {
            const std::vector<lcd::RaceResult> race =
                web["race"].is_null() ? std::vector<lcd::RaceResult>{} : results(web["race"]);
            std::vector<std::size_t> stood;
            flow.update(race, web["final"] == 1, web["dt"], web["board"] == 1,
                        [&](const std::vector<lcd::PodiumPlace>& places) {
                            for (const lcd::PodiumPlace& it : places) {
                                stood.push_back(it.car);
                                CHECK(race[static_cast<std::size_t>(it.position) - 1].car == it.car);
                                CHECK(race[static_cast<std::size_t>(it.position) - 1].player == it.player);
                            }
                            return of["stands"].get<bool>();
                        });
            if (web["skip"] != 0)
                CHECK(flow.skip() == (web["skip"] == 2));
            REQUIRE(static_cast<int>(flow.stage()) == web["stage"].get<int>());
            CHECK(stood == web["rows"].get<std::vector<std::size_t>>());
            CHECK(flow.shotTime() == web["shot"].get<double>());
            CHECK(flow.boardTime() == web["boardS"].get<double>());
            seen[static_cast<std::size_t>(flow.stage())]++;
        }
    }
    for (const int count : seen)
        CHECK(count > 20);
}

TEST_CASE("the show: the podium's board is the web's") {
    int shown = 0;
    for (const Json& of : reference()["boards"]) {
        const lcd::hud::PodiumBoard board = lcd::hud::podiumBoard(results(of["results"]), of["final"]);
        const Json& web = of["board"];
        if (web.is_null()) {
            CHECK(board == lcd::hud::PodiumBoard{});
            continue;
        }
        shown++;
        const auto same = [](const std::vector<lcd::hud::PodiumBoard::Row>& rows, const Json& as) {
            REQUIRE(rows.size() == as.size());
            for (std::size_t i = 0; i < rows.size(); i++) {
                CHECK(rows[i].position == as[i][0].get<int>());
                CHECK(rows[i].car == as[i][1].get<std::size_t>());
            }
        };
        same(board.podium, web["podium"]);
        same(board.rest, web["rest"]);
        CHECK(board.playerApart == web["apart"].get<bool>());
        REQUIRE(board.fastest.has_value() == !web["fastest"].is_null());
        if (board.fastest) {
            CHECK(board.fastest->car == web["fastest"][0].get<std::size_t>());
            CHECK(board.fastest->lap == lcd::hud::formatLapTime(web["fastest"][1].get<double>()));
        }
        std::vector<std::string> gaps;
        for (const int place : {2, 1, 3})
            for (const auto& row : board.podium)
                if (row.position == place)
                    gaps.push_back(row.gap);
        for (const auto& row : board.rest)
            gaps.push_back(row.gap);
        CHECK(gaps == web["gaps"].get<std::vector<std::string>>());
    }
    CHECK(shown > 40);
}

TEST_CASE("the show: the podium's cars, its camera and its end") {
    const lcd::Track track = circuit("hilly");
    lcd::FlatGround ground(track.sampleAt(-30.0).position.y);
    lcd::RaceState race;
    race.phase = lcd::RaceState::Phase::Finished;
    lcd::Podium podium;
    CHECK(!podium.view(1.6, 0.0));
    podium.setCircuit(&track, &ground);
    podium.update(&race, 0.1, true);
    CHECK(podium.stage() == lcd::Podium::Stage::None);
    race.results = {
        {.car = 4, .time = 300.0}, {.car = 1, .time = 301.0}, {.car = 7, .player = true, .time = 302.0}};
    podium.update(&race, 0.1, true);
    REQUIRE(podium.shot());
    REQUIRE(podium.places().size() == 3);
    CHECK(podium.slotOf(0) == nullptr);
    const auto* second = podium.slotOf(1);
    const auto* first = podium.slotOf(4);
    REQUIRE(first != nullptr);
    REQUIRE(second != nullptr);
    REQUIRE(podium.slotOf(7) != nullptr);
    // On the right of the first, as the cars see it
    const lcd::Vector3 left = lcd::rotated({1.0, 0.0, 0.0}, first->turn);
    CHECK(lcd::dot(second->position - first->position, left) < -2.0);
    const auto view = podium.view(1.6, 0.0);
    REQUIRE(view);
    CHECK(lcd::distance(view->position, first->position) < 20.0);
    CHECK(podium.skip());
    CHECK(podium.stage() == lcd::Podium::Stage::Board);
    CHECK(podium.slotOf(4) == nullptr);
    CHECK(podium.places().empty());
    const auto above = podium.view(1.6, 0.0);
    REQUIRE(above);
    CHECK(above->position.y > first->position.y + 60.0);
    podium.update(&race, 15.0, true);
    CHECK(podium.boardShare() == 0.5);
    podium.update(&race, 15.0, true);
    CHECK(podium.stage() == lcd::Podium::Stage::Done);
    CHECK(!podium.view(1.6, 0.0));
    CHECK(!podium.skip());
    // Another race
    podium.update(nullptr, 0.1, true);
    CHECK(podium.stage() == lcd::Podium::Stage::None);
}

TEST_CASE("the show: a car stands on its wheels") {
    lcd::Model model = lcd::loadModel(
        kRepository / "test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/bonneville-58.glb");
    const lcd::CarRig rig(model);
    const lcd::CarWheels wheels(model);
    const lcd::Vector3 at{40.0, 5.0, -7.0};
    const lcd::Quaternion turned = lcd::aroundAxis({0.0, 1.0, 0.0}, 0.7);
    const auto seats = rig.seatedWheels(wheels.tyres());
    // The ground a little under it, over it, and too far over it to be its own
    for (const double height : {4.8, 5.0, 5.95, 6.05}) {
        CAPTURE(height);
        lcd::FlatGround ground(height);
        const lcd::CarPose car = lcd::standingCar(rig, wheels, at, turned, ground);
        CHECK(car.position == at);
        CHECK(car.orientation == turned);
        const double foot = height > 6.0 ? 5.0 : height;
        for (std::size_t i = 0; i < lcd::kWheels; i++) {
            const lcd::WheelPose& wheel = car.wheels[i];
            REQUIRE(wheel.stand);
            REQUIRE(wheel.road);
            REQUIRE(seats[i]);
            CHECK(*wheel.road == doctest::Approx(foot));
            CHECK(wheel.stand->onRoad);
            CHECK(wheel.stand->radius == wheels.tyres()[i]->radius);
            CHECK(wheel.stand->pressed == 0.006);
            CHECK(wheel.hubHeight == doctest::Approx(foot + wheel.stand->radius - 0.006));
            CHECK(wheel.stand->hub.y - wheel.stand->foot.y == doctest::Approx(wheel.stand->radius - 0.006));
            CHECK(wheel.stand->hub.x == seats[i]->centre.x);
            CHECK(wheel.stand->hub.z == seats[i]->centre.z);
            CHECK(wheel.stand->foot.x == doctest::Approx(seats[i]->centre.x));
            CHECK(wheel.stand->foot.z == doctest::Approx(seats[i]->centre.z));
        }
        const lcd::CarPose gone = lcd::outOfSight(car);
        CHECK(gone.position.y == at.y - 1000.0);
        CHECK(gone.wheels[2].hubHeight == car.wheels[2].hubHeight - 1000.0);
        CHECK(*gone.wheels[2].road == *car.wheels[2].road - 1000.0);
    }
    // A model whose tyres aren't known
    lcd::FlatGround ground(5.0);
    const lcd::CarPose plain = lcd::standingCar(lcd::CarRig(lcd::Model{}), {}, at, turned, ground);
    CHECK(plain.wheels[0].stand->hub == lcd::Vector3{0.75, 0.33 - 0.006, 1.3});
    CHECK(plain.wheels[3].stand->hub == lcd::Vector3{-0.75, 0.33 - 0.006, -1.3});
}
