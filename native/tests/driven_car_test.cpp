#include "content/car_file.hpp"
#include "content/circuit_ground.hpp"
#include "content/circuit_walls.hpp"
#include "content/model.hpp"
#include "content/pit_road.hpp"
#include "content/track_file.hpp"
#include "core/jsmath.hpp"
#include "input/telemetry_out.hpp"
#include "sim/corner_learning.hpp"
#include "sim/day_clock.hpp"
#include "sim/drive_force.hpp"
#include "sim/drive_state.hpp"
#include "sim/driven_car.hpp"
#include "sim/ground.hpp"
#include "sim/lap_ring.hpp"
#include "sim/own_line.hpp"
#include "sim/speed_plan.hpp"
#include "vehicle_fields.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <functional>
#include <limits>
#include <map>
#include <numbers>
#include <optional>
#include <string>
#include <utility>
#include <vector>

// Cars with their drivers on whole circuits, next to the web version's

namespace {

const std::filesystem::path kRepository = LCD_REPOSITORY;
constexpr double kNothing = std::numeric_limits<double>::quiet_NaN();

using Json = nlohmann::json;

/// `LCD_DRIVEN_CAR_REFERENCE`: one's own car's drives instead (`CAR=` in the tool)
const Json& reference() {
    static const Json all = [] {
        const char* other = std::getenv("LCD_DRIVEN_CAR_REFERENCE");
        std::ifstream in(other != nullptr ? std::filesystem::path(other) : kRepository / "native/tests/driven_car_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

/// Its rev lights, which are also the force's shift cue, where the web version leaves them: at those of the
/// car it is made on
lcd::CarData withLightsOf(const std::string& id, lcd::CarData car) {
    car.revLights = lcd::ownCar(id).revLights;
    return car;
}

const lcd::CarData& carOf(const std::string& name) {
    if (name == "own") {
        static const lcd::CarData own = withLightsOf(
            reference().at("ownBase").get<std::string>(), lcd::carOfModel(reference().at("ownModel").get<std::string>()).value());
        return own;
    }
    static const std::map<std::string, lcd::CarData> cars{
        {"vw-scirocco-gtx", lcd::ownCar("vw-scirocco-gtx")},
        {"nissan-r33-jgtc", lcd::ownCar("nissan-r33-jgtc")},
        {"nissan-r32-jtcc", lcd::ownCar("nissan-r32-jtcc")},
        {"amg-gt3", lcd::ownCar("amg-gt3")},
        {"lc-gt3", lcd::ownCar("lc-gt3")},
        {"lc-lmdh", lcd::ownCar("lc-lmdh")},
        {"lc25", lcd::ownCar("lc25")},
        {"lc26", lcd::ownCar("lc26")},
        {"odd", lcd::wholeCar(reference().at("cars").at("odd").dump())},
        {"bonneville",
         withLightsOf("vw-scirocco-gtx",
                      lcd::carOfModel(kRepository / "test-content/cars/pontiac-bonneville-1958/cars"
                                                    "/bonneville-58/bonneville-58.glb")
                          .value())}};
    return cars.at(name);
}

/// The made-up circuits with pit lanes of tools/pit-road-reference.ts
const Json& pitCircuits() {
    static const Json made = [] {
        std::ifstream in(kRepository / "native/tests/pit_road_reference.json");
        REQUIRE(in.is_open());
        return Json::parse(in).at("circuits");
    }();
    return made;
}

/// With what a drive or a way round changes about it
lcd::Track trackOf(const Json& of) {
    const std::filesystem::path file =
        kRepository / (of.at("track") == "hilly" ? "native/tests/hilly_track.json"
                                                 : "test-content/tracks/test_pad/track_data.json");
    const bool model = of.at("track") == "padModel";
    const bool pits = of.contains("pits");
    if (!of.contains("climb") && !model && !pits)
        return lcd::Track(lcd::loadTrack(file), of.value("samples", std::size_t{1200}));
    std::ifstream in(file);
    Json data = Json::parse(in);
    if (of.contains("climb"))
        data["metadata"]["pointToPoint"] = of["climb"];
    if (pits) {
        const Json& made = pitCircuits().at(of["pits"].get<std::size_t>());
        data["pitLane"] = made.at("pitLane");
        if (of.contains("leaveM"))
            data["pitLane"]["leaveM"] = of["leaveM"];
        data["metadata"]["mesh"] = made.at("mesh");
    }
    // As driven-car-reference.ts gives the pad's model's circuit: its lines swing out left where the road is short, and
    // right past the tall kerb
    if (model)
        for (Json& sample : data["samples"]) {
            const double s = sample["s"];
            std::optional<double> swing;
            if (s > 900.0 && s < 1300.0)
                swing = -6.5 * lcd::js::sin((std::numbers::pi * (s - 900.0)) / 400.0);
            else if (s > 1420.0 && s < 1620.0)
                swing = 6.5 * lcd::js::sin((std::numbers::pi * (s - 1420.0)) / 200.0);
            if (swing)
                for (const char* key : {"ro", "roGt3", "roRoad"})
                    if (std::string_view(key) == "ro" || sample.contains(key))
                        sample[key] = *swing;
        }
    return lcd::Track(lcd::parseTrack(data.dump(), model ? "test_pad" : "hill_climb"),
                      of.value("samples", std::size_t{1200}));
}

/// As `Hash` in tools/driven-car-reference.ts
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

/// Chance as the tool has it (mulberry32)
class Chance {
public:
    explicit Chance(std::uint32_t seed) : state_(seed) {}
    double next() {
        state_ += 0x6d2b79f5u;
        std::uint32_t t = (state_ ^ (state_ >> 15)) * (1u | state_);
        t = (t + (t ^ (t >> 7)) * (61u | t)) ^ t;
        return (t ^ (t >> 14)) / 4294967296.0;
    }

private:
    std::uint32_t state_;
};

/// The whole car's values under the web version's names
const std::map<std::string, std::function<double(const lcd::DrivenCar&)>>& carFields() {
    using Car = const lcd::DrivenCar&;
    static const std::map<std::string, std::function<double(Car)>> all{
        {"sim.sMeters", [](Car c) { return c.place().s; }},
        {"sim.lateralOffsetM", [](Car c) { return c.place().lateral; }},
        {"sim.vxMs", [](Car c) { return c.place().forwards; }},
        {"sim.vyMs", [](Car c) { return c.place().sideways; }},
        {"sim.yawRateRadS", [](Car c) { return c.place().turning; }},
        {"sim.wallHardHits", [](Car c) { return static_cast<double>(c.hardWallHits()); }},
        {"sim.steerAngleNorm", [](Car c) { return c.steering(); }},
        {"sim.wheelRotationRad", [](Car c) { return c.place().rolled; }},
        {"sim.worldPosition.x", [](Car c) { return c.place().position.x; }},
        {"sim.worldPosition.y", [](Car c) { return c.place().position.y; }},
        {"sim.worldPosition.z", [](Car c) { return c.place().position.z; }},
        {"sim.lapCount", [](Car c) { return c.times().lap; }},
        {"sim.currentLapTimeMs", [](Car c) { return c.times().now; }},
        {"sim.lastLapTimeMs", [](Car c) { return c.times().last.value_or(kNothing); }},
        {"sim.lapInvalid", [](Car c) { return c.times().counts ? 0.0 : 1.0; }},
        {"sim.offTrack", [](Car c) { return c.place().offTrack ? 1.0 : 0.0; }},
        {"sim.outLap", [](Car c) { return c.times().outLap ? 1.0 : 0.0; }},
        {"sim.topSpeedThisLapKmh", [](Car c) { return c.times().topSpeed; }},
        {"sim.allTimeTopSpeedKmh", [](Car c) { return c.times().topSpeedEver; }},
        {"sim.bestLapTimeMs", [](Car c) { return c.times().best.value_or(kNothing); }},
        {"sim.lastLapValid", [](Car c) { return c.times().lastCounts ? 1.0 : 0.0; }},
        {"sim.sectorTimesMs[0]", [](Car c) { return c.times().sectors[0]; }},
        {"sim.sectorTimesMs[1]", [](Car c) { return c.times().sectors[1]; }},
        {"sim.sectorTimesMs[2]", [](Car c) { return c.times().sectors[2]; }},
        {"sim.bestSectorTimesMs[0]", [](Car c) { return c.times().bestSectors[0].value_or(kNothing); }},
        {"sim.bestSectorTimesMs[1]", [](Car c) { return c.times().bestSectors[1].value_or(kNothing); }},
        {"sim.bestSectorTimesMs[2]", [](Car c) { return c.times().bestSectors[2].value_or(kNothing); }},
        {"sim.fuelKg", [](Car c) { return c.fuel(); }},
        {"sim.tcCut", [](Car c) { return c.electronics().traction(); }},
        {"sim.absCut", [](Car c) { return c.electronics().brakes(); }},
        {"guide.grip", [](Car c) { return c.guideReading().grip; }},
        {"guide.massKg", [](Car c) { return c.guideReading().mass; }},
        {"sim.pushes", [](Car c) { return double(c.pushes()); }},
        {"sim.overtakes", [](Car c) { return double(c.overtakes()); }},
        {"sim.overtakesByItself", [](Car c) { return double(c.overtakesByItself()); }},
        {"sim.overtakeEarned", [](Car c) { return double(c.overtakeMode().isEarned()); }},
        {"sim.overtakeLaps", [](Car c) { return double(c.overtakeMode().laps()); }},
        {"guide.twentieths", [](Car c) { return c.guideReading().share; }},
        {"sim.driveshaftRadS", [](Car c) { return lcd::stateOf(c).shaftSpeed; }},
        {"sim.driveshaftTorqueNm", [](Car c) { return lcd::stateOf(c).shaftTorque; }},
    };
    return all;
}

/// Straight between the points, and level before and after them
double courseAt(const Json& course, double t) {
    if (t <= course[0][0].get<double>())
        return course[0][1];
    for (std::size_t i = 1; i < course.size(); i++) {
        const double from = course[i - 1][0];
        const double a = course[i - 1][1];
        const double to = course[i][0];
        const double b = course[i][1];
        if (t < to)
            return a + (b - a) * ((t - from) / (to - from));
    }
    return course.back()[1];
}

/// The last point's value
bool switchAt(const Json& drive, const char* name, double t) {
    bool on = false;
    if (drive.contains(name))
        for (const Json& point : drive.at(name))
            if (t >= point[0].get<double>())
                on = point[1].get<double>() != 0.0;
    return on;
}

/// The web's `ChassisSetup`: an offset it doesn't name is 0
lcd::ChassisSetup chassisOf(const Json& from) {
    lcd::ChassisSetup out;
    for (const auto& [name, value] : from.items()) {
        const auto field = std::ranges::find(lcd::kChassisFieldNames, name);
        REQUIRE_MESSAGE(field != lcd::kChassisFieldNames.end(), name);
        out.values[static_cast<std::size_t>(field - lcd::kChassisFieldNames.begin())] = value.get<double>();
    }
    return out;
}

/// The web's `TyreSetup`
lcd::TyreSetup tyresOf(const Json& from) {
    const Json& psi = from.at("coldPressurePsi");
    return {.pressures = {psi.at("fl"), psi.at("fr"), psi.at("rl"), psi.at("rr")},
            .frontCamber = from.at("camberDeg").at("front"),
            .rearCamber = from.at("camberDeg").at("rear")};
}

void happen(lcd::DrivenCar& car, const Json& event) {
    if (event.contains("setup")) {
        // As the web's session: the tyres' first
        const Json& setup = event["setup"];
        if (setup.contains("tyres"))
            car.setTyres(tyresOf(setup["tyres"]));
        if (setup.contains("compound")) {
            const auto& slots = lcd::kCompoundSlotNames;
            const auto found = std::ranges::find(slots, setup["compound"].get<std::string>());
            REQUIRE(found != slots.end());
            car.fitCompound(static_cast<lcd::CompoundSlot>(found - slots.begin()));
        }
        if (setup.contains("aero")) {
            const auto& names = lcd::kAeroPackageNames;
            const auto found = std::ranges::find(names, setup["aero"].get<std::string>());
            REQUIRE(found != names.end());
            car.setAeroPackage(static_cast<lcd::AeroPackage>(found - names.begin()));
        }
        if (setup.contains("chassis"))
            car.setChassis(chassisOf(setup["chassis"]));
        if (setup.contains("tuner")) {
            if (setup["tuner"].contains("ersMode"))
                car.setEnergyMode(static_cast<lcd::EnergyMode>(
                    std::ranges::find(lcd::kEnergyModeNames, setup["tuner"]["ersMode"].get<std::string>()) -
                    lcd::kEnergyModeNames.begin()));
            lcd::GarageTuner dials;
            for (std::size_t i = 0; i < lcd::kNumberDials; i++)
                if (const std::string name(lcd::kTunerDialNames[i]); setup["tuner"].contains(name))
                    dials[i] = setup["tuner"][name].get<double>();
            car.setTuner(dials);
        }
    } else if (event.contains("grid")) {
        car.toGrid(event["grid"], event["race"]);
    } else if (event.contains("s")) {
        car.toPlace(event["s"], event["speed"], event["lateral"], event["keepTyres"]);
    } else if (event.contains("boost")) {
        car.startBoost();
    } else if (event.contains("box")) {
        car.toPitBox(event["box"]);
    } else if (event.contains("back")) {
        car.toBackOfGrid();
    } else if (event.contains("fuel")) {
        car.refuel(event["fuel"]);
    } else if (event.contains("lift")) {
        const Json& spin = event["spin"];
        car.vehicle().state().position.y += event["lift"].get<double>();
        car.vehicle().state().turning =
            car.vehicle().state().turning + lcd::Vector3{spin[0], spin[1], spin[2]};
    } else {
        car.vehicle().state().velocity.x = kNothing;
    }
}

/// What race control says now, and what a computer driver does with its battery
void ruleRace(lcd::DrivenCar& car, const Json& drive, double now) {
    const auto last = [now](const Json& list) {
        Json found;
        for (const Json& one : list)
            if (now >= one[0].get<double>())
                found = one;
        return found;
    };
    if (drive.contains("control")) {
        const Json said = last(drive["control"]);
        const bool is = !said.is_null();
        const bool racing = is && said[1].get<bool>();
        const bool near = is && said[2].get<bool>();
        const bool shut = is && said[3].get<bool>();
        car.raceAids = {.racing = racing, .earns = [near] { return near; }, .shut = shut};
        car.vehicle().flapRules.earned = [racing, near](const lcd::DrsZone&) { return !racing || near; };
        car.vehicle().flapRules.barred = racing && shut;
        car.vehicle().racing = racing;
    }
    if (drive.contains("battery")) {
        const Json use = last(drive["battery"])[1];
        car.batteryUse = use.is_null()       ? std::nullopt
                         : use == "attack"   ? std::optional(lcd::BatteryUse::Attacks)
                         : use == "conserve" ? std::optional(lcd::BatteryUse::Saves)
                                             : std::optional(lcd::BatteryUse::Even);
    }
}

/// The same drive as a trace, when the tool was run with `--traces`
std::optional<Trace> traceOf(const std::string& name) {
    std::string file;
    for (const char c : name) {
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        if (plain)
            file += c;
        else if (file.empty() || file.back() != '-')
            file += '-';
    }
    const std::filesystem::path path = kRepository / "native/traces/reference" / (file + ".lctrace");
    if (!std::filesystem::exists(path))
        return std::nullopt;
    return std::optional<Trace>(std::in_place, path);
}

/// The ground of the Test Pad's made-up model (tools/pad-model.ts), fitted as the circuit asks
lcd::Ground* groundOf(const Json& drive, const lcd::Track& track) {
    if (drive.at("track") != "padModel")
        return nullptr;
    static lcd::MeshGround ground = [&] {
        const lcd::Model model = lcd::loadModel(kRepository / "native/tests/pad_model.glb");
        return lcd::MeshGround(lcd::modelGroundLayers(model, true).value(), track.data().surfaces, true);
    }();
    return &ground;
}

/// And its walls, its drawn rail among them (`padBarriers`), read as `trackColliders` reads them
const lcd::Walls* wallsOf(const Json& drive, const lcd::Track& track) {
    if (drive.at("track") != "padModel")
        return nullptr;
    static const lcd::Walls walls = [&] {
        lcd::TrackData data = track.data();
        data.mesh.emplace().barrierMeshes = reference().at("padBarriers").get<std::vector<std::string>>();
        const lcd::Track withRail(std::move(data));
        return lcd::circuitWalls(lcd::loadModel(kRepository / "native/tests/pad_model.glb"), withRail);
    }();
    return &walls;
}

void follow(const Json& drive) {
    const lcd::Track track = trackOf(drive);
    lcd::CircuitColliders pits;
    if (drive.contains("pits"))
        pits = lcd::circuitColliders(
            lcd::loadModel(kRepository / pitCircuits().at(drive["pits"].get<std::size_t>()).at("file").get<std::string>()),
            track);
    lcd::DrivenCar car(carOf(drive.at("car")), track, pits.ground ? pits.ground.get() : groundOf(drive, track),
                       pits.walls ? pits.walls.get() : wallsOf(drive, track));
    if (drive.contains("aids"))
        car.aids = {.traction = drive["aids"]["traction"],
                    .tractionCut = drive["aids"]["tractionCut"],
                    .abs = drive["aids"]["abs"],
                    .slide = drive["aids"].contains("slide")
                                 ? std::optional(drive["aids"]["slide"].get<int>())
                                 : car.aids.slide};
    if (drive.value("pro", false)) {
        car.aids = car.vehicle().car().pro;
        car.onPro = true;
    }
    car.automaticGearbox = !drive.value("manual", false);
    car.automaticClutch = !drive.value("clutchPedal", false);
    car.restsInNeutral = drive.value("restsInNeutral", false);
    car.autopilot().pace = drive.value("pace", 0.8);
    car.burnsFuel = drive.value("burnsFuel", false);
    car.coldStarts = !drive.value("warm", false);
    if (drive.contains("blankets"))
        car.vehicle().setup.blankets = drive["blankets"].get<bool>();
    car.vehicle().setup.engineMap = drive.value("engineMap", 1);
    car.vehicle().surroundings.water = drive.value("water", 0.0);
    car.vehicle().surroundings.wetness = drive.value("wetness", 0.0);
    car.autopilotDrives = switchAt(drive, "autopilot", 0.0);
    if (drive.contains("assist")) {
        // JSON has no NaN: the tool writes null
        const auto number = [](const Json& of, const char* name) {
            return of.at(name).is_null() ? std::numeric_limits<double>::quiet_NaN() : of.at(name).get<double>();
        };
        const auto tuning = [&](const Json& of) {
            return lcd::AssistTuning{number(of, "selfSteerStrength"), number(of, "dampingStrength"),
                                     number(of, "speedSensitivity"), number(of, "slipLimitMargin"),
                                     number(of, "maxSelfSteerAngleDeg")};
        };
        const Json& stick = drive["assist"]["stick"];
        const Json& keys = drive["assist"]["keys"];
        car.steeringAssist().settings = lcd::steeringAssistSettings(
            tuning(stick), number(stick, "steeringRate"), tuning(keys), number(keys, "steerRiseS"),
            number(keys, "steerReturnS"));
    }
    car.automaticOvertake = !drive.value("noneByItself", false);
    car.againstTime = drive.value("againstTime", false);
    if (drive.contains("skill"))
        car.autopilot().skill = drive["skill"];
    car.toGrid();
    if (drive.contains("weather")) {
        const Json& on = drive["weather"];
        car.setWeather({track.length(),
                        {.kind = lcd::weatherOf(on["weather"].get<std::string>()).value(),
                         .hour = lcd::hourOf(on["timeOfDay"].get<std::string>()).value(),
                         .pace = on["timeScale"],
                         .seed = on["seed"]}});
    }

    lcd::DriverInput given;
    car.onStep = [&](const lcd::DriverInput& input) { given = input; };
    const std::map<std::string, std::function<double()>> inputs{
        {"input.throttle", [&] { return given.throttle; }},
        {"input.brake", [&] { return given.brake; }},
        {"input.steer", [&] { return given.steer; }},
        {"input.ignitionCut", [&] { return given.ignition; }},
        {"input.clutch", [&] { return given.clutch; }},
        {"input.handbrake", [&] { return given.handbrake; }},
        {"input.brakeWheelScale[0]", [&] { return given.brakes[0]; }},
        {"input.brakeWheelScale[1]", [&] { return given.brakes[1]; }},
        {"input.brakeWheelScale[2]", [&] { return given.brakes[2]; }},
        {"input.brakeWheelScale[3]", [&] { return given.brakes[3]; }}};
    std::vector<std::function<double()>> reads;
    Json names = reference().at("names");
    if (drive.at("car") == "lc26")
        for (const char* more : {"sim.overtakes", "sim.overtakesByItself", "sim.overtakeEarned",
                                 "sim.overtakeLaps", "extra.limited"})
            names.push_back(more);
    for (const std::string name : names) {
        if (const auto input = inputs.find(name); input != inputs.end())
            reads.push_back(input->second);
        else if (const auto field = carFields().find(name); field != carFields().end())
            reads.emplace_back([&car, read = field->second] { return read(car); });
        else if (const auto of = fields().find(name); of != fields().end())
            reads.emplace_back([&car, read = of->second] { return read(car.vehicle()); });
        else
            FAIL(name);
    }

    std::optional<Trace> trace = traceOf(drive.at("name"));
    std::vector<std::size_t> columns;
    if (trace)
        for (const std::string name : names)
            columns.push_back(trace->at(name));
    const Json& hashes = drive.at("hashes");
    const std::size_t chunk = reference().at("chunk");
    Hash hash;
    std::size_t frame = 0;
    std::size_t next = 0;
    const auto look = [&] {
        if (trace)
            trace->next();
        int wrong = 0;
        for (std::size_t i = 0; i < reads.size(); i++) {
            // The web's car hasn't felt the weather before the first frame
            const bool known = frame > 0 || !names[i].get<std::string>().starts_with("guide.");
            const double ours = known ? reads[i]() : 0.0;
            hash.add(ours);
            if (trace && !agree(ours, trace->row[columns[i]]) && ++wrong <= 25)
                FAIL_CHECK("frame " << frame << ", " << names[i].get<std::string>() << ": "
                                    << doctest::toString(ours) << ", not "
                                    << doctest::toString(trace->row[columns[i]]));
        }
        REQUIRE(wrong == 0);
        if (frame % chunk == 0)
            REQUIRE_MESSAGE(hash.text() == hashes.at(next++).get<std::string>(), "in the ", chunk,
                            " frames to ", frame);
    };

    /// In the order of their times
    const auto sorted = [&](const char* list, const auto& timeOf) {
        std::vector<Json> out = drive.value(list, std::vector<Json>{});
        std::ranges::stable_sort(out, {}, timeOf);
        return out;
    };
    const auto timeOfEvent = [](const Json& event) { return event.at("at").get<double>(); };
    const auto timeOfShift = [](const Json& shift) { return shift.at(0).get<double>(); };
    const std::vector<Json> events = sorted("events", timeOfEvent);
    const std::vector<Json> shifts = sorted("shifts", timeOfShift);
    auto event = events.begin();
    auto shift = shifts.begin();

    look();
    // The wheel's force after each step, as the web version works it out
    std::optional<lcd::DriveForce> feel;
    Hash felt;
    if (drive.contains("force")) {
        const Json& of = drive["force"]["settings"];
        feel.emplace();
        feel->settings = {.gain = of.at("ffbGain"),
                          .minForce = of.at("ffbMinForce"),
                          .curve = of.at("ffbCurve"),
                          .filter = of.at("ffbFilterS"),
                          .invert = of.at("ffbInvert"),
                          .collisionGuard = of.at("ffbCollisionGuard"),
                          .downforceComp = of.at("ffbDownforceComp"),
                          .damping = of.at("ffbDamping"),
                          .kerb = of.at("ffbKerb"),
                          .abs = of.at("ffbAbs"),
                          .slip = of.at("ffbSlip"),
                          .shift = of.at("ffbShift")};
    }
    // How the tyres stand, for drawing them
    Hash stands;
    const auto stand = [&] {
        const lcd::DriveState state = lcd::stateOf(car);
        for (std::size_t i = 0; i < lcd::kWheels; i++) {
            const lcd::TyreStand& s = *state.pose.wheels[i].stand;
            const bool sized = car.vehicle().state().wheels[i].loadedRadius > 0.0;
            for (const double y : {s.hub.x, s.hub.y, s.hub.z, s.hubSpeed, s.foot.x, s.foot.y, s.foot.z,
                                   sized ? s.radius : 0.0, s.pressed, s.onRoad ? 1.0 : 0.0, s.pulledAlong,
                                   s.pulledSideways, s.spinSpeed, state.travels[i]})
                stands.add(y);
        }
        stands.add(state.chassisG);
    };
    // And where it is in the pit lane
    Hash pitted;
    // And the telemetry packet sent out after each frame, all but what the game gives it
    Hash packets;
    const auto send = [&] {
        const lcd::DriveState state = lcd::stateOf(car);
        const lcd::ChassisAngles angles = lcd::chassisAngles(state.pose.orientation);
        std::vector<double> all;
        lcd::TelemetryExtra extra;
        extra.yawRate = car.place().turning;
        extra.pitch = angles.pitch;
        extra.roll = angles.roll;
        const lcd::TelemetryPacket p = lcd::telemetryPacket(lcd::telemetryIn(state, track.length()), extra);
        constexpr std::array<std::string_view, 4> kSurfaces{"asphalt", "kerb", "runoff", "grass"};
        const auto flag = [](bool b) { return b ? 1.0 : 0.0; };
        for (const double y :
             {p.speedKmh, p.rpm, p.gear, p.throttle, p.brake, p.steer, p.clutch, p.gLat, p.gLon, p.gVert,
              p.yawRate, p.pitch, p.roll, p.ersPct, flag(p.boost), flag(p.drs),
              p.aeroMode == "Z_MODE"   ? 1.0
              : p.aeroMode == "X_MODE" ? 2.0
                                       : 0.0,
              p.fuelKg})
            all.push_back(y);
        for (const auto* four :
             {&p.tyreTempC, &p.tyrePsi, &p.tyreWearPct, &p.brakeTempC, &p.wheelSlip, &p.suspTravelMm})
            for (const double y : *four)
                all.push_back(y);
        for (const std::string& kind : p.surface) {
            const auto at = std::ranges::find(kSurfaces, kind);
            all.push_back(at == kSurfaces.end() ? -1.0 : static_cast<double>(at - kSurfaces.begin()));
        }
        for (const double y :
             {p.lap, p.lapTimeMs, p.lastLapMs, p.bestLapMs, p.position, p.trackPos, flag(p.kerb),
              flag(p.offTrack), flag(p.abs), flag(p.tc), p.ffb, p.oversteerPct, p.understeerPct})
            all.push_back(y);
        for (const double y : all)
            packets.add(y);
    };
    const std::vector<double> frames = drive.at("frames");
    const double seconds = drive.at("seconds");
    std::size_t press = 0;
    std::size_t overtake = 0;
    for (double now = 0.0; now < seconds;) {
        car.autopilotDrives = switchAt(drive, "autopilot", now);
        ruleRace(car, drive, now);
        for (; event != events.end() && timeOfEvent(*event) <= now; ++event)
            happen(car, *event);
        lcd::PlayerInput input;
        const auto read = [&](const char* name, double& value) {
            if (drive.contains("inputs") && drive["inputs"].contains(name))
                value = courseAt(drive["inputs"][name], now);
        };
        read("throttle", input.throttle);
        read("brake", input.brake);
        read("clutch", input.clutch);
        read("handbrake", input.handbrake);
        // The web's tool gives a wheel's place unless the drive is steered by keys or a stick alone
        const auto has = [&](const char* name) { return drive.contains("inputs") && drive["inputs"].contains(name); };
        if (has("steer") || !(has("keys") || has("stick"))) {
            double steer = 0.0;
            read("steer", steer);
            input.steer = steer;
        }
        if (has("keys")) {
            double keys = 0.0;
            read("keys", keys);
            input.keys = keys;
        }
        if (has("stick")) {
            double stick = 0.0;
            read("stick", stick);
            input.stick = stick;
        }
        car.stickAssist = drive.value("stickAssist", true);
        input.hasClutch = !drive.value("noClutch", false);
        input.steeringWheel = drive.value("wheel", false);
        for (; shift != shifts.end() && timeOfShift(*shift) <= now; ++shift) {
            const std::string what = shift->at(1);
            input.shiftUp = input.shiftUp || what == "up";
            input.shiftDown = input.shiftDown || what == "down";
            input.neutral = input.neutral || what == "neutral";
            if (what == "first" || what == "reverse")
                input.select = what == "first" ? 1 : -1;
        }
        if (drive.contains("flaps") && press < drive["flaps"].size() &&
            drive["flaps"][press].get<double>() <= now) {
            input.flaps = true;
            press++;
        }
        if (drive.contains("overtake") && overtake < drive["overtake"].size() &&
            drive["overtake"][overtake].get<double>() <= now) {
            input.overtake = true;
            overtake++;
        }
        if (has("push")) {
            double push = 0.0;
            read("push", push);
            input.push = push > 0.5;
        }
        if (drive.contains("limiter")) {
            car.limiter.reset();
            for (const Json& point : drive["limiter"])
                if (now >= point[0].get<double>()) {
                    const double limit = point[1].get<double>();
                    car.limiter = limit > 0.0 ? std::optional(limit / 3.6) : std::nullopt;
                }
        }
        const double time = frames[frame % frames.size()];
        car.drive(time, input);
        if (feel) {
            const std::optional<double> rim =
                input.steeringWheel && has("steer")
                    ? std::optional(*input.steer * reference().at("rimPerSteer").get<double>())
                    : std::nullopt;
            const lcd::FfbShaped out = feel->step(car, input.throttle, rim, reference().at("rimLock"));
            felt.add(out.force);
            felt.add(out.shaped);
            for (std::size_t i = 0; i < out.sampleCount; i++)
                felt.add(out.samples[i]);
            for (const double y : {out.kerb, out.kerbHz, out.abs, out.rough, out.slide, out.shift,
                                   out.downforceMultiplier, out.collisionGuard, out.gyroFactor})
                felt.add(y);
        }
        now += time;
        frame++;
        look();
        stand();
        send();
        if (const auto& spot = car.place().pit) {
            pitted.add(spot->laneM);
            pitted.add(spot->offset);
            pitted.add(spot->limited ? 1.0 : 0.0);
        } else {
            pitted.add(-1.0);
        }
    }
    if (drive.contains("pitted"))
        CHECK_MESSAGE(pitted.text() == drive["pitted"].get<std::string>(), "where it was in the pit lane");
    CHECK_MESSAGE(stands.text() == drive.at("stands").get<std::string>(), "how the tyres stand");
    CHECK_MESSAGE(packets.text() == drive.at("packets").get<std::string>(), "the telemetry packets");
    CHECK(hash.text() == hashes.back().get<std::string>());
    CHECK(next + 1 == hashes.size());
    if (drive.contains("corners") && drive["corners"].is_null()) {
        // Without measured limits, as a car from a file, it learns nothing
        CHECK_FALSE(car.autopilot().learning());
    } else if (drive.contains("corners")) {
        REQUIRE(car.autopilot().learning());
        const lcd::CornerLearning& learnt = *car.autopilot().learning();
        CHECK(learnt.gains() == drive["corners"]["gain"].get<std::vector<float>>());
        CHECK(learnt.passes() == drive["corners"]["passes"].get<std::vector<int>>());
        // A drive in which nothing was learnt would show nothing, but on a damp road none should be
        CHECK(std::ranges::any_of(learnt.passes(), [](int passes) { return passes > 1; }) ==
              (drive.value("wetness", 0.0) == 0.0));
    }
    if (feel)
        CHECK_MESSAGE(felt.text() == drive["force"]["hash"].get<std::string>(), "the wheel's force");
}

} // namespace

TEST_CASE("drivers, aids and laps are the web version's") {
    for (const Json& drive : reference().at("drives")) {
        const std::string name = drive.at("name");
        SUBCASE(name.c_str()) {
            follow(drive);
        }
    }
}

/// As `lessons` in tools/driven-car-reference.ts
TEST_CASE("the autopilot learns its corners from made-up passes as the web version does") {
    constexpr double kStretch = 60.0;
    constexpr double kPlanned = 40.0;
    for (const Json& lesson : reference().at("lessons")) {
        const std::string name = lesson.at("car");
        CAPTURE(name);
        CAPTURE(lesson.at("seed").get<int>());
        const lcd::Track track = trackOf(lesson);
        const lcd::OwnLine line(carOf(name), track, nullptr);
        lcd::CornerLearning learning(line.cornered(), line.speeds(), track.length(), line.gain() != 1.0);
        Chance chance(lesson.at("seed").get<std::uint32_t>());
        const auto of = [&](double low, double high) { return low + chance.next() * (high - low); };
        std::size_t lap = 0;
        for (const Json& after : lesson.at("laps")) {
            CAPTURE(lap++);
            for (double from = 0.0; from < track.length(); from += kStretch) {
                const double use = chance.next() < 0.04 ? of(0.2, 1.2) : of(0.94, 0.985);
                const double pace = chance.next() < 0.1 ? of(0.75, 1.15) : of(0.97, 1.03);
                const double quick = chance.next() < 0.06 ? of(0.95, 1.07) : of(0.98, 1.02);
                const double yaw = chance.next() < 0.1 ? of(0.0, 0.2) : of(0.2, 0.3);
                const double slide = chance.next() < 0.06 ? of(0.0, 0.2) : of(0.02, 0.08);
                const double away = chance.next() < 0.1 ? of(1.0, 2.7) : of(0.0, 1.3);
                const bool off = chance.next() < 0.004;
                const bool wet = chance.next() < 0.02;
                if (chance.next() < 0.02)
                    learning.placed();
                const double step = chance.next() < 0.2 ? 1.0 / 100.0 : 1.0 / 400.0;
                for (double s = from; s < std::min(track.length(), from + kStretch); s += 0.5) {
                    const double share = (s - from) / kStretch;
                    const double limit = kPlanned * pace;
                    const double speed = limit * quick;
                    learning.observe({.s = s,
                                      .speed = speed,
                                      .limit = limit,
                                      .planned = kPlanned,
                                      .away = away * share,
                                      .slide = -slide * share,
                                      .off = off,
                                      .disturbed = wet,
                                      .use = use,
                                      .turning = std::abs(speed * (yaw * (1.0 - 0.25 * share))),
                                      .step = step});
                }
            }
            CHECK(learning.gains() == after.at("gain").get<std::vector<float>>());
            CHECK(learning.passes() == after.at("passes").get<std::vector<int>>());
            Hash shares;
            for (const float share : learning.shares())
                shares.add(static_cast<double>(share));
            CHECK(shares.text() == after.at("shares").get<std::string>());
        }
    }
}

TEST_CASE("the autopilot's edges on a circuit's model are the web version's") {
    const lcd::Track track = trackOf(Json{{"track", "padModel"}});
    const lcd::AutopilotEdges edges = lcd::autopilotEdges(track, *groundOf(Json{{"track", "padModel"}}, track));
    const Json& expected = reference().at("padEdges");
    std::size_t narrowed = 0;
    for (const auto& [name, ours] : {std::pair{"left", &edges.left}, std::pair{"right", &edges.right},
                                     std::pair{"leftKerb", &edges.leftKerb}, std::pair{"rightKerb", &edges.rightKerb}}) {
        const Json& theirs = expected.at(name);
        REQUIRE(ours->size() == theirs.size());
        for (std::size_t i = 0; i < ours->size(); i++) {
            INFO(std::string(name) << " " << i);
            CHECK(std::bit_cast<std::uint32_t>((*ours)[i]) ==
                  std::bit_cast<std::uint32_t>(static_cast<float>(theirs[i].get<double>())));
            narrowed += std::string(name) == "left" && (*ours)[i] < 6.99f;
        }
    }
    // The case it is there for: the road ends short of the width along one stretch
    CHECK(narrowed > 10);
}

TEST_CASE("an aid whose level stands for no slip is off") {
    lcd::FlatGround ground;
    const lcd::CarData car = carOf("bonneville");
    Vehicle vehicle(car, ground, car.fitted[0]);
    vehicle.place({0.0, 0.0}, 0.0, 30.0);
    // Spinning on one axle and locked on the other
    vehicle.state().wheels[2].slipRatio = vehicle.state().wheels[3].slipRatio = 1.0;
    vehicle.state().wheels[0].slipRatio = vehicle.state().wheels[1].slipRatio = -1.0;
    const std::vector<double> none(12, 0.0);
    const std::vector<double> some(12, 0.05);
    for (const bool off : {true, false}) {
        lcd::DriverAids aids;
        const std::vector<double>& table = off ? none : some;
        for (int step = 0; step < 20; step++) {
            lcd::DriverInput input;
            input.throttle = input.brake = 1.0;
            aids.apply(input, vehicle, {.levels = {5, 5, 5}, .traction = &table, .abs = &table}, 0.0, 0.0);
        }
        CHECK((aids.traction() == 1.0) == off);
        CHECK((aids.brakes() == 1.0) == off);
    }
}

TEST_CASE("an aid's table starts with the highest level") {
    lcd::FlatGround ground;
    const lcd::CarData car = carOf("bonneville");
    Vehicle vehicle(car, ground, car.fitted[0]);
    vehicle.place({0.0, 0.0}, 0.0, 30.0);
    vehicle.state().wheels[2].slipRatio = vehicle.state().wheels[3].slipRatio = 0.2;
    std::vector<double> table(12, 0.5);
    table[0] = 0.01;
    for (const int level : {12, 11, 1}) {
        lcd::DriverAids aids;
        for (int step = 0; step < 20; step++) {
            lcd::DriverInput input;
            input.throttle = 1.0;
            aids.apply(input, vehicle, {.levels = {level, 5, 5}, .traction = &table, .abs = &table}, 0.0,
                       0.0);
        }
        CAPTURE(level);
        CHECK((aids.traction() < 1.0) == (level == 12));
    }
}

TEST_CASE("laps are timed as in the web version, whatever way round") {
    for (const Json& way : reference().at("ways")) {
        CAPTURE(way.at("seed").get<int>());
        const lcd::Track track = trackOf(way);
        lcd::LapTimer timer(track);
        double s = way.at("started");
        timer.standAt(s);
        timer.start(s, way.at("race"));
        Chance chance(way.at("seed"));
        const double wild = way.at("wild");
        Hash hash;
        for (int k = 0; k < 6000; k++) {
            const double time = 0.002 * (1.0 + std::floor(chance.next() * 40.0));
            const double fast = 30.0 + 60.0 * chance.next();
            const double speed = fast - (chance.next() < 0.02 ? 100.0 : 0.0);
            const double jumps = chance.next() / wild;
            const double jump = jumps < 0.004   ? 1500.0 * (chance.next() - 0.5)
                                : jumps < 0.006 ? 180.0
                                : jumps < 0.008 ? -180.0
                                                : 0.0;
            const bool off = chance.next() < 0.0005 * wild;
            timer.pass(time * 1000.0);
            s = lcd::wrap(s + speed * time + jump, track.length());
            const double forwards = k % 7 == 3 ? 0.1 : speed;
            timer.update(s, forwards, time);
            timer.look(forwards, off);
            const lcd::LapTimes& t = timer.times();
            for (const double value :
                 {static_cast<double>(t.lap), t.now, t.last.value_or(kNothing), t.best.value_or(kNothing),
                  t.lastCounts ? 1.0 : 0.0, t.counts ? 0.0 : 1.0, t.outLap ? 1.0 : 0.0, t.sectors[0],
                  t.sectors[1], t.sectors[2], t.bestSectors[0].value_or(kNothing),
                  t.bestSectors[1].value_or(kNothing), t.bestSectors[2].value_or(kNothing), t.topSpeed})
                hash.add(value);
        }
        CHECK(hash.text() == way.at("hash").get<std::string>());
    }
}

TEST_CASE("braking guides are the web version's") {
    for (const Json& guide : reference().at("guides")) {
        const std::string car = guide.value("car", "");
        const std::string name = guide.at("line");
        CAPTURE(car);
        CAPTURE(name);
        const lcd::RacingLine line = name == "f1"    ? lcd::RacingLine::F1
                                     : name == "gt3" ? lcd::RacingLine::Gt3
                                                     : lcd::RacingLine::Road;
        const lcd::Track track = trackOf(guide);
        const lcd::BrakingGuide made = lcd::brakingGuide(
            track.samples(), car.empty() ? lcd::formula1Model() : carOf(car).planning.value(), line);
        Hash hash;
        for (const std::vector<double>* values :
             {&made.plan.speed, &made.plan.brakingLimit, &made.plan.steps, &made.zones})
            for (const double value : *values)
                hash.add(value);
        CHECK(hash.text() == guide.at("hash").get<std::string>());
    }
}

TEST_CASE("the autopilot drives the recorded lap of the web version") {
    const std::filesystem::path recording = kRepository / "native/traces/test-pad-lap.lctrace";
    if (!std::filesystem::exists(recording)) {
        MESSAGE("not checked: there is no " << recording.string());
        return;
    }
    Trace trace(recording);
    const lcd::Track track(lcd::loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json"));
    lcd::DrivenCar car(carOf("bonneville"), track);
    car.toGrid();
    car.autopilotDrives = true;

    int different = 0;
    std::size_t row = 0;
    const auto compare = [&](const std::string& name, double ours, double theirs) {
        if (!agree(ours, theirs) && ++different <= 25)
            FAIL_CHECK("row " << row << ", " << name << ": " << doctest::toString(ours) << ", not "
                              << doctest::toString(theirs) << ", off by " << ours - theirs);
    };
    std::vector<std::pair<std::size_t, const Read*>> vehicle;
    for (std::size_t i = 0; i < trace.names.size(); i++)
        if (const auto found = fields().find(trace.names[i]); found != fields().end())
            vehicle.emplace_back(i, &found->second);
    REQUIRE(vehicle.size() > 450);
    std::vector<std::pair<std::size_t, const std::function<double(const lcd::DrivenCar&)>*>> whole;
    for (std::size_t i = 0; i < trace.names.size(); i++)
        if (const auto found = carFields().find(trace.names[i]); found != carFields().end())
            whole.emplace_back(i, &found->second);
    REQUIRE(whole.size() > 14);
    const auto compareVehicle = [&] {
        for (const auto& [i, read] : vehicle)
            compare(trace.names[i], (*read)(car.vehicle()), trace.row[i]);
    };
    const auto compareCar = [&] {
        for (const auto& [i, read] : whole)
            compare(trace.names[i], (*read)(car), trace.row[i]);
    };
    car.onStep = [&](const lcd::DriverInput& input) {
        const auto given = [&](const char* name) {
            const double value = trace.row[trace.at(std::string("input.") + name)];
            return std::isnan(value) ? 0.0 : value;
        };
        compare("throttle", input.throttle, given("throttle"));
        compare("brake", input.brake, given("brake"));
        compare("clutch", input.clutch, given("clutch"));
        compare("steer", input.steer, given("steer"));
        compare("ignition", input.ignition, given("ignitionCut"));
        for (std::size_t i = 0; i < 4; i++)
            compare("brakes", input.brakes[i], given(("brakeWheelScale[" + std::to_string(i) + "]").c_str()));
        compareVehicle();
    };

    trace.next();
    compareVehicle();
    compareCar();
    for (row = 1; row < trace.rows && different == 0; row++) {
        trace.next();
        car.drive(lcd::kVehicleStep, {});
        compareCar();
    }
    CHECK(different == 0);
    CHECK(car.times().last.has_value());
}

TEST_CASE("the wheel hears of a kerb under a front tyre, whatever its shape") {
    lcd::TrackData data = lcd::loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json");
    const lcd::Track track(std::move(data));
    std::size_t on = 0;
    std::size_t rearOnly = 0;
    std::size_t off = 0;
    for (double s = 10.0; s < track.length(); s += 60.0)
        for (double lateral = -9.0; lateral <= 9.0; lateral += 0.5) {
            lcd::DrivenCar car(lcd::ownCar("vw-scirocco-gtx"), track);
            car.toPlace(s, 20.0, lateral);
            for (int i = 0; i < 5; i++)
                car.drive(lcd::kVehicleStep, {});
            const lcd::VehicleState& state = car.vehicle().state();
            bool front = false;
            bool any = false;
            for (const lcd::VehicleWheel& wheel : state.wheels) {
                const bool kerb = wheel.ground.surface == lcd::Surface::Kerb && wheel.load > 150.0;
                front = front || (wheel.front && kerb);
                any = any || kerb;
            }
            CHECK(lcd::ffbTelemetry(car, 0.0).frontOnKerb == front);
            on += front ? 1 : 0;
            rearOnly += any && !front ? 1 : 0;
            off += any ? 0 : 1;
        }
    MESSAGE(on << " on a kerb, " << rearOnly << " with the rear only, " << off << " off");
    CHECK(on > 10);
    CHECK(off > 10);
}
