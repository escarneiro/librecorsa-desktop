#include "content/car_file.hpp"
#include "content/track_file.hpp"
#include "sim/mesh_ground.hpp"
#include "sim/track_ground.hpp"
#include "sim/vehicle.hpp"
#include "vehicle_fields.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// Drives the cars of tests/vehicle_reference.json as tools/vehicle-reference.ts does, and compares the hash
// of every value in every step with the web version's

namespace {

using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(kRepository / "native/tests/vehicle_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

lcd::CarData carOf(const std::string& name) {
    if (name != "bonneville")
        return lcd::wholeCar(reference().at("cars").at(name).dump());
    const std::optional<lcd::CarData> car = lcd::carOfModel(
        kRepository / "test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/bonneville-58.glb");
    REQUIRE(car);
    return *car;
}

/// A group of settings that may be missing, as may any of them
class Settings {
public:
    Settings(const Json& from, const char* name)
        : json_(from.contains(name) ? from.at(name) : Json::object()) {}
    template <typename T> void read(const char* name, T& out) const {
        if (json_.contains(name))
            out = json_.at(name).get<T>();
    }
    void read(const char* name, lcd::Vector3& out) const {
        if (json_.contains(name))
            out = {json_.at(name).at(0), json_.at(name).at(1), json_.at(name).at(2)};
    }

private:
    Json json_;
};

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

lcd::DriverInput inputsAt(const Json& drive, double t) {
    lcd::DriverInput out;
    const Json inputs = drive.value("inputs", Json::object());
    const auto read = [&](const char* name, double& value) {
        if (inputs.contains(name))
            value = courseAt(inputs.at(name), t);
    };
    read("throttle", out.throttle);
    read("brake", out.brake);
    read("clutch", out.clutch);
    read("handbrake", out.handbrake);
    read("steer", out.steer);
    read("ignition", out.ignition);
    if (drive.contains("brakes"))
        for (std::size_t i = 0; i < out.brakes.size(); i++)
            out.brakes[i] = courseAt(drive.at("brakes")[i], t);
    for (const Json& press : drive.value("flaps", Json::array()))
        out.flaps = out.flaps || (t >= press.get<double>() && t < press.get<double>() + 0.04);
    for (const Json& shift : drive.value("shifts", Json::array())) {
        const double from = shift[0];
        if (!(t >= from && t < from + 0.04))
            continue;
        const std::string what = shift[1];
        out.shiftUp = out.shiftUp || what == "up";
        out.shiftDown = out.shiftDown || what == "down";
        out.neutral = out.neutral || what == "neutral";
        if (what == "first" || (what == "reverse" && out.select == 0))
            out.select = what == "first" ? 1 : -1;
    }
    return out;
}

void setUp(Vehicle& v, const Json& drive) {
    const Settings setup(drive, "setup");
    setup.read("rideHeight", v.setup.rideHeight);
    setup.read("frontToe", v.setup.frontToe);
    setup.read("rearToe", v.setup.rearToe);
    setup.read("brakeShareSteps", v.setup.brakeShareSteps);
    setup.read("frontDucts", v.setup.frontDucts);
    setup.read("rearDucts", v.setup.rearDucts);
    setup.read("engineBraking", v.setup.engineBraking);
    setup.read("engineMap", v.setup.engineMap);
    for (const auto& [name, dial] :
         {std::pair{"coastLock", &v.setup.coastLock}, std::pair{"midLock", &v.setup.midLock},
          std::pair{"powerLock", &v.setup.powerLock}})
        if (drive.contains("setup") && drive["setup"].contains(name))
            *dial = drive["setup"][name].get<double>();
    setup.read("automaticClutch", v.setup.automaticClutch);
    setup.read("automaticGearbox", v.setup.automaticGearbox);
    setup.read("coldStart", v.setup.coldStart);
    setup.read("wastegate", v.setup.wastegate);
    setup.read("frontDuctSteps", v.setup.frontDuctSteps);
    setup.read("rearDuctSteps", v.setup.rearDuctSteps);
    setup.read("radiatorSteps", v.setup.radiatorSteps);
    if (drive.contains("setup") && drive["setup"].contains("motorDrive")) {
        v.setup.motorDrive = drive["setup"]["motorDrive"].get<double>();
        v.setup.motorCharge = drive["setup"]["motorCharge"].get<double>();
    }
    if (drive.contains("setup") && drive["setup"].contains("blankets"))
        v.setup.blankets = drive["setup"]["blankets"].get<bool>();

    const Settings realism(drive, "realism");
    realism.read("tyreWear", v.realism.tyreWear);
    realism.read("tyreHeat", v.realism.tyreHeat);
    realism.read("wet", v.realism.wet);

    const Settings damage(drive, "damage");
    damage.read("grip", v.damage.grip);
    damage.read("toe", v.damage.toe);
    damage.read("power", v.damage.power);
    damage.read("drag", v.damage.drag);
    damage.read("front", v.damage.frontDownforce);
    damage.read("rear", v.damage.rearDownforce);

    const Settings around(drive, "around");
    lcd::Surroundings& s = v.surroundings;
    around.read("density", s.airDensity);
    around.read("air", s.air);
    around.read("road", s.road);
    around.read("wind", s.wind);
    around.read("waterUnder", s.waterUnder);
    around.read("water", s.water);
    around.read("wetness", s.wetness);
    around.read("grip", s.roadGrip);
    around.read("marbles", s.marbles);
    around.read("wakeDrag", s.wakeDrag);
    around.read("wakeFront", s.wakeFrontDownforce);
    around.read("wakeRear", s.wakeRearDownforce);
    around.read("spray", s.spray);
    v.racing = drive.value("racing", false);
    if (drive.contains("roughness"))
        v.setRoughness(lcd::roadRoughness(drive.at("roughness").get<std::string>()));
}

/// `faces` are from the place the car starts at
std::vector<lcd::Vector3> cornersOf(const Json& faces, const Json& place) {
    std::vector<lcd::Vector3> out;
    const double x = place.at("x"), y = place.at("height"), z = place.at("z");
    const auto at = [](const Json& face, std::size_t i, double from) { return face[i].get<double>() + from; };
    for (const Json& face : faces) {
        const double ax = at(face, 0, x), az = at(face, 1, z), bx = at(face, 2, x), bz = at(face, 3, z);
        const double low = at(face, 4, y), high = at(face, 5, y);
        for (const lcd::Vector3 corner : {lcd::Vector3{ax, low, az},
                                          {bx, low, bz},
                                          {bx, high, bz},
                                          {ax, low, az},
                                          {bx, high, bz},
                                          {ax, high, az}})
            out.push_back(corner);
    }
    return out;
}

std::unique_ptr<lcd::Ground> modelled(const Json& model) {
    std::vector<lcd::GroundLayer> layers;
    for (const Json& from : model) {
        lcd::GroundLayer layer;
        layer.name = "layer " + std::to_string(layers.size());
        const std::string surface = from.at("surface");
        const auto name = std::ranges::find(kSurfaceNames, surface);
        REQUIRE(name != std::end(kSurfaceNames));
        layer.surface = static_cast<lcd::Surface>(name - std::begin(kSurfaceNames));
        for (const Json& face : from.at("faces"))
            for (const std::size_t i : {0u, 1u, 2u, 0u, 2u, 3u}) {
                // As the web version's buffers hold them
                const auto at = face[i].get<std::array<float, 3>>();
                layer.corners.push_back({at[0], at[1], at[2]});
                if (from.value("textured", false))
                    layer.texture.push_back({static_cast<float>(face[i][2].get<double>() / 6.0), at[0]});
            }
        layers.push_back(std::move(layer));
    }
    return std::make_unique<lcd::MeshGround>(layers, lcd::kUsualSurfaces);
}

/// Hashes as fingerprint.hpp does, but shows what it has so far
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

/// The same drive as a trace, when tools/vehicle-reference.ts was run with `--traces`
std::optional<Trace> traceOf(std::string name) {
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

lcd::EnergyCircuit energyCircuitOf(const Json& web) {
    lcd::EnergyCircuit out;
    const auto stretch = [](const Json& where) { return lcd::LapStretch{where["fromM"], where["toM"]}; };
    out.charge = {web["recharge"]["race"], web["recharge"]["practice"], web["recharge"]["timeTrial"]};
    out.slow = web["curves"] == "rev1";
    out.dropRate = web["cutRateWps"];
    for (const Json& one : web["alt1"])
        out.weaker.push_back(stretch(one));
    for (const Json& one : web["bigCut"])
        out.drops.push_back({stretch(one), one["maxW"], one["timeTrialOnly"]});
    for (const Json& one : web["reset"])
        out.returns.push_back({stretch(one), one["timeTrialOnly"]});
    return out;
}

void startEnergy(Vehicle& v, const Json& drive) {
    const Json energy = drive.value("energy", Json::object());
    if (energy.contains("circuit"))
        v.energy.circuit = std::make_shared<const lcd::EnergyCircuit>(energyCircuitOf(energy["circuit"]));
    if (drive.contains("brakingAhead"))
        v.energy.braking = std::make_shared<const lcd::BrakingAhead>(
            drive["brakingAhead"].get<std::vector<float>>(), drive["lap"]["length"].get<double>());
    const std::string session = energy.value("session", "practice");
    v.energy.session = session == "race"        ? lcd::EnergySession::Race
                       : session == "timeTrial" ? lcd::EnergySession::TimeTrial
                                                : lcd::EnergySession::Practice;
    v.energy.overtakeShare = energy.value("share", 1.0);
    if (energy.contains("runUp"))
        v.energy.runUpFrom = energy["runUp"].get<double>();
    if (energy.value("standing", false))
        v.startFromRest();
}

void orderEnergy(Vehicle& v, const Json& energy, double t) {
    const auto in = [t](const Json& span) { return t >= span[0].get<double>() && t < span[1].get<double>(); };
    const auto during = [&](const char* what) {
        const Json spans = energy.value(what, Json::array());
        return std::ranges::any_of(spans, in);
    };
    const bool lowGrip = energy.contains("lowGrip") && in(energy["lowGrip"]);
    v.flapRules.lowGrip = v.energy.lowGrip = lowGrip;
    v.energy.boosts = during("boosts") && v.canBoost();
    v.energy.overtakes = during("overtakes");
    v.energy.moreCharge = energy.contains("more") && in(energy["more"]) ? 500'000.0 : 0.0;
}

void follow(const Json& drive) {
    std::unique_ptr<lcd::Track> track;
    std::unique_ptr<lcd::Ground> ground = std::make_unique<lcd::FlatGround>();
    if (drive.contains("track")) {
        track = std::make_unique<lcd::Track>(lcd::loadTrack(
            kRepository / (drive.at("track") == "pad" ? "test-content/tracks/test_pad/track_data.json"
                                                      : "native/tests/hilly_track.json")));
        ground = std::make_unique<lcd::TrackGround>(*track);
    }
    if (drive.contains("model"))
        ground = modelled(drive.at("model"));
    const std::optional<lcd::Walls> walls =
        drive.contains("walls")
            ? std::optional<lcd::Walls>(std::in_place, cornersOf(drive.at("walls"), drive.at("place")))
            : std::nullopt;
    const lcd::CarData car = carOf(drive.at("car"));
    Vehicle v(car, *ground, car.fitted[0]);
    if (walls)
        v.setWalls(&*walls);
    std::vector<std::array<double, 3>> impacts;
    v.onWallImpact = [&](const lcd::WallImpact& hit) {
        impacts.push_back({hit.speed, hit.place.x, hit.place.z});
    };
    setUp(v, drive);
    if (drive.contains("tyres")) {
        const std::vector<std::string> slots{"soft", "medium", "hard", "intermediate", "wet"};
        const auto slot = std::ranges::find(slots, drive.at("tyres").get<std::string>()) - slots.begin();
        v.fitTyres(car.fitted[static_cast<std::size_t>(slot)]);
    }
    v.setFuel(drive.value("fuel", 0.0));
    v.refit();
    const Json& at = drive.at("place");
    const lcd::GroundPoint place{at.at("x"), at.at("z")};
    const double heading = at.at("heading");
    const double speed = drive.value("at", Json::object()).value("speed", 0.0);
    v.place(place, heading, speed);
    v.state().position.y += drive.value("lift", 0.0);
    if (drive.contains("charge"))
        v.state().drive.battery = drive.at("charge").get<double>() * car.hybrid.value().capacity;

    if (drive.contains("lap")) {
        const Json& lap = drive.at("lap");
        std::vector<lcd::DrsZone> zones;
        for (const Json& zone : lap.at("zones"))
            zones.push_back({std::to_string(zones.size()), zone[0], zone[1], zone[2]});
        std::vector<lcd::LapWindow> straights;
        for (const Json& straight : lap.value("straights", Json::array()))
            straights.push_back({straight[0], straight[1]});
        v.flapRules.setZones(zones, straights);
        v.flapRules.lapLength = lap.at("length");
        v.flapRules.earned = [lap](const lcd::DrsZone& zone) {
            for (const Json& missed : lap.value("missed", Json::array()))
                if (std::to_string(missed.get<int>()) == zone.id)
                    return false;
            return true;
        };
        v.findsLap = [start = place.z, from = lap.at("from").get<double>(),
                      length = lap.at("length").get<double>()](lcd::GroundPoint where) {
            return std::fmod(std::fmod((where.z - start + from) / length, 1.0) + 1.0, 1.0);
        };
    }

    startEnergy(v, drive);

    const Json& names = reference().at("fields");
    std::vector<const Read*> hashed;
    for (const Json& name : names) {
        const auto found = fields().find(name.get<std::string>());
        REQUIRE_MESSAGE(found != fields().end(), name.get<std::string>());
        hashed.push_back(&found->second);
    }
    std::optional<Trace> trace = traceOf(drive.at("name"));
    std::vector<std::size_t> columns;
    if (trace)
        for (const Json& name : names)
            columns.push_back(trace->at(name.get<std::string>()));

    const Json& hashes = drive.at("hashes");
    const int chunk = reference().at("chunk");
    const int steps = static_cast<int>(std::lround(drive.at("seconds").get<double>() / lcd::kVehicleStep));
    Hash hash;
    std::size_t next = 0;
    for (int k = 0; k <= steps; k++) {
        if (k > 0) {
            const double t = (k - 1) * lcd::kVehicleStep;
            if (drive.contains("lap") && drive["lap"].contains("barred"))
                v.flapRules.barred = t >= drive["lap"]["barred"][0].get<double>() &&
                                     t < drive["lap"]["barred"][1].get<double>();
            orderEnergy(v, drive.value("energy", Json::object()), t);
            for (const Json& change : drive.value("modes", Json::array()))
                if (t >= change[0].get<double>())
                    v.setup.energyMode = static_cast<lcd::EnergyMode>(
                        std::ranges::find(lcd::kEnergyModeNames, change[1].get<std::string>()) -
                        lcd::kEnergyModeNames.begin());
            if (drive.contains("again")) {
                const Json& again = drive.at("again");
                if (k - 1 == std::lround(again.at("at").get<double>() / lcd::kVehicleStep))
                    v.place(place, heading, again.at("speed"), again.at("keepTyres"));
            }
            if (drive.contains("automaticFrom") && t >= drive.at("automaticFrom").get<double>())
                v.setup.automaticClutch = true;
            v.step(inputsAt(drive, t));
        }
        if (trace)
            trace->next();
        int wrong = 0;
        for (std::size_t i = 0; i < hashed.size(); i++) {
            const double ours = (*hashed[i])(v);
            hash.add(ours);
            if (trace && !agree(ours, trace->row[columns[i]]) && ++wrong <= 25)
                FAIL_CHECK("step " << k << ", " << names[i].get<std::string>() << ": "
                                   << doctest::toString(ours) << ", not "
                                   << doctest::toString(trace->row[columns[i]]));
        }
        REQUIRE(wrong == 0);
        if (k % chunk == 0 || k == steps)
            REQUIRE_MESSAGE(hash.text() == hashes.at(next++).get<std::string>(), "in the ", chunk,
                            " steps to ", k);
    }
    CHECK(next == hashes.size());

    REQUIRE(impacts.size() == drive.at("impacts").size());
    for (std::size_t i = 0; i < impacts.size(); i++)
        CHECK(impacts[i] == drive.at("impacts")[i].get<std::array<double, 3>>());
}

} // namespace

TEST_CASE("cars drive as in the web version") {
    for (const Json& drive : reference().at("drives")) {
        const std::string name = drive.at("name");
        SUBCASE(name.c_str()) {
            follow(drive);
        }
    }
}
