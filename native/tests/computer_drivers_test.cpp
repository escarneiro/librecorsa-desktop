#include "content/car_file.hpp"
#include "content/circuit_ground.hpp"
#include "content/circuit_walls.hpp"
#include "content/model.hpp"
#include "content/track_file.hpp"
#include "core/jsmath.hpp"
#include "sim/computer_drivers.hpp"
#include "sim/day_clock.hpp"
#include "sim/dice.hpp"
#include "sim/driven_car.hpp"
#include "sim/driver_hands.hpp"
#include "sim/driver_tuning.hpp"
#include "sim/mesh_ground.hpp"
#include "sim/section_learning.hpp"
#include "sim/track.hpp"
#include "sim/weather.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

/// The computer's drivers against the web's own code to the last bit (tools/computer-drivers-reference.ts)
namespace {

using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;
constexpr double kStep = 0.002;

std::string text(const std::filesystem::path& file) {
    std::ifstream in(file);
    REQUIRE(in.is_open());
    return {std::istreambuf_iterator<char>(in), {}};
}

const Json& reference() {
    static const Json made = Json::parse(text(kRepository / "native/tests/computer_drivers_reference.json"));
    return made;
}

/// As `Hash` in the tool
class Hash {
public:
    void add(double value) {
        const std::uint64_t bits =
            std::isnan(value) ? 0x7ff8000000000000u : std::bit_cast<std::uint64_t>(value);
        for (const std::uint32_t word :
             {static_cast<std::uint32_t>(bits >> 32), static_cast<std::uint32_t>(bits)}) {
            a_ = (a_ ^ word) * 0x01000193u;
            a_ ^= a_ >> 15;
            b_ = (b_ ^ word) * 0x5bd1e995u;
            b_ ^= b_ >> 13;
        }
    }
    std::string text() const {
        std::array<char, 17> out{};
        std::snprintf(out.data(), out.size(), "%08x%08x", a_, b_);
        return out.data();
    }

private:
    std::uint32_t a_ = 0x811c9dc5u;
    std::uint32_t b_ = 0x1234567u;
};

/// The Test Pad, or its made-up model's circuit, whose lines swing out onto the kerbs
struct Circuit {
    std::unique_ptr<lcd::Track> track;
    std::unique_ptr<lcd::MeshGround> ground;
    std::unique_ptr<lcd::Walls> walls;
};

Circuit circuitOf(const std::string& where) {
    Json data = Json::parse(text(kRepository / "test-content/tracks/test_pad/track_data.json"));
    const bool model = where != "pad";
    if (model)
        for (Json& sample : data["samples"]) {
            const double s = sample["s"];
            for (const Json& swing : reference().at("swings")) {
                const double from = swing[0];
                const double to = swing[1];
                if (!(s > from && s < to))
                    continue;
                for (const char* key : {"ro", "roGt3", "roRoad"})
                    if (std::string_view(key) == "ro" || sample.contains(key))
                        sample[key] = swing[2].get<double>() *
                                      lcd::js::sin((std::numbers::pi * (s - from)) / (to - from));
                break;
            }
        }
    if (where == "tallKerbs")
        data["metadata"]["surfaceTable"] = {{"kerb", {{"maxRiseM", 0.2}}}};
    lcd::TrackData read = lcd::parseTrack(data.dump(), "test_pad");
    Circuit out{.track = std::make_unique<lcd::Track>(read), .ground = nullptr, .walls = nullptr};
    if (!model)
        return out;
    const lcd::Model drawn = lcd::loadModel(kRepository / "native/tests/pad_model.glb");
    out.ground = std::make_unique<lcd::MeshGround>(lcd::modelGroundLayers(drawn, true).value(),
                                                   out.track->data().surfaces, true);
    read.mesh.emplace().barrierMeshes = reference().at("barriers").get<std::vector<std::string>>();
    out.walls = std::make_unique<lcd::Walls>(lcd::circuitWalls(drawn, lcd::Track(std::move(read))));
    return out;
}

/// As `lookAt` in the tool
void look(const lcd::DrivenCar& car, Hash& hash) {
    const lcd::VehicleState& state = car.vehicle().state();
    for (const lcd::Vector3& of : {state.position, state.velocity, state.turning})
        for (const double y : {of.x, of.y, of.z})
            hash.add(y);
    for (const double y :
         {state.orientation.x, state.orientation.y, state.orientation.z, state.orientation.w})
        hash.add(y);
    for (const lcd::VehicleWheel& w : state.wheels)
        for (const double y : {w.spin, w.load, w.heat.meanSurface})
            hash.add(y);
    for (const lcd::VehicleWheel& w : state.wheels)
        hash.add(w.disc.surface);
    for (const double y :
         {static_cast<double>(state.drive.gear), state.drive.engineSpeed, car.place().s, car.place().lateral,
          car.place().forwards, car.place().sideways, car.place().turning, car.steering(), car.times().now,
          car.place().offTrack ? 1.0 : 0.0})
        hash.add(y);
}

double orNever(const Json& value) {
    return value.is_null() ? std::numeric_limits<double>::infinity() : value.get<double>();
}

void dialled(const Json& d, const Circuit& circuit) {
    lcd::DrivenCar car(lcd::ownCar(d.at("car").get<std::string>()), *circuit.track, circuit.ground.get(),
                       circuit.walls.get());
    car.vehicle().light = !d.value("heavy", false);
    car.autopilotDrives = true;
    car.autopilotRecovers = false;
    car.autopilotKicksDown = true;
    car.burnsFuel = true;
    car.vehicle().surroundings.water = d.value("water", 0.0);
    car.vehicle().surroundings.wetness = d.value("wetness", 0.0);
    car.toGrid();
    if (d.contains("at"))
        car.toPlace(d["at"][0], d["at"][2], d["at"][1]);
    lcd::Autopilot& driver = car.autopilot();
    if (d.contains("speeds")) {
        double i = 0.0;
        for (const float v : driver.line().speeds()) {
            driver.speeds.push_back(static_cast<double>(v) * d["speeds"].get<double>() *
                                    (1.0 + 0.03 * lcd::js::sin(i / 90.0)));
            i++;
        }
    }
    const std::map<std::string, double*> dials{{"pace", &driver.pace},
                                               {"skill", &driver.skill},
                                               {"gain", &driver.steeringGain},
                                               {"cap", &driver.cap},
                                               {"offset", &driver.offset}};
    std::map<std::string, std::size_t> next;
    const std::size_t chunk = reference().at("chunk");
    const Json& hashes = d.at("hashes");
    Hash hash;
    for (std::size_t k = 0; static_cast<double>(k) * kStep < d.at("seconds").get<double>(); k++) {
        const double now = static_cast<double>(k) * kStep;
        for (const auto& [dial, points] : d.at("dials").items())
            for (std::size_t& i = next[dial]; i < points.size() && points[i][0] <= now; i++)
                *dials.at(dial) = orNever(points[i][1]);
        car.drive(kStep, {});
        look(car, hash);
        hash.add(driver.target(car.vehicle(), circuit.track->sampleAt(car.place().s)));
        if ((k + 1) % chunk == 0)
            REQUIRE_MESSAGE(hash.text() == hashes.at((k + 1) / chunk - 1).get<std::string>(),
                            "in the steps to ", now, " s");
    }
}

void race(const Json& r, const Circuit& circuit) {
    const lcd::Track& track = *circuit.track;
    lcd::DriverField field(track);
    const lcd::CarData data = lcd::ownCar(r.at("car").get<std::string>());
    std::vector<std::unique_ptr<lcd::DrivenCar>> cars;
    for (const Json& racer : r.at("racers")) {
        lcd::DrivenCar& car = *cars.emplace_back(
            std::make_unique<lcd::DrivenCar>(data, track, circuit.ground.get(), circuit.walls.get(),
                                             cars.empty() ? nullptr : cars[0]->edges()));
        field.add(car, lcd::driverProfiles()[racer.at("driver").get<std::size_t>()], r.at("skill"));
    }
    std::unique_ptr<lcd::Weather> weather;
    const bool standing = !r.at("racers")[0].contains("at");
    for (int n = 0; n < r.value("race", 1); n++) {
        weather = std::make_unique<lcd::Weather>(
            track.length(), lcd::Weather::Start{.kind = lcd::weatherOf(r.value("weather", "clear")).value(),
                                                .hour = lcd::hourOf("midday").value(),
                                                .pace = 1.0,
                                                .seed = r.value("weatherSeed", 3.0)});
        for (std::size_t i = 0; i < cars.size(); i++) {
            const Json& racer = r.at("racers")[i];
            if (racer.contains("at"))
                cars[i]->toPlace(racer["at"][0], racer["at"][2], racer["at"][1]);
            else
                cars[i]->toGrid(i, true);
        }
        field.start(r.at("seed").get<std::uint32_t>(), standing,
                    lcd::damageLevelNamed(r.value("damage", "reduced")), weather.get());
    }
    const double step = 1.0 / r.value("rate", 60.0);
    const std::size_t chunk = reference().at("chunk");
    const Json& hashes = r.at("hashes");
    const Json shoves = r.value("shoves", Json::array());
    std::size_t shoved = 0;
    Hash hash;
    for (std::size_t k = 0; static_cast<double>(k) * step < r.at("seconds").get<double>(); k++) {
        const double now = static_cast<double>(k) * step;
        for (; shoved < shoves.size() && shoves[shoved][0] <= now; shoved++) {
            const Json& by = shoves[shoved];
            lcd::DrivenCar& car = *cars[by[1].get<std::size_t>()];
            const lcd::TrackSample at = track.sampleAt(car.place().s);
            const double along = by[3];
            const double across = by[4];
            car.shove({.move = {},
                       .velocity = {at.tangent.x * along + at.binormal.x * across,
                                    at.tangent.z * along + at.binormal.z * across},
                       .turning = by[2]});
        }
        weather->advance(step);
        field.drive(step, weather.get());
        for (const auto& driver : field.drivers()) {
            if (driver->removed())
                continue;
            look(driver->car(), hash);
            const lcd::Autopilot& pilot = driver->car().autopilot();
            for (const double y : {static_cast<double>(driver->hands().mode()), driver->aside(), pilot.pace,
                                   std::min(999.0, pilot.cap), driver->clock().distance(),
                                   static_cast<double>(driver->clock().laps()), driver->damage().overall(),
                                   static_cast<double>(driver->car().compound())})
                hash.add(y);
        }
        if ((k + 1) % chunk == 0)
            REQUIRE_MESSAGE(hash.text() == hashes.at((k + 1) / chunk - 1).get<std::string>(),
                            "in the frames to ", now, " s");
    }
    for (std::size_t i = 0; i < cars.size(); i++) {
        const lcd::ComputerDriver& driver = *field.drivers()[i];
        const Json& end = r.at("ends")[i];
        CHECK(driver.tally().spins == end.at("spins"));
        CHECK(driver.tally().mistakes == end.at("mistakes"));
        CHECK(driver.tally().recoveries == end.at("recoveries"));
        CHECK(driver.tally().marshals == end.at("marshals"));
        CHECK(driver.retired() == end.at("retired"));
        CHECK(driver.removed() == end.at("removed"));
    }
}

/// The Test Pad with its corners' numbers changed, and hills, as `lapOf` in the tool
lcd::Track lapOf(const std::string& kind) {
    Json data = Json::parse(text(kRepository / "test-content/tracks/test_pad/track_data.json"));
    Json& samples = data["samples"];
    for (std::size_t i = 0; i < samples.size(); i++) {
        Json& sample = samples[i];
        const int corner = sample["turn"];
        if (kind == "without corners" || (kind == "one corner" && corner != 3))
            sample["turn"] = 0;
        if (kind == "over the line")
            sample["turn"] = i < 6 || i > 350 ? 9 : corner == 5 ? 2 : corner;
        if (kind == "hills")
            sample["p"][1] = 5.0 * lcd::js::sin((2.0 * std::numbers::pi * 7.0 * static_cast<double>(i)) /
                                                static_cast<double>(samples.size()));
    }
    return lcd::Track(lcd::parseTrack(data.dump(), "test_pad"));
}

/// Hands with a car that slides, stops and turns by chance, as `hands` in the tool
std::string handled(std::uint32_t seed, double skill) {
    lcd::Dice dice(seed);
    lcd::DriverHands hands;
    hands.become(skill, dice());
    lcd::HandledCar car{.forwards = 40.0};
    Hash hash;
    for (int k = 0; k < 40000; k++) {
        if (k % 40 == 0) {
            const double wild = dice();
            const bool slow = dice() < 0.4;
            const double speed = dice();
            car.forwards = slow ? speed * 9.0 - 2.0 : 60.0 * speed - (wild > 0.95 ? 40.0 : 0.0);
            car.sideways = (dice() - 0.5) * (wild > 0.8 ? 40.0 : 4.0);
            car.turning = (dice() - 0.5) * (wild > 0.7 ? 5.0 : 0.5);
            car.roadTurning = (dice() - 0.5) * 0.4;
            car.heading = (dice() - 0.5) * (wild > 0.6 ? 6.2 : 0.8);
            car.lateral = (dice() - 0.5) * 12.0;
            car.steer = dice() - 0.5;
            car.throttle = dice();
            car.brake = dice();
            const double what = dice();
            if (what < 0.25)
                hands.knock(car, dice() < 0.3);
            else if (what < 0.29)
                hands.stall();
            else if (what > 0.9995)
                hands.retire();
        }
        if (hands.needsMarshals() && k % 600 == 0)
            hands.moved();
        const lcd::Handled out = hands.drive(0.02, car, dice() < 0.7);
        hash.add(static_cast<double>(hands.mode()));
        hash.add(out.byHand ? 0.0 : 1.0);
        hash.add(hands.needsMarshals() ? 1.0 : 0.0);
        if (out.byHand)
            for (const double y : {out.byHand->throttle, out.byHand->brake, out.byHand->steer})
                hash.add(y);
        else
            hash.add(out.cap);
    }
    return hash.text();
}

/// What a driver learns from corners driven by chance, as `learning` in the tool
std::string learnt(std::uint32_t seed) {
    const lcd::Track track = lapOf("as it is");
    lcd::Dice dice(seed);
    lcd::SectionLearning learning(lcd::lapSections(track), track.length());
    Hash hash;
    double s = 700.0;
    double kind = 0.0;
    int judged = 0;
    for (int k = 0; k < 60000; k++) {
        if (k % 25 == 0)
            kind = dice();
        s = std::fmod(s + 1.0 + 3.0 * dice(), track.length());
        if (dice() < 0.0004)
            learning.interrupt();
        const bool bad = kind > 0.985;
        lcd::SectionLearning::Moment now{.s = s};
        now.offRoad = bad && dice() < 0.1;
        now.away = dice() * (kind > 0.97 ? 3.2 : 0.99);
        now.slip = dice() * (kind > 0.96 ? 1.2 : 0.99);
        now.locked = bad && dice() < 0.1;
        now.aside = (dice() - 0.5) * (kind < 0.01 ? 3.0 : 1.0);
        now.touched = kind < 0.005;
        if (learning.watch(now))
            judged++;
        if (k % 50 != 0)
            continue;
        for (const double at : {s, 100.0, 760.0, 1500.0}) {
            hash.add(learning.at(at).brakeReserve);
            hash.add(learning.at(at).corners);
        }
        hash.add(judged);
    }
    return hash.text();
}

} // namespace

