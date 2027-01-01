#include "content/car_file.hpp"
#include "content/circuit_ground.hpp"
#include "content/circuit_walls.hpp"
#include "content/model.hpp"
#include "content/track_file.hpp"
#include "core/jsmath.hpp"
#include "sim/computer_drivers.hpp"
#include "sim/cool_down.hpp"
#include "sim/day_clock.hpp"
#include "sim/dice.hpp"
#include "sim/drive_thread.hpp"
#include "sim/driven_car.hpp"
#include "sim/driver_hands.hpp"
#include "sim/driver_tuning.hpp"
#include "sim/mesh_ground.hpp"
#include "sim/race.hpp"
#include "sim/race_fuel.hpp"
#include "sim/racecraft.hpp"
#include "sim/room_computers.hpp"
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
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <numbers>
#include <optional>
#include <span>
#include <string>
#include <utility>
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

bool hasPits(const std::string& where) {
    return where == "pits" || where == "padModelPits";
}

/// The Test Pad, also with a narrow road, or its made-up model's circuit, whose lines swing out onto the
/// kerbs
struct Circuit {
    std::unique_ptr<lcd::Track> track;
    std::unique_ptr<lcd::MeshGround> ground;
    std::unique_ptr<lcd::Walls> walls;
};

Circuit circuitOf(const std::string& where) {
    Json data = Json::parse(text(kRepository / "test-content/tracks/test_pad/track_data.json"));
    const bool model = where == "padModel" || where == "tallKerbs" || where == "padModelPits";
    if (where == "narrow")
        for (const Json& narrow : reference().at("narrows"))
            for (Json& sample : data["samples"])
                if (sample["s"] >= narrow[0] && sample["s"] < narrow[1])
                    sample["w"] = narrow[2];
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
    const lcd::TrackData plain = lcd::parseTrack(data.dump(), "test_pad");
    // Right of the lap, and left of it, as `LANES` in the tool
    if (hasPits(where))
        data["pitLane"] = Json::parse(text(kRepository / "native/tests/pit_road_reference.json"))["circuits"]
                                     [where == "pits" ? 10 : 11]["pitLane"];
    lcd::TrackData read = lcd::parseTrack(data.dump(), "test_pad");
    Circuit out{.track = std::make_unique<lcd::Track>(read), .ground = nullptr, .walls = nullptr};
    if (!model)
        return out;
    const lcd::Model drawn = lcd::loadModel(kRepository / "native/tests/pad_model.glb");
    out.ground = std::make_unique<lcd::MeshGround>(lcd::modelGroundLayers(drawn, true).value(),
                                                   out.track->data().surfaces, true);
    read.mesh.emplace().barrierMeshes = reference().at("barriers").get<std::vector<std::string>>();
    read.pitLane = plain.pitLane;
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
    if (car.vehicle().car().hybrid)
        for (const double y : {state.drive.battery, state.flaps.open, car.overtakes() ? 1.0 : 0.0})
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

/// The player's car in a race: on its autopilot, or steered along the road, as in the tool
class Player {
public:
    Player(const Json& how, const Circuit& circuit, std::shared_ptr<const lcd::AutopilotEdges> edges)
        : car(lcd::ownCar(how.at("car").get<std::string>()), *circuit.track, circuit.ground.get(),
              circuit.walls.get(), std::move(edges)),
          track_(*circuit.track), drives_(how.at("drives")) {
        car.autopilotRecovers = false;
        car.onPro = true;
        car.aids = car.vehicle().car().pro;
        car.autopilot().pace = 0.93;
        car.autopilot().skill = 80.0;
        if (how.contains("at"))
            car.toPlace(how["at"][0], how["at"][2], how["at"][1]);
    }

    /// The autopilot or the hands, whoever has the car now
    void take(double now) {
        for (; next_ < drives_.size() && drives_[next_][0] <= now; next_++)
            byHand_ = drives_[next_][1];
        car.autopilotDrives = byHand_.is_null();
    }
    /// Its start by the clutch, as `Start` in the tool
    void byClutch(const Json& how, double now, bool lit, lcd::PlayerInput& input) {
        if (!lit && !lightsOutAt_)
            lightsOutAt_ = now;
        const double from = how.contains("at") ? how["at"].get<double>()
                            : lightsOutAt_     ? *lightsOutAt_ + how.at("after").get<double>()
                                               : 1e9;
        const double out = now - from;
        input.clutch =
            how.contains("again") && out > how["again"] ? 1.0 : 1.0 - std::clamp(out / 0.3, 0.0, 1.0);
        if (out < 0.0)
            input.throttle = how.at("revs");
    }

    /// @param held it stands on the grid
    /// @param other what it is driven with instead
    /// @param race with a start of its own
    /// @returns the pedals before a limiter
    void drive(double now, double step, bool held, const std::optional<lcd::PlayerInput>& other,
               lcd::Race* race = nullptr, const Json& start = {}) {
        const lcd::CarPlace& at = car.place();
        const double across = now > 0.0 ? (at.lateral - last_) / step : 0.0;
        last_ = at.lateral;
        const double lane = byHand_.is_null() ? 0.0 : byHand_[0].get<double>();
        const double speed = byHand_.is_null() ? 0.0 : byHand_[1].get<double>();
        const double bend =
            track_.curvatureAt(std::fmod(at.s + 0.3 * std::max(0.0, at.forwards), track_.length()));
        if (start.contains("moved") && !moved_ && start["moved"][0] <= now) {
            moved_ = true;
            car.toPlace(start["moved"][1], 16.0, 0.0, false);
        }
        lcd::PlayerInput input;
        input.steer = std::clamp(0.012 * (lane - at.lateral) - 0.02 * across + 6.0 * bend, -0.5, 0.5);
        input.throttle = std::clamp(0.3 * (speed - at.forwards), 0.0, 1.0);
        input.brake = std::clamp(0.15 * (at.forwards - speed), 0.0, 1.0);
        if (start.contains("clutch"))
            byClutch(start["clutch"], now, held, input);
        if (start.contains("limited")) {
            car.limiter = car.autopilotDrives ? std::nullopt : race->formationPace();
            if (car.limiter) {
                const lcd::LimitedPedals pedals = lcd::limitedPedals(
                    std::abs(car.place().forwards), *car.limiter, input.throttle, input.brake);
                input.throttle = pedals.throttle;
                input.brake = pedals.brake;
            }
        }
        if (race != nullptr)
            race->pedals = {.throttle = input.throttle, .clutch = input.clutch};
        car.heldOnGrid = held && start.contains("clutch") && !race->gridStands();
        if (!held || car.heldOnGrid)
            car.drive(step, other.value_or(input));
    }

    /// Back at an earlier moment
    void placed() { last_ = car.place().lateral; }

    lcd::DrivenCar car;

private:
    const lcd::Track& track_;
    const Json& drives_;
    std::size_t next_ = 0;
    Json byHand_;
    double last_ = 0.0;
    bool moved_ = false;
    std::optional<double> lightsOutAt_;
};

lcd::RaceSetup setupOf(const Json& r) {
    using Setup = lcd::RaceSetup;
    const Json& raced = r.at("raced");
    Setup out;
    out.damage = lcd::damageLevelNamed(r.value("damage", "reduced"));
    out.laps = raced.value("laps", 1);
    if (raced.contains("minutes")) {
        out.length = Setup::Length::Time;
        out.minutes = raced["minutes"];
    }
    out.place = std::map<std::string, Setup::Place>{{"back", Setup::Place::Back},
                                                    {"middle", Setup::Place::Middle},
                                                    {"front", Setup::Place::Front},
                                                    {"random", Setup::Place::Random}}
                    .at(raced.value("place", "back"));
    out.order = std::map<std::string, Setup::Order>{{"pace", Setup::Order::Pace},
                                                    {"qualifying", Setup::Order::Qualifying},
                                                    {"reversed", Setup::Order::Reversed}}
                    .at(raced.value("order", "qualifying"));
    out.manners = std::map<std::string, Setup::Manners>{{"clean", Setup::Manners::Clean},
                                                        {"normal", Setup::Manners::Normal},
                                                        {"hard", Setup::Manners::Hard}}
                      .at(raced.value("manners", "normal"));
    const Json start = raced.value("start", Json::object());
    if (start.value("rolling", false))
        out.start = Setup::Start::Rolling;
    out.byHand = start.contains("clutch");
    out.fuel = raced.value("fuel", false);
    out.stops = raced.value("stops", 0);
    out.twoCompounds = raced.value("two", false);
    return out;
}

/// What a race's grid is made of after a qualifying
std::optional<lcd::Qualified> qualifiedOf(const Json& r) {
    if (!r.at("raced").contains("qualified"))
        return std::nullopt;
    const Json& of = r["raced"]["qualified"];
    const auto lap = [](const Json& ms) { return ms.is_null() ? std::nullopt : std::optional(ms.get<double>()); };
    return lcd::Qualified{.best = lap(of[0]), .usual = lap(of[1])};
}

/// All that a race says of itself, as `say` in the tool
/// @param starts with what it says of its start
void look(lcd::Race& race, Hash& hash, bool starts, bool pits) {
    const lcd::RaceState now = race.state();
    const auto number = [&hash](const std::optional<double>& y) { hash.add(y.value_or(-1.0)); };
    const auto yes = [&hash](bool y) { hash.add(y ? 1.0 : -1.0); };
    const auto split = [&](const std::optional<lcd::Split>& of) {
        hash.add(of ? static_cast<double>(of->car) : -1.0);
        if (of) {
            hash.add(of->gap);
            number(of->grew);
        }
    };
    hash.add(static_cast<double>(now.phase));
    hash.add(now.lights);
    hash.add(static_cast<double>(now.position));
    hash.add(now.lap);
    hash.add(now.laps ? *now.laps : -1.0);
    number(now.timeLeft);
    split(now.splits.ahead);
    split(now.splits.behind);
    if (pits)
        hash.add(race.stops()->laps);
    for (const lcd::RaceState::Standing& of : now.order) {
        if (!pits)
            break;
        hash.add(of.stops);
        hash.add(of.box ? of.box->done : -1.0);
        hash.add(of.box ? of.box->total : -1.0);
    }
    for (const lcd::RaceState::Standing& of : now.order) {
        hash.add(static_cast<double>(of.car));
        hash.add(of.lap);
        hash.add(of.gap);
        number(of.interval);
        yes(of.finished);
        yes(of.out);
        number(of.best);
        number(of.last);
        hash.add(of.s);
        yes(of.inPits);
    }
    for (const lcd::RaceResult& of : now.results) {
        hash.add(static_cast<double>(of.car));
        number(of.time);
        number(of.gap);
        hash.add(of.lapsDown);
        hash.add(of.laps);
        number(of.best);
        yes(of.out);
        hash.add(of.why ? static_cast<double>(*of.why) + 1.0 : 0.0);
        hash.add(static_cast<double>(of.grid) + 1.0);
    }
    if (!now.results.empty())
        yes(now.closed);
    if (now.qualified) {
        for (const lcd::RaceState::Qualifier& of : now.qualifiers) {
            hash.add(static_cast<double>(of.car));
            number(of.lap);
        }
        number(now.gridFor);
    }
    // In the order of the field
    std::vector<double> penalties(now.order.size());
    for (const lcd::RaceState::Standing& of : now.order)
        penalties[of.car] = of.penalty;
    for (std::size_t car = 0; car < penalties.size(); car++) {
        hash.add(penalties[car]);
        hash.add(race.caution(car));
    }
    for (const lcd::RaceCall& call : now.calls) {
        hash.add(static_cast<double>(call.kind));
        hash.add(call.at);
        hash.add(static_cast<double>(call.flag));
    }
    const auto car = [&hash](const auto& of) { hash.add(of ? static_cast<double>(of->car) : -1.0); };
    hash.add(static_cast<double>(now.yellow));
    car(now.blue);
    yes(now.blue && now.blue->warned);
    hash.add(now.safetyCar ? (now.safetyCar->ending ? 1.0 : 0.0) : -1.0);
    if (now.safetyCar)
        for (const double y : {now.safetyCar->spare, now.safetyCar->grace, now.safetyCar->speed})
            hash.add(y);
    car(now.owed);
    if (now.owed) {
        yes(now.owed->isDouble);
        hash.add(now.owed->left);
        hash.add(now.owed->share);
    }
    if (!starts)
        return;
    hash.add(now.formation ? static_cast<double>(now.formation->stage) : -1.0);
    hash.add(now.formation ? now.formation->pace : -1.0);
    hash.add(now.formation ? lcd::js::round(now.formation->toLine) : -1.0);
    hash.add(now.startPenalty);
    yes(now.jumped);
    yes(now.bigPenalty);
    number(now.reaction);
}

void race(const Json& r, const Circuit& circuit) {
    const lcd::Track& track = *circuit.track;
    lcd::DriverField field(track);
    std::vector<std::unique_ptr<lcd::DrivenCar>> cars;
    for (const Json& racer : r.at("racers")) {
        const lcd::CarData data = lcd::ownCar(racer.value("car", r.at("car").get<std::string>()));
        lcd::DrivenCar& car = *cars.emplace_back(
            std::make_unique<lcd::DrivenCar>(data, track, circuit.ground.get(), circuit.walls.get()));
        field.add(car, lcd::driverProfiles()[racer.at("driver").get<std::size_t>()], r.at("skill"));
    }
    std::optional<Player> player;
    std::unique_ptr<lcd::Weather> weather;
    const bool standing = !r.at("racers")[0].contains("at");
    std::optional<lcd::Race> raced;
    if (r.contains("raced"))
        raced.emplace(field, track);
    const Json start = raced ? r["raced"].value("start", Json::object()) : Json::object();
    lcd::CoolDown coolDown;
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
            else if (!raced)
                cars[i]->toGrid(i, true);
        }
        if (r.contains("player")) {
            player.emplace(r["player"], circuit, nullptr);
            if (!raced)
                player->car.feel(*weather);
            if (start.contains("clutch")) {
                player->car.automaticGearbox = false;
                player->car.automaticClutch = false;
                player->car.restsInNeutral = true;
            }
        }
        if (raced) {
            if (r["raced"].contains("ownFuel")) {
                lcd::ChassisSetup own;
                own[lcd::ChassisField::FuelDeltaKg] = r["raced"]["ownFuel"];
                player->car.setChassis(own);
            }
            raced->start(setupOf(r), r.at("seed").get<std::uint32_t>(), weather.get(),
                         player ? &player->car : nullptr, qualifiedOf(r));
            // In the web it feels it once it stands on the grid
            if (player)
                player->car.feel(*weather);
            continue;
        }
        field.start(r.at("seed").get<std::uint32_t>(), standing,
                    lcd::damageLevelNamed(r.value("damage", "reduced")), weather.get(),
                    player ? &player->car : nullptr);
    }
    const bool breaks = r.contains("player") && r["player"].value("breaks", false);
    // What it costs isn't looked at, so punctures don't matter
    lcd::CarDamage body([] { return 0.99; });
    body.level = lcd::damageLevelNamed(r.value("damage", "reduced"));
    if (breaks)
        field.playerDamage = &body;
    std::uint64_t walls = breaks ? player->car.wallImpacts() : 0;
    const bool fuel = raced && raced->setup().fuel;
    const double step = 1.0 / r.value("rate", 60.0);
    const std::size_t chunk = reference().at("chunk");
    const Json& hashes = r.at("hashes");
    const Json shoves = r.value("shoves", Json::array());
    std::size_t shoved = 0;
    const bool pits = hasPits(r.at("where"));
    const Json worn = raced ? r["raced"].value("worn", Json::array()) : Json::array();
    std::size_t wornSoFar = 0;
    using Frame = std::vector<std::optional<lcd::DriverField::Before>>;
    const Json back = r.value("back", Json::array());
    std::size_t wentBack = 0;
    std::vector<Frame> frames;
    const auto remember = [&] {
        Frame& was = frames.emplace_back();
        for (const auto& driver : field.drivers()) {
            auto& car = was.emplace_back();
            if (driver->removed())
                continue;
            lcd::ReplayCar seen = lcd::replayCarOf(1, driver->car());
            seen.pit = driver->inPits();
            car = {.place = lcd::placeOf(seen), .distance = driver->clock().distance()};
        }
        if (!player)
            return;
        lcd::ReplayCar seen = lcd::replayCarOf(lcd::ReplayCar::kPlayer, player->car);
        seen.lap = player->car.times().lap;
        seen.outLap = player->car.times().outLap;
        was.push_back(lcd::DriverField::Before{.place = lcd::placeOf(seen),
                                               .distance = field.playerClock().distance()});
    };
    bool again = raced && r["raced"].contains("again");
    Hash hash;
    for (std::size_t k = 0; static_cast<double>(k) * step < r.at("seconds").get<double>(); k++) {
        const double now = static_cast<double>(k) * step;
        if (again && r["raced"]["again"] <= now) {
            again = false;
            raced->start(setupOf(r), r.at("seed").get<std::uint32_t>(), weather.get(), nullptr);
        }
        for (; wentBack < back.size() && back[wentBack][0] <= now; wentBack++) {
            const auto by = static_cast<std::size_t>(std::lround(back[wentBack][1].get<double>() / step));
            const Frame was = frames.at(frames.size() - 1 - by);
            if (player) {
                player->car.goBackTo(was.back()->place);
                player->placed();
            }
            raced->goBack(static_cast<double>(by) * step, was);
            frames.resize(frames.size() - by);
        }
        for (; wornSoFar < worn.size() && worn[wornSoFar][0] <= now; wornSoFar++)
            for (lcd::VehicleWheel& wheel :
                 cars[worn[wornSoFar][1].get<std::size_t>()]->vehicle().state().wheels)
                wheel.wear.strips[1] += worn[wornSoFar][2].get<double>();
        for (; shoved < shoves.size() && shoves[shoved][0] <= now; shoved++) {
            const Json& by = shoves[shoved];
            const auto which = by[1].get<std::size_t>();
            if (which < cars.size() && field.drivers()[which]->removed())
                continue;
            lcd::DrivenCar& car = which < cars.size() ? *cars[which] : player->car;
            const lcd::TrackSample at = track.sampleAt(car.place().s);
            const double along = by[3];
            const double across = by[4];
            car.shove({.move = {},
                       .velocity = {at.tangent.x * along + at.binormal.x * across,
                                    at.tangent.z * along + at.binormal.z * across},
                       .turning = by[2]});
        }
        const bool out = raced && now >= r["raced"].value("out", 1e9);
        if (player) {
            player->take(now);
            const bool over = raced && raced->phase() == lcd::RaceState::Phase::Finished;
            coolDown.update(player->car, track, over, over && raced->playerIsOut(), step);
            player->drive(now, step, raced && raced->holdsPlayer(),
                          coolDown.active() ? std::optional(coolDown.input()) : std::nullopt,
                          raced ? &*raced : nullptr, start);
        }
        // The hour stands still until the start
        if (!raced || !raced->holdsPlayer()) {
            weather->advance(step);
        }
        // Its crew's part
        if (breaks) {
            if (player->car.wallImpacts() != std::exchange(walls, player->car.wallImpacts()) &&
                player->car.lastImpact()) {
                const lcd::WallImpact& hit = *player->car.lastImpact();
                if (const auto broke =
                        body.hit({.left = hit.place.x, .forward = hit.place.z, .speed = hit.speed}))
                    field.playerWall = broke->severity;
            }
        }
        if (raced)
            raced->drive(step, weather.get());
        else
            field.drive(step, weather.get());
        if (!back.empty())
            remember();
        if (out)
            raced->playerOut(lcd::OutReason::Damage);
        for (const auto& driver : field.drivers()) {
            if (driver->removed())
                continue;
            look(driver->car(), hash);
            if (fuel)
                hash.add(driver->car().fuel());
            const lcd::Autopilot& pilot = driver->car().autopilot();
            for (const double y : {static_cast<double>(driver->hands().mode()), driver->aside(), pilot.pace,
                                   std::min(999.0, pilot.cap), driver->clock().distance(),
                                   static_cast<double>(driver->clock().laps()), driver->damage().overall(),
                                   static_cast<double>(driver->car().compound())})
                hash.add(y);
            if (!pits)
                continue;
            const lcd::ComputerDriver::Stops& stops = driver->stops();
            for (const double y :
                 {stops.run ? static_cast<double>(stops.run->phase()) : -1.0, stops.run ? stops.run->laneM() : 0.0,
                  stops.wanted ? static_cast<double>(stops.wanted->compound) : -1.0, static_cast<double>(stops.made),
                  static_cast<double>(stops.planned.size())})
                hash.add(y);
        }
        if (player) {
            const lcd::DrivenCar& car = player->car;
            look(car, hash);
            if (fuel)
                hash.add(car.fuel());
            for (const double y : {car.autopilot().offset, field.playerClock().distance(),
                                   static_cast<double>(field.playerClock().laps())})
                hash.add(y);
            for (const lcd::CarDamage::Hit& hit : field.playerHits())
                for (const double y : {hit.left, hit.forward, hit.speed})
                    hash.add(y);
            if (car.autopilotDrives)
                hash.add(std::min(999.0, car.autopilot().cap));
        }
        if (raced && k % 15 == 0)
            look(*raced, hash, !start.empty(), pits);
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

bool within(const Json& r, const char* what, double now) {
    return r.contains(what) && std::ranges::any_of(r[what], [now](const Json& time) {
               return now >= time[0].get<double>() && now < time[1].get<double>();
           });
}

/// Another player in a room's race, as `room` in the tool moves them
class Guest {
public:
    Guest(const Json& how, int id, double lap, double speed)
        : how_(how), id_(id), s_(how.at("from")), driven_(s_ - lap), lateral_(how.at("wants")[0][1]),
          speed_(speed) {
        const std::string car = how.at("car");
        if (lcd::hasOwnCar(car)) {
            model_ = std::make_shared<const lcd::CarData>(lcd::ownCar(car));
            box_ = lcd::contactBoxOf(*model_, model_->compounds[model_->fitted[0]]);
            mass_ = model_->chassis.mass;
            yawInertia_ = model_->chassis.yawInertia;
        }
    }

    bool finished = false;

    void drive(double now, double step, const lcd::Track& track, double laps, const lcd::DriverField& field) {
        const double lap = track.length();
        const auto to = [](double y, double most) { return std::max(-most, std::min(most, y)); };
        Json wants;
        for (const Json& want : how_.at("wants"))
            if (want[0] <= now)
                wants = want;
        speed_ += to(wants[2].get<double>() - speed_, 8.0 * step);
        lateral_ += to(wants[1].get<double>() - lateral_, 1.5 * step);
        s_ = std::fmod(s_ + speed_ * step, lap);
        driven_ += speed_ * step;
        for (const Json& beside : how_.value("beside", Json::array())) {
            if (!(now >= beside[0] && now < beside[1]))
                continue;
            const lcd::CarPlace& at = field.drivers()[beside[2].get<std::size_t>()]->car().place();
            const double ahead = beside[3];
            driven_ += std::fmod(std::fmod(at.s + ahead - s_, lap) + 1.5 * lap, lap) - 0.5 * lap;
            s_ = std::fmod(at.s + ahead + lap, lap);
            lateral_ = at.lateral + beside[4].get<double>();
            speed_ = at.forwards;
            break;
        }
        finished = finished || driven_ >= laps * lap;
    }

    std::optional<lcd::OnlineCar> seen(double now, double step, const lcd::Track& track) {
        const double aside = (lateral_ - std::exchange(before_, lateral_).value_or(lateral_)) / step;
        if (within(how_, "away", now))
            return std::nullopt;
        const lcd::TrackSample at = track.sampleAt(s_);
        const lcd::GroundPoint velocity{at.tangent.x * speed_ + at.binormal.x * aside,
                                        at.tangent.z * speed_ + at.binormal.z * aside};
        const double yaw = speed_ > 1.0 ? lcd::js::atan2(velocity.x, velocity.z)
                                        : lcd::js::atan2(at.tangent.x, at.tangent.z);
        const lcd::Quaternion turn{0.0, lcd::js::sin(yaw / 2.0), 0.0, lcd::js::cos(yaw / 2.0)};
        const lcd::Vector3 place{at.position.x + at.binormal.x * lateral_, at.position.y,
                                 at.position.z + at.binormal.z * lateral_};
        const lcd::Track::Projection on = track.project(place.x, place.z, s_);
        lcd::OnlineCar out;
        out.seen = {
            .id = id_, .position = place, .orientation = turn, .speedKmh = speed_ * 3.6, .throttle = 0.5};
        out.body.at = {place.x, place.z};
        out.body.height = place.y;
        out.body.forward = lcd::noseOf(turn);
        out.body.velocity = velocity;
        out.body.mass = mass_;
        out.body.yawInertia = yawInertia_;
        out.body.box = box_;
        // The wake as the web's cars tell their speed
        out.wake = {on.s, on.lateral, speed_ * 3.6 / 3.6};
        out.safety.hazard = within(how_, "hazard", now);
        out.model = model_;
        out.race = {.distance = driven_, .finished = finished, .slot = how_.at("slot")};
        return out;
    }

private:
    const Json& how_;
    int id_;
    double s_;
    double driven_;
    double lateral_;
    double speed_;
    std::optional<double> before_;
    std::shared_ptr<const lcd::CarData> model_;
    // Of a car that nobody knows
    lcd::ContactBox box_;
    double mass_ = 778.0;
    double yawInertia_ = 1120.0;
};

/// A room's race with its host, computer's drivers and other players, as `room` in the tool
void room(const Json& r, const Circuit& circuit) {
    const lcd::Track& track = *circuit.track;
    const bool rolling = r.contains("rolls");
    const double starts = r.at("starts");
    Player host(r.at("player"), circuit, nullptr);
    lcd::DrivenCar& car = host.car;
    std::vector<std::unique_ptr<lcd::DrivenCar>> cars;
    lcd::DriverField field(track);
    lcd::RoomComputers::Start start{.seed = r.at("seed"),
                                    .standing = !rolling,
                                    .places = r.at("slots").get<std::vector<std::size_t>>(),
                                    .slot = r.at("slot"),
                                    .cars = r.at("grid"),
                                    .skill = r.at("skill"),
                                    .damage = lcd::damageLevelNamed(r.at("damage").get<std::string>()),
                                    .touch = r.at("collisions") != "off",
                                    .truce = r.at("collisions") == "ghost_lap1" ||
                                             r.at("collisions") == "protected",
                                    .laps = r.at("laps"),
                                    .minutes = r.value("minutes", 0),
                                    .stops = r.value("stops", 0)};
    for (std::size_t i = 0; i < start.places.size(); i++) {
        cars.push_back(std::make_unique<lcd::DrivenCar>(lcd::ownCar(r.at("car").get<std::string>()), track,
                                                        circuit.ground.get(), circuit.walls.get()));
        field.add(*cars.back(), lcd::driverProfiles()[i], start.skill);
    }
    lcd::Weather weather(track.length(),
                         lcd::Weather::Start{.kind = lcd::weatherOf(r.value("weather", "clear")).value(),
                                             .hour = lcd::hourOf("midday").value(),
                                             .pace = 1.0,
                                             .seed = 3.0});
    if (rolling)
        car.toRollingStart(start.slot, start.cars);
    else
        car.toGrid(start.slot, true);
    lcd::RoomComputers computers(field, track);
    computers.start(start, car, &weather);
    std::vector<Guest> guests;
    for (const Json& guest : r.at("guests"))
        guests.emplace_back(guest, static_cast<int>(guests.size()) + 10, track.length(),
                            rolling ? r["rolls"][0].get<double>() : 0.0);

    const double step = 1.0 / r.at("rate").get<double>();
    const std::size_t chunk = reference().at("chunk");
    const Json shoves = r.value("shoves", Json::array());
    const Json rams = r.value("rams", Json::array());
    std::size_t shoved = 0;
    std::size_t rammed = 0;
    Hash hash;
    for (std::size_t k = 0; static_cast<double>(k) * step < r.at("seconds").get<double>(); k++) {
        const double now = static_cast<double>(k) * step;
        const bool racing = now >= starts;
        const bool paused = within(r, "paused", now);
        for (; shoved < shoves.size() && shoves[shoved][0] <= now; shoved++) {
            const Json& by = shoves[shoved];
            lcd::DrivenCar& hit = *cars[by[1].get<std::size_t>()];
            const lcd::TrackSample at = track.sampleAt(hit.place().s);
            const double along = by[3];
            const double across = by[4];
            hit.shove({.move = {},
                       .velocity = {at.tangent.x * along + at.binormal.x * across,
                                    at.tangent.z * along + at.binormal.z * across},
                       .turning = by[2]});
        }
        for (; rammed < rams.size() && rams[rammed][0] <= now; rammed++) {
            const Json& by = rams[rammed];
            const lcd::CarPlace& at = cars[by[1].get<std::size_t>()]->place();
            car.toPlace(std::fmod(at.s - by[2].get<double>() + track.length(), track.length()),
                        at.forwards + by[4].get<double>(), at.lateral + by[3].get<double>(), false);
            host.placed();
        }
        host.take(now);
        car.vehicle().racing = racing && !field.playerClock().finishedAt();
        host.drive(now, step, !racing || paused, std::nullopt);
        std::vector<lcd::OnlineCar> others;
        bool flag = field.playerClock().finishedAt().has_value();
        for (Guest& guest : guests) {
            if (racing)
                guest.drive(now, step, track, start.laps, field);
            flag = flag || guest.finished;
            if (auto seen = guest.seen(now, step, track))
                others.push_back(std::move(*seen));
        }
        if (racing)
            weather.advance(step);
        lcd::RoomComputers::Now is{.racing = racing,
                                   .now = racing ? now - starts : 0.0,
                                   .flag = flag,
                                   .away = paused,
                                   .lets = paused || within(r, "lets", now)};
        if (rolling && racing && now < r["rolls"][1])
            is.rolls = r["rolls"][0];
        if (r.contains("endsAt") && now >= r["endsAt"][0])
            is.lastLap = r["endsAt"][1];
        computers.drive(step, is, others, 0.0, &weather);
        if (racing) {
            for (std::size_t i = 0; i < cars.size(); i++) {
                const lcd::ComputerDriver& driver = *field.drivers()[i];
                if (driver.removed())
                    continue;
                look(driver.car(), hash);
                const lcd::ComputerDriver::Stops& stops = driver.stops();
                for (const double y :
                     {static_cast<double>(driver.hands().mode()), driver.aside(),
                      std::min(999.0, driver.car().autopilot().cap), driver.clock().distance(),
                      static_cast<double>(driver.clock().laps()), driver.damage().overall(),
                      stops.run ? static_cast<double>(stops.run->phase()) : -1.0,
                      static_cast<double>(stops.made)})
                    hash.add(y);
            }
            look(car, hash);
            hash.add(field.playerClock().distance());
            hash.add(field.playerClock().laps());
            for (const lcd::CarDamage::Hit& hit : field.playerHits())
                for (const double y : {hit.left, hit.forward, hit.speed})
                    hash.add(y);
            for (std::size_t i = 0; i < cars.size(); i++)
                if (const auto its = computers.reading(i); !its.removed)
                    hash.add(its.lets ? 1.0 : 0.0);
        }
        if ((k + 1) % chunk == 0)
            REQUIRE_MESSAGE(hash.text() == r.at("hashes").at((k + 1) / chunk - 1).get<std::string>(),
                            "in the frames to ", now, " s");
    }
    CHECK(computers.touches() == r.at("touches"));
    for (std::size_t i = 0; i < cars.size(); i++) {
        const lcd::RoomComputers::Reading its = computers.reading(i);
        const Json& after = r.at("after")[i];
        CHECK((its.best ? Json(*its.best) : Json()) == after.at("best"));
        CHECK(its.out == after.at("retired"));
        CHECK(its.removed == after.at("removed"));
        const std::string peer = "bot_" + std::to_string(i + 1);
        const auto told =
            std::ranges::find(r.at("told"), Json(peer), [](const Json& it) { return it.at("peer"); });
        CHECK(its.finishedAt.has_value() == (told != r.at("told").end() && told->contains("time")));
        if (its.finishedAt) {
            CHECK(*its.finishedAt == told->at("time"));
            CHECK(its.finishLaps == told->at("laps"));
        }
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
        CHECK(level.caution == of[8].get<double>());
        CHECK(level.covering == of[9].get<double>());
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

TEST_CASE("computer drivers: a race's start in numbers, as the web's") {
    const Json& of = reference().at("makings").at("starts");
    lcd::Dice dice(77);
    const auto within = [&dice](double a, double b) { return a + (b - a) * dice(); };
    const char* const cars[] = {nullptr, "vw-scirocco-gtx", "nissan-r33-jgtc", "nissan-r32-jtcc"};
    REQUIRE(of.at("revs").size() == std::size(cars));
    for (std::size_t i = 0; i < std::size(cars); i++) {
        const auto measured = cars[i] == nullptr ? std::nullopt : lcd::ownCar(cars[i]).launchRevs;
        CHECK(measured.has_value() == (cars[i] != nullptr));
        const std::array<double, 2> revs = lcd::launchRevs(measured, 7777.0);
        CHECK(revs[0] == of["revs"][i][0].get<double>());
        CHECK(revs[1] == of["revs"][i][1].get<double>());
    }
    const std::optional<double> pits[] = {{}, 20.0, 30.0, 80.0, 120.0, 121.0};
    for (std::size_t i = 0; i < std::size(pits); i++)
        CHECK(lcd::formationLimit(pits[i]) == of.at("limits").at(i).get<double>());

    Hash stages;
    Hash gauges;
    for (int i = 0; i < 3000; i++) {
        const double toLine = within(-5, 120);
        const double speed = within(-2, 30);
        const double pace = within(0, 25);
        const auto before = static_cast<lcd::Formation::Stage>(within(0, 5));
        stages.add(static_cast<double>(lcd::formationStage(toLine, speed, pace, before)));
        const lcd::FormationGauge gauge = lcd::formationGauge(speed * 3.6, pace);
        gauges.add(static_cast<double>(gauge.zone));
        gauges.add(gauge.filled);
    }
    CHECK(stages.text() == of.at("stages").get<std::string>());
    CHECK(gauges.text() == of.at("gauges").get<std::string>());

    Hash watched;
    lcd::FormationWatch tooFast;
    lcd::ReactionWatch reaction;
    lcd::JumpWatch jumps;
    for (int start = 0; start < 400; start++) {
        tooFast.clear();
        reaction.clear();
        jumps.clear();
        double speed = within(50, 75);
        double throttle = within(0, 0.2);
        double clutch = within(0.4, 1);
        double s = within(0, 1000);
        const double lights = within(0.2, 2);
        const double green = within(2, 5);
        const bool byHand = dice() < 0.5;
        const double to = within(0.2, 3);
        std::size_t position = 3;
        for (double t = 0.0; t < 7.0; t += 0.05) {
            speed += within(-4, 4.2);
            if (dice() < 0.03)
                throttle = within(0, 1);
            if (dice() < 0.03)
                clutch = within(0, 1);
            const double moves = t > to && dice() < 0.4 ? within(0, 0.5) : 0.0;
            s = std::fmod(s + moves, 1000.0);
            if (dice() < 0.005)
                position--;
            tooFast.watch(0.05, t < green ? std::optional(60.0 / 3.6) : std::nullopt, speed);
            reaction.watch(0.05, t < lights, byHand, {throttle, clutch});
            if (t < green)
                jumps.watch(s, 1000.0, position);
            for (const double y :
                 {tooFast.penalty(), reaction.time().value_or(-1.0), t < green ? 0.0 : jumps.penalty(),
                  jumps.jumped() ? 1.0 : 0.0, jumps.big() ? 1.0 : 0.0})
                watched.add(y);
        }
    }
    CHECK(watched.text() == of.at("watched").get<std::string>());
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

TEST_CASE("computer drivers: a race's flaps open for who is close, from the leader's third lap, and not in "
          "the wet") {
    const Circuit circuit = circuitOf("pad");
    const lcd::Track& track = *circuit.track;
    std::vector<std::unique_ptr<lcd::DrivenCar>> cars;
    constexpr std::size_t kCars = 7;
    for (std::size_t i = 0; i < kCars; i++)
        cars.push_back(std::make_unique<lcd::DrivenCar>(lcd::ownCar("lc25"), track, circuit.ground.get(),
                                                        circuit.walls.get()));
    lcd::DriverField field(track);
    // Many of them, so that some are close
    for (std::size_t i = 0; i + 1 < kCars; i++)
        field.add(*cars[i], lcd::driverProfiles()[i], 95.0);
    lcd::Weather dry(track.length(), lcd::Weather::Start{});
    lcd::Weather::Told rained = dry.told();
    rained.water = 2.0;
    lcd::Weather wet(track.length(), rained);
    lcd::Race race(field, track);
    lcd::RaceSetup setup;
    setup.laps = 40;
    setup.fuel = false;
    race.start(setup, 4, &dry, cars.back().get());
    cars.back()->autopilotDrives = true;
    cars.back()->autopilot().pace = 1.0;
    const auto distance = [&](std::size_t car) {
        return (car + 1 < kCars ? field.drivers()[car]->clock() : field.playerClock()).distance();
    };
    const auto leaderLaps = [&] {
        double lead = 0.0;
        for (std::size_t i = 0; i < kCars; i++)
            lead = std::max(lead, distance(i));
        return std::floor(lead / track.length());
    };
    std::vector<lcd::RaceCall::Note> notes;
    int opened = 0;
    std::array<std::uint64_t, kCars> earned{};
    int tooSoon = 0;
    int tooFar = 0;
    int inTheWet = 0;
    int wronglyBarred = 0;
    double rainsFrom = 0.0;
    double driesFrom = 0.0;
    double freeFrom = 0.0;
    for (int step = 0; step < 500 * 420 && freeFrom == 0.0; step++) {
        // Rain for a lap, once somebody has used them
        if (rainsFrom == 0.0 && opened > 0)
            rainsFrom = leaderLaps() + 1.0;
        const bool rains = rainsFrom > 0.0 && leaderLaps() >= rainsFrom && leaderLaps() < rainsFrom + 1.0;
        if (rainsFrom > 0.0 && driesFrom == 0.0 && leaderLaps() >= rainsFrom + 1.0)
            driesFrom = leaderLaps();
        if (!race.holdsPlayer())
            cars.back()->drive(0.002, {});
        race.drive(0.002, rains ? &wet : &dry);
        for (const lcd::RaceCall& call : field.calls())
            if (call.note != lcd::RaceCall::Note::None) {
                notes.push_back(call.note);
                if (call.note == lcd::RaceCall::Note::FlapsFree)
                    freeFrom = leaderLaps();
            }
        const bool locked = driesFrom > 0.0 && freeFrom == 0.0;
        const bool calm = field.yellows().zones().empty() && !field.safetyCar().isOut();
        for (std::size_t i = 0; i < kCars; i++) {
            if (cars[i]->vehicle().flapRules.barred != (rains || locked) && (calm || rains || locked))
                wronglyBarred++;
            const lcd::Flaps& flaps = cars[i]->vehicle().state().flaps;
            if (flaps.opening && leaderLaps() < 2.0)
                tooSoon++;
            if ((rains || locked) && flaps.available)
                inTheWet++;
            if (flaps.earned & ~earned[i]) {
                double apart = track.length();
                for (std::size_t other = 0; other < kCars; other++)
                    if (const double d =
                            std::fmod(distance(other) - distance(i) + 50.0 * track.length(), track.length());
                        other != i && d > 0.0)
                        apart = std::min(apart, d);
                // By how fast it is now: about the second, never far from it
                if (apart > 1.6 * std::max(5.0, cars[i]->place().forwards))
                    tooFar++;
                opened++;
            }
            earned[i] = flaps.earned;
        }
    }
    CAPTURE(leaderLaps());
    CHECK(tooSoon == 0);
    CHECK(tooFar == 0);
    // The step in which the rain begins still had the last one's word
    CHECK(inTheWet <= static_cast<int>(kCars));
    CHECK(opened > 0);
    using Note = lcd::RaceCall::Note;
    CHECK(notes == std::vector{Note::FlapsShut, Note::FlapsSoon, Note::FlapsFree});
    CHECK(freeFrom == driesFrom + 2.0);
    // The same at each change of the weather
    CHECK(wronglyBarred <= 3 * static_cast<int>(kCars));

    // The gaps are times at the same place
    for (std::size_t i = 0; i < kCars; i++)
        CHECK(field.splits().timeAt(i, 1000.0));

    // The next race begins without the last one's rain
    for (int step = 0; step < 10; step++)
        race.drive(0.002, &wet);
    CHECK(cars[0]->vehicle().flapRules.barred);
    race.start(setup, 5, &dry, cars.back().get());
    for (int step = 0; step < 500 * 12; step++)
        race.drive(0.002, &dry);
    CHECK(!race.holdsPlayer());
    CHECK_FALSE(cars[0]->vehicle().flapRules.barred);
    CHECK_FALSE(cars.back()->vehicle().flapRules.barred);
}

TEST_CASE("computer drivers: each start of a race begins the weather and the road's rubber again") {
    const Circuit circuit = circuitOf("pad");
    lcd::DriverField field(*circuit.track);
    lcd::DrivenCar car(lcd::ownCar("nissan-r33-jgtc"), *circuit.track, nullptr, nullptr);
    field.add(car, lcd::driverProfiles()[0]);
    lcd::Weather weather(circuit.track->length(), {.kind = lcd::WeatherKind::HeavyRain, .pace = 60.0});
    const double hour = weather.hour();
    const double rubber = weather.rubber.onLine();
    weather.advance(300.0);
    REQUIRE(weather.hour() != hour);
    REQUIRE(weather.rubber.onLine() != rubber);
    lcd::Race race(field, *circuit.track);
    race.start({.laps = 2}, 1, &weather);
    CHECK(weather.hour() == hour);
    CHECK(weather.rubber.onLine() == rubber);
}

TEST_CASE("computer drivers: a race's fuel, measured on rails as in the web") {
    const Json& of = reference().at("fuel");
    for (const Json& lap : of.at("laps")) {
        CAPTURE(lap.at("car").get<std::string>());
        CAPTURE(lap.at("where").get<std::string>());
        const Circuit circuit = circuitOf(lap.at("where"));
        const lcd::CarData car = lcd::ownCar(lap.at("car").get<std::string>());
        const auto made =
            lcd::driveFuelLap(car, *circuit.track, circuit.ground.get(), circuit.walls.get());
        REQUIRE(made.has_value());
        CHECK(made->burnt == lap["lap"]["kgPerLap"].get<double>());
        CHECK(made->seconds == lap["lap"]["lapS"].get<double>());
        CHECK(car.garage.mostFuel == lap["lap"]["tankKg"].get<double>());
    }
    for (const Json& of2 : of.at("counts"))
        CHECK(lcd::fuelLaps(of2[0], of2[1].is_null() ? std::nullopt : std::optional(of2[1].get<double>()),
                            {.burnt = 1.0, .seconds = of2[2]}) == of2[3].get<double>());
    for (const Json& lead : of.at("leads"))
        CHECK(lcd::shareToLine(lead[0], lead[1]) == lead[2].get<double>());
    const lcd::FuelLap lap{.burnt = of["lap"]["kgPerLap"], .seconds = of["lap"]["lapS"]};
    for (const Json& need : of.at("needs"))
        CHECK(lcd::fuelNeeded(lap, need[0], need[1]) == need[2].get<double>());
    const lcd::GarageData garage = lcd::ownCar("vw-scirocco-gtx").garage;
    for (const Json& load : of.at("loads")) {
        CAPTURE(load.dump());
        const double change = load[2].is_null() ? std::nan("") : load[2].get<double>();
        const lcd::FuelLoad in = lcd::fuelLoad({.needed = load[0], .ownChange = load[1] == 1}, garage, change);
        CHECK(in.mass == load[3].get<double>());
        CHECK(in.spared == (load[4] == 1));
    }
}

TEST_CASE("computer drivers: a race's fuel stays as it is when the setup changes, until the next start") {
    const Circuit circuit = circuitOf(reference().at("fuel").at("laps")[0].at("where"));
    lcd::DrivenCar car(lcd::ownCar("vw-scirocco-gtx"), *circuit.track);
    const double usual = car.fuel();
    car.setRaceFuel({.needed = 7.5});
    const double raced = car.fuel();
    CHECK(raced != usual);
    lcd::ChassisSetup more = car.chassis();
    more[lcd::ChassisField::FuelDeltaKg] += 5.0;
    car.setChassis(more);
    CHECK(car.fuel() == raced);
    car.toGrid();
    CHECK(car.fuel() > raced);
    CHECK(car.fuel() != usual);
}

TEST_CASE("computer drivers: a field races as in the web") {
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

TEST_CASE("computer drivers: in a room's race, on its host's computer, as in the web") {
    std::map<std::string, Circuit> circuits;
    int rooms = 0;
    for (const Json& r : reference().at("rooms")) {
        const std::string where = r.at("where");
        SUBCASE(r.at("name").get<std::string>().c_str()) {
            if (!circuits.contains(where))
                circuits.emplace(where, circuitOf(where));
            room(r, circuits.at(where));
        }
        rooms++;
    }
    CHECK(rooms > 10);
}

namespace {

/// A room's race on the Test Pad, with a host who stands on the grid
struct SmallRoom {
    explicit SmallRoom(lcd::RoomComputers::Start how) {
        host.toGrid(how.slot, true);
        for (std::size_t i = 0; i < how.places.size(); i++) {
            cars.push_back(std::make_unique<lcd::DrivenCar>(lcd::ownCar("nissan-r33-jgtc"), *circuit().track,
                                                            circuit().ground.get(), circuit().walls.get()));
            field.add(*cars.back(), lcd::driverProfiles()[i], how.skill);
        }
        computers.start(how, host, nullptr);
    }
    static const Circuit& circuit() {
        static const Circuit made = circuitOf("pits");
        return made;
    }
    void drive(double seconds, std::span<const lcd::OnlineCar> others = {}, double since = 0.0,
               lcd::Weather* weather = nullptr) {
        for (int k = 0; k < static_cast<int>(seconds * 60.0 + 0.5); k++) {
            now += 1.0 / 60.0;
            computers.drive(1.0 / 60.0, {.racing = true, .now = now, .flag = flag, .lastLap = lastLap},
                            others, since, weather);
            for (const lcd::Incident& it : computers.incidents())
                touched += it.kind == lcd::Incident::Kind::Contact && it.car < 2 && it.other < 2;
        }
    }

    lcd::DrivenCar host{lcd::ownCar("nissan-r33-jgtc"), *circuit().track, circuit().ground.get(),
                        circuit().walls.get()};
    std::vector<std::unique_ptr<lcd::DrivenCar>> cars;
    lcd::DriverField field{*circuit().track};
    lcd::RoomComputers computers{field, *circuit().track};
    double now = 0.0;
    int touched = 0;
    std::optional<int> lastLap;
    bool flag = false;
};

/// Another player's car, just like theirs
lcd::OnlineCar guestAt(double s, double lateral, double speed, double distance) {
    const lcd::Track& track = *SmallRoom::circuit().track;
    static const auto model = std::make_shared<const lcd::CarData>(lcd::ownCar("nissan-r33-jgtc"));
    const lcd::TrackSample at = track.sampleAt(s);
    lcd::OnlineCar out;
    const double yaw = lcd::js::atan2(at.tangent.x, at.tangent.z);
    out.seen = {.id = 10,
                .position = {at.position.x + at.binormal.x * lateral, at.position.y,
                             at.position.z + at.binormal.z * lateral},
                .orientation = {0.0, lcd::js::sin(yaw / 2.0), 0.0, lcd::js::cos(yaw / 2.0)},
                .speedKmh = speed * 3.6};
    out.body.at = {out.seen.position.x, out.seen.position.z};
    out.body.height = at.position.y;
    out.body.forward = lcd::noseOf(out.seen.orientation);
    out.body.velocity = {at.tangent.x * speed, at.tangent.z * speed};
    out.body.mass = model->chassis.mass;
    out.body.yawInertia = model->chassis.yawInertia;
    out.body.box = lcd::contactBoxOf(*model, model->compounds[model->fitted[0]]);
    out.wake = {s, lateral, speed};
    out.model = model;
    out.race = {.distance = distance, .finished = false, .slot = 3};
    return out;
}

} // namespace

TEST_CASE("computer drivers: a small room: they touch each other as its rules have it") {
    const auto touches = [](bool touch, bool truce) {
        SmallRoom room({.seed = 3, .places = {1, 2}, .cars = 3, .touch = touch, .truce = truce, .laps = 3});
        room.drive(1.0);
        // One right behind the other, and quicker
        room.cars[1]->toPlace(400.0, 20.0, 0.0);
        room.cars[0]->toPlace(393.5, 45.0, 0.0);
        room.drive(1.0);
        return room.touched;
    };
    CHECK(touches(true, false) > 0);
    CHECK(touches(false, false) == 0);
    CHECK(touches(true, true) == 0);
}

TEST_CASE("computer drivers: a small room: the other players' cars are where they have got to by now") {
    std::array<lcd::CarPlace, 2> after;
    std::array<std::size_t, 2> touches{};
    for (const std::size_t late : {0u, 1u}) {
        SmallRoom room({.seed = 3, .places = {1}, .cars = 3, .laps = 3});
        room.drive(4.0);
        const lcd::CarPlace& it = room.cars[0]->place();
        // Rammed by it from behind, on the straight; as it is told now, or was told a while ago
        lcd::OnlineCar guest = guestAt(it.s - 4.0, it.lateral + 0.3, it.forwards + 6.0,
                                       room.computers.reading(0).distance - 4.0);
        const double since = late == 1 ? 0.2 : 0.0;
        guest.body.at.x -= guest.body.velocity.x * since;
        guest.body.at.z -= guest.body.velocity.z * since;
        guest.wake.s -= guest.wake.speed * since;
        room.drive(0.1, std::span(&guest, 1), since);
        after[late] = room.cars[0]->place();
        touches[late] = room.computers.touches();
    }
    CHECK(touches[0] > 0);
    CHECK(touches[1] == touches[0]);
    CHECK(after[1].forwards == doctest::Approx(after[0].forwards).epsilon(1e-6));
    CHECK(after[1].lateral == doctest::Approx(after[0].lateral).epsilon(1e-6));

    // Its race is over: it is let through
    SmallRoom room({.seed = 3, .places = {1}, .cars = 3, .laps = 3});
    room.drive(4.0);
    const lcd::CarPlace& it = room.cars[0]->place();
    lcd::OnlineCar guest = guestAt(it.s - 4.0, it.lateral + 0.3, it.forwards + 6.0, 6000.0);
    guest.race->finished = true;
    room.drive(0.1, std::span(&guest, 1));
    CHECK(room.computers.touches() == 0);
}

TEST_CASE("computer drivers: a small room: their crews know everybody's place") {
    SmallRoom room({.seed = 3, .places = {2, 1}, .cars = 4, .laps = 3});
    lcd::Weather weather(SmallRoom::circuit().track->length(), lcd::Weather::Start{});
    std::vector<lcd::OnlineCar> guests{guestAt(900.0, 0.0, 20.0, 900.0)};
    // More than there are places for
    for (int i = 1; i < 6; i++) {
        guests.push_back(guestAt(900.0 + 40.0 * i, 0.0, 20.0, 900.0 + 40.0 * i));
        guests.back().seen.id = 10 + i;
    }
    room.drive(20.0, std::span(guests).first(1), 0.0, &weather);
    // The guest is far ahead; the host stands on the grid's first place, with one of them held up behind it
    const std::vector<std::size_t> now(room.field.order.begin(), room.field.order.end());
    REQUIRE(now.size() == 4);
    CHECK(now[0] == 3);
    CHECK(now[1] == 1);
    CHECK(now[2] == 2);
    CHECK(now[3] == 0);
    room.drive(20.0, guests, 0.0, &weather);
    CHECK(room.field.order.size() == 7);
}

TEST_CASE("computer drivers: a small room: another race before leaves nothing behind") {
    const lcd::RoomComputers::Start second{.seed = 3, .places = {1, 2}, .cars = 4, .skill = 70.0, .laps = 3};
    std::array<lcd::CarPlace, 2> after;
    std::array<double, 2> distance{};
    for (const std::size_t other : {0u, 1u}) {
        lcd::RoomComputers::Start first = second;
        if (other == 1) {
            first.seed = 8;
            first.standing = false;
            first.skill = 5.0;
            first.touch = false;
            first.truce = true;
            first.minutes = 5;
            first.stops = 2;
        }
        SmallRoom room(first);
        lcd::OnlineCar guest = guestAt(30.0, 0.0, 10.0, 30.0);
        if (other == 1)
            room.drive(0.1, std::span(&guest, 1));
        room.computers.start(second, room.host, nullptr);
        room.now = 0.0;
        CHECK(room.computers.touches() == 0);
        CHECK(room.computers.incidents().empty());
        CHECK_FALSE(room.computers.reading(0).lets);
        room.drive(8.0);
        after[other] = room.cars[0]->place();
        distance[other] = room.computers.reading(1).distance;
        CHECK_FALSE(room.computers.reading(0).lapsAtTimeUp);
    }
    CHECK(after[1].s == doctest::Approx(after[0].s).epsilon(1e-3));
    CHECK(distance[1] == doctest::Approx(distance[0]).epsilon(1e-3));
}

TEST_CASE("computer drivers: a small room: the race ends as its host says") {
    const auto laps = [](const std::function<void(SmallRoom&)>& ends) {
        SmallRoom room({.seed = 3, .places = {1}, .cars = 2, .laps = 5, .minutes = 1});
        room.drive(3.0);
        ends(room);
        for (int i = 0; i < 150 && !room.computers.reading(0).finishedAt; i++)
            room.drive(1.0);
        const lcd::RoomComputers::Reading it = room.computers.reading(0);
        REQUIRE(it.finishedAt);
        CHECK(it.lapsAtTimeUp.has_value() == (room.now >= 60.0));
        return it.finishLaps;
    };
    CHECK(laps([](SmallRoom& room) { room.lastLap = 2; }) == 2);
    CHECK(laps([](SmallRoom& room) { room.flag = true; }) == 1);
}

TEST_CASE("computer drivers: what they make of the cars around") {
    // Each rule on numbers by chance, in the same order as in the tool. (Braces go from left to right)
    lcd::Dice dice;
    const auto some = [&dice](double from, double to) { return from + (to - from) * dice(); };
    const auto side = [&dice] { return std::floor(dice() * 3.0) - 1.0; };
    const auto corner = [&dice] {
        return dice() < 0.2 ? std::numeric_limits<double>::infinity() : 300.0 * dice();
    };
    Hash hash;
    const auto says = [&hash](bool yes) { hash.add(yes ? 1.0 : 0.0); };
    const std::map<std::string, std::function<void()>, std::less<>> rules{
        {"alongside",
         [&] {
             const bool before = dice() < 0.5;
             const double ahead = some(-7, 7);
             says(lcd::alongside(before, ahead, some(-5, 5)));
         }},
        {"ownsCorner",
         [&] {
             const std::array<double, 4> x{some(-6, 6), some(-4, 4), some(-4, 4), side()};
             says(lcd::ownsCorner(x[0], x[1], x[2], x[3]));
         }},
        {"brakingDistance",
         [&] {
             const std::array<double, 3> x{some(5, 80), some(5, 80), some(0, 20)};
             hash.add(lcd::brakingDistance(x[0], x[1], x[2]));
         }},
        {"canPass",
         [&] {
             says(lcd::canPass({.gap = some(-2, 25),
                                .closing = some(-1, 12),
                                .speed = some(0, 70),
                                .corner = corner(),
                                .braking = some(0, 150),
                                .gained = some(-5, 25),
                                .share = some(0.1, 0.9)}));
         }},
        {"crawls",
         [&] {
             const double speed = some(0, 30);
             says(lcd::crawls(speed, some(0, 80)));
         }},
        {"blockedHalf", [&] { hash.add(lcd::blockedHalf(some(-3.2, 3.2))); }},
        {"wayPast",
         [&] {
             std::vector<lcd::Blocked> cars(static_cast<std::size_t>(dice() * 5.0));
             for (lcd::Blocked& car : cars)
                 car = {some(-8, 8), some(0.9, 2.9)};
             const double half = some(2.5, 8);
             const auto way = lcd::wayPast(cars, half, some(-5, 5));
             hash.add(way ? way->lateral : -99.0);
             if (way)
                 hash.add(way->width);
         }},
        {"travelled",
         [&] {
             const std::array<double, 3> x{some(-2, 60), some(-25, 10), some(0, 2)};
             hash.add(lcd::travelled(x[0], x[1], x[2]));
         }},
        {"attackSide",
         [&] {
             hash.add(lcd::attackSide({.roomLeft = some(0, 8),
                                       .roomRight = some(0, 8),
                                       .spacing = some(2.3, 3),
                                       .inside = side(),
                                       .corner = corner(),
                                       .braking = some(0, 150),
                                       .offset = some(-2, 2)}));
         }},
        {"coverAt",
         [&] {
             hash.add(lcd::coverAt({.line = some(-4, 4),
                                    .mine = some(-4, 4),
                                    .attacker = some(-5, 5),
                                    .halfRoad = some(0.6, 8),
                                    .inside = side(),
                                    .strength = some(-0.1, 1.2),
                                    .inStartLane = dice() < 0.3}));
         }},
        {"canStillCover",
         [&] {
             const double gap = some(0, 25);
             says(lcd::canStillCover(gap, some(-3, 20)));
         }},
        {"pressureFrom",
         [&] {
             const double gap = some(-1, 26);
             hash.add(lcd::pressureFrom(gap, some(-4, 8)));
         }},
        {"slipUnder",
         [&] {
             const double seconds = some(0, 60);
             const double now = some(0, 100);
             lcd::UnderPressure of{.pressure = some(0, 1), .steadiness = some(0, 1.1), .skill = some(0, 100)};
             of.inCorner = dice() < 0.5;
             of.cornerNear = dice() < 0.6;
             of.braking = dice() < 0.6;
             of.leavingCorner = dice() < 0.6;
             of.speed = some(10, 60);
             of.inside = side();
             const auto slip = lcd::slipUnder(of, seconds, now, dice);
             hash.add(slip ? static_cast<double>(slip->kind) : -1.0);
             if (!slip)
                 return;
             for (const double y : {slip->seconds, slip->severity, slip->inside})
                 hash.add(y);
             for (const double part : {-0.1, 0.2, 0.5, 0.9, 1.2}) {
                 const auto then = slip->at(slip->from + part * slip->seconds);
                 hash.add(then ? then->pace : -1.0);
                 if (then)
                     hash.add(then->right);
             }
         }},
        {"tightness",
         [&] {
             const std::array<double, 3> x{some(2, 8), some(0, 0.05), some(5, 50)};
             hash.add(lcd::tightness(x[0], x[1], x[2]));
         }},
        {"startsCutBack",
         [&] {
             says(lcd::startsCutBack({.inside = side(),
                                      .corner = some(5, 200),
                                      .braking = some(0, 80),
                                      .cornerSpeed = some(20, 50),
                                      .insideRoom = some(0, 4),
                                      .outsideRoom = some(2, 8),
                                      .spacing = some(2.3, 3),
                                      .gap = some(3, 25),
                                      .skill = some(40, 100),
                                      .liking = some(0.4, 1.2)}));
         }},
        {"cutBack",
         [&] {
             const lcd::CutBack to = lcd::cutBack({.wide = dice() < 0.7,
                                                   .inside = side(),
                                                   .halfRoad = some(0.8, 8),
                                                   .ahead = some(-5, 5),
                                                   .gap = some(0, 20),
                                                   .spacing = some(2.3, 3),
                                                   .inCorner = dice() < 0.3,
                                                   .corner = corner()});
             says(to.wide);
             hash.add(to.lateral);
             hash.add(to.pace);
         }},
        {"followingSpeed",
         [&] {
             const double speed = some(-3, 80);
             const double gaining = some(-2.5, 1) * 9.81;
             const double gap = some(-3, 80);
             lcd::FollowBrakes brakes{.dry = some(8, 34)};
             brakes.now = dice() < 0.5 ? brakes.dry : brakes.dry * some(0.2, 1);
             brakes.lostToTow = dice() < 0.5 ? 0.0 : some(-1, 6);
             hash.add(lcd::followingSpeed(speed, gaining, gap, brakes));
         }},
        {"giveWay",
         [&] {
             const lcd::GiveWay to = lcd::giveWay({.line = some(-4, 4),
                                                   .halfRoad = some(0.6, 8),
                                                   .inside = side(),
                                                   .mine = some(-4, 4),
                                                   .lateral = some(-4, 4),
                                                   .gap = some(5, 100),
                                                   .speed = some(5, 70)});
             for (const double y : {to.lateral, to.pace, std::min(999.0, to.cap)})
                 hash.add(y);
         }},
    };
    const Json& expected = reference().at("makings").at("rules");
    REQUIRE(expected.size() == rules.size());
    std::uint32_t seed = 100;
    for (const Json& rule : expected) {
        const auto name = rule[0].get<std::string>();
        INFO(name);
        dice = lcd::Dice(seed++);
        hash = {};
        const std::function<void()>& ask = rules.at(name);
        for (std::size_t k = 1; k <= 1000 * rule[1].size(); k++) {
            ask();
            if (k % 1000 == 0 && hash.text() != rule[1][k / 1000 - 1].get<std::string>()) {
                FAIL_CHECK("in the calls to ", k);
                break;
            }
        }
    }

    lcd::IncidentHeat heat;
    for (const Json& step : reference().at("makings").at("calming")) {
        heat.note(step[0]);
        heat.cool(step[1]);
        CHECK(heat.caution() == step[2].get<double>());
    }
}

TEST_CASE("computer drivers: the laps that a race over a time is taken to have, and the stops it asks for") {
    std::map<std::string, Circuit> circuits;
    const Json& all = reference().at("stops");
    REQUIRE(all.size() == 192);
    for (const Json& of : all) {
        CAPTURE(of.dump());
        const std::string where = of[1];
        if (!circuits.contains(where))
            circuits.emplace(where, circuitOf(where));
        const Circuit& circuit = circuits.at(where);
        lcd::DrivenCar car(lcd::ownCar(of[0].get<std::string>()), *circuit.track, circuit.ground.get(),
                           circuit.walls.get());
        lcd::DriverField field(*circuit.track);
        field.add(car, lcd::driverProfiles()[0], 90.0);
        lcd::Race race(field, *circuit.track);
        lcd::RaceSetup setup;
        setup.length = lcd::RaceSetup::Length::Time;
        setup.minutes = of[2];
        setup.stops = of[3];
        race.start(setup, 1);
        REQUIRE(race.stops());
        CHECK(race.stops()->expected == of[4].get<int>());
        CHECK(race.stops()->laps == of[4].get<int>());
        CHECK(race.stops()->required == of[5].get<int>());
    }
}

TEST_CASE("computer drivers: at the flag the player's missing stops cost it time, once") {
    const Circuit circuit = circuitOf("pits");
    lcd::DrivenCar car(lcd::ownCar("vw-scirocco-gtx"), *circuit.track);
    lcd::DrivenCar other(lcd::ownCar("vw-scirocco-gtx"), *circuit.track);
    lcd::DriverField field(*circuit.track);
    field.add(other, lcd::driverProfiles()[0], 50.0);
    lcd::Race race(field, *circuit.track);
    const auto penalty = [&](int asked, int made, const lcd::CompoundsUsed& used) {
        lcd::RaceSetup setup;
        setup.laps = 3;
        setup.stops = asked;
        setup.twoCompounds = true;
        race.start(setup, 3, nullptr, &car);
        CHECK(race.stops()->required == std::min(asked, 1));
        constexpr double kFrame = 1.0 / 60.0;
        for (int k = 0; k < 60 * 400 && race.phase() != lcd::RaceState::Phase::Finished; k++) {
            car.autopilotDrives = true;
            if (!race.holdsPlayer())
                car.drive(kFrame, {});
            race.drive(kFrame);
            // Not yet
            if (race.phase() != lcd::RaceState::Phase::Finished)
                race.judgeStops(made, used);
        }
        REQUIRE(race.phase() == lcd::RaceState::Phase::Finished);
        const auto mine = [&race] {
            const lcd::RaceState now = race.state();
            return std::ranges::find(now.order, true, &lcd::RaceState::Standing::player)->penalty;
        };
        const double before = mine();
        race.judgeStops(made, used);
        race.judgeStops(made, used);
        return mine() - before;
    };
    lcd::CompoundsUsed one;
    one.start(lcd::CompoundSlot::Soft);
    lcd::CompoundsUsed two = one;
    two.add(lcd::CompoundSlot::Hard);
    CHECK(penalty(2, 0, two) == 30.0);
    CHECK(penalty(1, 1, one) == 30.0);
    CHECK(penalty(1, 1, two) == 0.0);
    CHECK(penalty(0, 0, one) == 0.0);
}
