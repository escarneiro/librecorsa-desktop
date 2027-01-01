// How this version's cars are told to physics V4 (`CarData::v4Registration`), against what upstream's
// `serializeCarConfigEnvelopeJson` writes for them: the models by their envelope
// (tests/v4_cars_reference.json), a changed car by its physics file on its model
// (tests/v4_mod_envelopes_reference.json, from `tools/v4-mod-envelopes-reference.ts`).
// LCD_V4_MOD_ENVELOPES=FILE compares another set (the tool with MODS=...), such as the player's own cars.
// Each is then spawned on V4 and driven a little.
#include "content/car_file.hpp"
#include "tests/v4_reference.hpp"
#include "v4/spawn.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

namespace {

using namespace lcd;
using namespace lcd::v4test;

/// Upstream's flat world ground: level road at 0, in no layer
class LevelRoad : public Ground {
public:
    bool at(GroundPoint /*place*/, double from, GroundHit& hit) override {
        if (0.0 > from)
            return false;
        hit.height = 0.0;
        hit.normal = {0.0, 1.0, 0.0};
        hit.surface = Surface::Road;
        hit.traits = kUsualSurfaces[Surface::Road];
        hit.grip = hit.traits.grip;
        hit.layer = 65535; // upstream's LAYER_NONE
        return true;
    }
    bool smooth() const override { return true; }
};

/// Spawned by the world's way and driven 4 s at full throttle, then braked: it must stay on its wheels and
/// finite
void drives(const std::string& registration) {
    LevelRoad road;
    v4::SpawnInputs inputs;
    inputs.car = v4::readRegisteredCar(Json::parse(registration));
    inputs.tyres.compound = v4::CompoundSlot::Soft;
    v4::VehiclePhysics car = v4::spawnCar(inputs, road).vehicle;
    car.autoShift = true;
    car.autoClutch = true;
    for (int i = 0; i < 3000; ++i) {
        v4::VehicleInputs hands;
        hands.throttle = i < 2000 ? 1.0 : 0.0;
        hands.brake = i < 2000 ? 0.0 : 1.0;
        car.step(0.002, hands, v4::VehicleEnv::onGround(road));
        car.ffbSubframeLen = 0;
    }
    CHECK(std::isfinite(car.position.x));
    CHECK(std::isfinite(std::hypot(car.velocity.x, car.velocity.z)));
    CHECK(car.position.y > -0.5);
    CHECK(car.position.y < 2.0);
    CHECK(std::hypot(car.position.x, car.position.z) > 20.0);
}

} // namespace

TEST_CASE("physics V4: the models are registered by upstream's envelopes") {
    const Json cars = readReference("v4_cars_reference.json").at("cars");
    for (const auto& [id, envelope] : cars.items()) {
        CAPTURE(id);
        const CarData car = ownCar(id);
        REQUIRE(car.v4Registration != nullptr);
        CHECK(Json::parse(*car.v4Registration) == envelope);
        drives(*car.v4Registration);
    }
}

TEST_CASE("physics V4: a changed car is registered as upstream registers it") {
    const char* other = std::getenv("LCD_V4_MOD_ENVELOPES");
    Json all;
    if (other != nullptr) {
        std::ifstream in(other);
        REQUIRE(in);
        all = Json::parse(in);
    } else {
        all = readReference("v4_mod_envelopes_reference.json");
    }
    REQUIRE(!all.at("cars").empty());
    for (const auto& [id, entry] : all.at("cars").items()) {
        CAPTURE(id);
        const CarData car =
            changedCar(entry.at("base").get<std::string>(), entry.at("physics").get<std::string>());
        REQUIRE(car.v4Registration != nullptr);
        const Json ours = Json::parse(*car.v4Registration);
        CHECK(ours.at("garage") == entry.at("envelope").at("garage"));
        CHECK(ours.at("fuel") == entry.at("envelope").at("fuel"));
        CHECK(ours.value("tyreConstruction", Json()) ==
              entry.at("envelope").value("tyreConstruction", Json()));
        CHECK_FALSE(ours.contains("carId"));
        CHECK(Json::diff(ours.at("config"), entry.at("envelope").at("config")).dump() == "[]");
        drives(*car.v4Registration);
    }
}

TEST_CASE("physics V4: a changed car keeps its model's toe and differential in its garage tables") {
    // A physics file can't change the toe (nor can upstream's): the LC-LMDH's and the LC25's are their
    // model's
    const std::string physics = R"({"format": 1, "profile": {"steerRatio": 11}})";
    for (const char* model : {"lc-lmdh", "lc25"}) {
        CAPTURE(model);
        REQUIRE(physicsFileProblems(model, physics).empty());
        const CarData car = changedCar(model, physics);
        REQUIRE(car.v4Registration != nullptr);
        const Json ours = Json::parse(*car.v4Registration);
        const Json envelope = readReference("v4_cars_reference.json").at("cars").at(model);
        CHECK(ours.at("garage") == envelope.at("garage"));
        CHECK(ours.value("tyreConstruction", Json()) ==
              (std::string(model) == "lc25" ? Json("f1Slick") : Json()));
    }
}