TEST_CASE("computer drivers: who they are, and what a skill means") {
    const Json& drivers = reference().at("makings").at("drivers");
    REQUIRE(lcd::driverProfiles().size() == drivers.size());
    for (std::size_t i = 0; i < drivers.size(); i++) {
        const lcd::DriverProfile& driver = lcd::driverProfiles()[i];
        CAPTURE(driver.code);
        CHECK(driver.code == drivers[i][0].get<std::string>());
        CHECK(driver.colour == drivers[i][1].get<std::uint32_t>());
        CHECK(driver.pace == drivers[i][2].get<double>());
        CHECK(driver.aggression == drivers[i][3].get<double>());
        CHECK(driver.steadiness == drivers[i][4].get<double>());
    }
    int skills = 0;
    for (const Json& of : reference().at("makings").at("skills")) {
        const lcd::SkillLevel level = lcd::skillLevel(of[0]);
        CAPTURE(of[0].get<double>());
        CHECK(level.pace == of[1].get<double>());
        CHECK(level.brakeReserve == of[2].get<double>());
        CHECK(level.corners == of[3].get<double>());
        CHECK(level.lapSpread == of[4].get<double>());
        CHECK(level.brakeSpread == of[5].get<double>());
        CHECK(level.mistakes == of[6].get<double>());
        CHECK(level.field == of[7].get<double>());
        skills++;
    }
    CHECK(skills == 11);
}

TEST_CASE("computer drivers: the same dice as the web's") {
    const Json& rolls = reference().at("makings").at("dice");
    REQUIRE(rolls.size() == 6);
    CHECK(lcd::seedOf("KIG") == rolls[4][0].get<std::uint32_t>());
    CHECK(lcd::seedOf("a longer name") == rolls[5][0].get<std::uint32_t>());
    for (const Json& roll : rolls) {
        lcd::Dice dice(roll[0].get<std::uint32_t>());
        CHECK(dice() == roll[1].get<double>());
        CHECK(dice() == roll[2].get<double>());
        CHECK(dice.around() == roll[3].get<double>());
        CHECK(dice.around() == roll[4].get<double>());
        CHECK(dice() == roll[5].get<double>());
    }
}

TEST_CASE("computer drivers: a lap in corners, and a car's own speeds as they take them") {
    std::vector<float> own(371);
    for (std::size_t i = 0; i < own.size(); i++) {
        const auto at = static_cast<double>(i);
        own[i] = static_cast<float>(42.0 + 24.0 * lcd::js::sin(at / 17.0) + 9.0 * lcd::js::sin(at / 5.0));
    }
    int laps = 0;
    for (const Json& lap : reference().at("makings").at("laps")) {
        CAPTURE(lap.at("lap").get<std::string>());
        const lcd::Track track = lapOf(lap.at("lap"));
        const std::vector<lcd::LapSection> sections = lcd::lapSections(track);
        const Json& expected = lap.at("sections");
        REQUIRE(sections.size() == expected.size());
        for (std::size_t i = 0; i < sections.size(); i++) {
            CHECK(sections[i].from == expected[i][0].get<double>());
            CHECK(sections[i].to == expected[i][1].get<double>());
        }
        const Json& in = lap.at("in");
        REQUIRE(in.size() == 40);
        for (std::size_t i = 0; i < in.size(); i++)
            for (std::size_t c = 0; c < sections.size(); c++)
                CHECK(sections[c].has(static_cast<double>(i) * 53.7 - 150.0, track.length()) ==
                      in[i][c].get<bool>());

        const lcd::BrakingBySpeed braking = lcd::brakingOf(own, track.length());
        REQUIRE(lap.at("braking").size() == braking.size());
        for (std::size_t v = 0; v < braking.size(); v++)
            CHECK(static_cast<double>(braking[v]) == lap.at("braking")[v].get<double>());
        constexpr std::array<std::array<double, 2>, 4> kChanges{
            {{0.0, 1.0}, {0.1, 1.02}, {0.95, 0.96}, {-0.2, 1.06}}};
        for (std::size_t i = 0; i < kChanges.size(); i++) {
            const auto [reserve, corners] = kChanges[i];
            const auto change = [reserve, corners](double s) {
                return lcd::SpeedChange{.brakeReserve = reserve + 0.05 * lcd::js::sin(s / 90.0),
                                        .corners = corners};
            };
            Hash hash;
            for (const double speed : lcd::targetSpeeds(own, track, change, braking))
                hash.add(speed);
            CHECK(hash.text() == lap.at("targets")[i].get<std::string>());
        }
        laps++;
    }
    CHECK(laps == 5);
}

TEST_CASE("computer drivers: their hands, and what they learn of each corner") {
    int seeds = 0;
    for (const Json& of : reference().at("makings").at("hands")) {
        CHECK(handled(of.at("seed"), of.at("skill")) == of.at("hash").get<std::string>());
        seeds++;
    }
    for (const Json& of : reference().at("makings").at("learning")) {
        CHECK(learnt(of.at("seed")) == of.at("hash").get<std::string>());
        seeds++;
    }
    CHECK(seeds == 6);
}

TEST_CASE("computer drivers: an autopilot with a field's dials drives as in the web") {
    std::map<std::string, Circuit> circuits;
    int drives = 0;
    for (const Json& d : reference().at("dialled")) {
        const std::string where = d.at("where");
        if (!circuits.contains(where))
            circuits.emplace(where, circuitOf(where));
        SUBCASE(d.at("name").get<std::string>().c_str()) {
            dialled(d, circuits.at(where));
        }
        drives++;
    }
    CHECK(drives > 20);
}

TEST_CASE("computer drivers: a field without traffic races as in the web") {
    std::map<std::string, Circuit> circuits;
    int races = 0;
    for (const Json& r : reference().at("races")) {
        const std::string where = r.at("where");
        SUBCASE(r.at("name").get<std::string>().c_str()) {
            if (!circuits.contains(where))
                circuits.emplace(where, circuitOf(where));
            race(r, circuits.at(where));
        }
        races++;
    }
    CHECK(races > 20);
}
