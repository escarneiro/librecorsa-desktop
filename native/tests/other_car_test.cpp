// What moves on the cars that aren't the player's, against the web's own code (tools/other-car-reference.ts)
#include "content/other_car.hpp"

#include "content/model.hpp"
#include "content/shadow_casters.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <fstream>
#include <numbers>
#include <tuple>

using namespace lcd;
using Json = nlohmann::json;

namespace {

const Json& reference() {
    static const Json all =
        Json::parse(std::ifstream(LCD_REPOSITORY "/native/tests/other_car_reference.json"));
    return all;
}

/// A body with a wheel at each corner, on the ground
struct Made {
    Made() {
        const auto add = [&](const std::string& name, const Vector3& at) {
            Node node;
            node.name = name;
            node.local = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, at.x, at.y, at.z, 1};
            model.nodes.push_back(std::move(node));
        };
        add("BODY", {0.0, 1.0, 0.0});
        add("WHEEL_LF", {0.8, 0.3, 1.2});
        add("WHEEL_RF", {-0.8, 0.3, 1.2});
        add("WHEEL_LR", {0.8, 0.3, -1.2});
        add("WHEEL_RR", {-0.8, 0.3, -1.2});
        rig.emplace(model, 0.0, 540.0, 0.0);
        shared.rig = &*rig;
        shared.wheels = &wheels;
    }
    Model model;
    CarWheels wheels;
    std::optional<CarRig> rig;
    OtherCarModel shared;
};

doctest::Approx near(double value) {
    return doctest::Approx(value).epsilon(1e-11);
}

double number(const Json& of) {
    return of.get<double>();
}

Vector3 vector(const Json& of) {
    return {number(of[0]), number(of[1]), number(of[2])};
}

} // namespace

TEST_CASE("another car: its wheels, lean, brakes and engine go as in the web") {
    const Made made;
    REQUIRE(reference()["drives"].size() == 3);
    int plainer = 0;
    for (const Json& drive : reference()["drives"]) {
        OtherCar car(made.shared);
        for (const Json& frame : drive["frames"]) {
            OtherCarNow now;
            now.speed = number(frame["kmh"]) / 3.6;
            now.brake = number(frame["brake"]);
            now.throttle = number(frame["throttle"]);
            now.steer = number(frame["steer"]);
            if (!frame["wheelRpm"].is_null())
                now.wheelSpeed = number(frame["wheelRpm"]) * 2.0 * std::numbers::pi / 60.0;
            if (!frame["gear"].is_null()) {
                now.gear = frame["gear"].get<int>();
                now.rpm = number(frame["rpm"]);
            }
            car.advance(now, number(frame["dt"]));
            const Json& told = frame["told"];
            CHECK(car.lean()[0] == near(number(told[0])));
            CHECK(car.lean()[1] == near(number(told[1])));
            CHECK(car.turned() == near(number(told[2])));
            const CarReadings read = car.readings(now);
            CHECK(read.gear == told[3].get<int>());
            CHECK(read.rpm == near(number(told[4])));
            for (std::size_t i = 0; i < kWheels; i++)
                CHECK(read.brakeTemps[i] == near(number(told[5 + i])));
            const bool far = car.plainer(number(frame["away"]), number(drive["reachM"]) == 90.0);
            CHECK(far == (told[9].get<int>() == 1));
            plainer += far ? 1 : 0;
        }
    }
    CHECK(plainer > 50);
    CHECK(plainer < 250);
}

TEST_CASE("another car: it throws up the web's water") {
    const Made made;
    const OtherCar car(made.shared);
    int wet = 0;
    int dry = 0;
    for (const Json& drive : reference()["drives"])
        for (const Json& frame : drive["frames"]) {
            OtherCarNow now;
            now.speed = number(frame["kmh"]) / 3.6;
            now.brake = number(frame["brake"]);
            now.pose.position = vector(drive["at"]);
            const Json& q = frame["quaternion"];
            now.pose.orientation = {number(q[0]), number(q[1]), number(q[2]), number(q[3])};
            OtherCar::Around around;
            around.wetness = number(frame["wetness"]);
            around.toPlayer = number(frame["away"]);
            around.lamps.headlights = frame["lamps"].get<bool>();
            const auto water = car.sprays(now, around, number(drive["reachM"]));
            const Json& expected = frame["sprayed"];
            REQUIRE(water.has_value() == !expected.is_null());
            (water ? wet : dry)++;
            if (!water)
                continue;
            for (std::size_t i = 0; i < 4; i++) {
                const Vector3 at = vector(expected[0][i]);
                CHECK(water->tyres[i].x == near(at.x));
                CHECK(water->tyres[i].y == near(at.y));
                CHECK(water->tyres[i].z == near(at.z));
            }
            CHECK(water->ahead.x == near(number(expected[1][0])));
            CHECK(water->speed == near(number(expected[2])));
            CHECK(water->wetness == number(expected[3]));
            CHECK(water->lamps == near(number(expected[4])));
            CHECK(water->onRoad == near(number(expected[5])));
        }
    CHECK(wet > 40);
    CHECK(dry > 40);
}

TEST_CASE("another car: its body leans and its wheels turn, whether or not it was drawn meanwhile") {
    const Made made;
    OtherCar car(made.shared);
    OtherCarNow now;
    now.pose = made.rig->atRest({10.0, 2.0, -5.0}, 0.0);
    now.speed = 0.0;
    now.throttle = 1.0;
    for (int i = 0; i < 100; i++)
        car.advance(now, 0.05);
    const std::vector<Matrix> squats = car.draw(now, {}, 0.05).nodes;
    // The body's node, a metre up, goes back with the nose rising
    CHECK(squats[0][14] == doctest::Approx(-5.0 - std::sin(0.008)));
    CHECK(squats[0][13] == doctest::Approx(2.0 + std::cos(0.008)));
    now.throttle = 0.0;
    now.brake = 1.0;
    now.steer = 0.5;
    for (int i = 0; i < 100; i++)
        car.advance(now, 0.05);
    const std::vector<Matrix> dives = car.draw(now, {}, 0.05).nodes;
    CHECK(dives[0][14] > -5.0 + 0.011);
    // Turning left it leans to the right, which is -x
    CHECK(dives[0][12] == doctest::Approx(10.0 - std::sin(0.02)).epsilon(1e-5));
    // A little of the pedal is braking already
    now.brake = 0.21;
    now.steer = 0.0;
    for (int i = 0; i < 100; i++)
        car.advance(now, 0.05);
    CHECK(car.lean()[0] == doctest::Approx(0.012));
    // Its wheels stay on the road
    CHECK(dives[1][12] == doctest::Approx(10.8));
    CHECK(dives[1][13] == doctest::Approx(2.3));
    CHECK(dives[1][14] == doctest::Approx(-3.8));

    // A quarter turn in one frame that wasn't drawn
    now.wheelSpeed = std::numbers::pi / 2.0;
    car.advance(now, 1.0);
    CHECK(car.turned() == doctest::Approx(std::numbers::pi / 2.0));
}

TEST_CASE("another car: it is plainer from a distance, and whole again a little nearer") {
    const Made made;
    for (const auto& [low, within, beyond] : {std::tuple{false, 42.0, 48.0}, std::tuple{true, 8.0, 12.0}}) {
        OtherCar car(made.shared);
        CHECK_FALSE(car.plainer(beyond - 0.1, low));
        CHECK(car.plainer(beyond, low));
        CHECK(car.plainer(within + 0.1, low));
        CHECK_FALSE(car.plainer(within, low));
        CHECK_FALSE(car.plainer(beyond - 0.1, low));
    }
}

TEST_CASE("another car: the glare of its headlamps is seen from before it") {
    const Model model = loadModel(
        LCD_REPOSITORY "/test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/bonneville-58.glb");
    const CarWheels wheels;
    const CarRig rig(model, 0.0, 540.0, 0.0);
    const Headlamps headlamps(model, rig.lamps(), "road", 0.0, 0.0);
    OtherCarModel shared;
    shared.rig = &rig;
    shared.wheels = &wheels;
    shared.headlamps = &headlamps;
    OtherCar car(shared);
    OtherCarNow now;
    now.pose = rig.atRest({}, 0.0);
    OtherCar::Around around;
    const auto seen = [&](double z) {
        car.draw(now, around, 0.02);
        return car.flares(now, around, {0.0, 1.2, z}, 0.02).size();
    };
    const std::size_t dark = seen(30.0);
    around.lamps.headlights = true;
    CHECK(seen(30.0) > dark);
    CHECK(car.roadBeam(now, around).has_value());
    CHECK(car.roadLamps(now, around).size() >= 2);
    around.lamps.headlights = false;
    CHECK_FALSE(car.roadBeam(now, around).has_value());
    now.flashes = true;
    CHECK(car.roadBeam(now, around).has_value());
}

TEST_CASE("another car: its tyres are laid on the road from nearby only, and stay so a little farther off") {
    Model model = loadModel(
        LCD_REPOSITORY "/test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/bonneville-58.glb");
    CarWheels wheels(model);
    const CarRig rig(model, 0.0, 540.0, 0.0);
    OtherCarModel shared;
    shared.rig = &rig;
    shared.wheels = &wheels;
    OtherCar car(shared);
    FlatGround ground;
    OtherCarNow now;
    now.pose = rig.atRest({}, 0.0);
    const TyreSeating::Wheels seated = rig.seatedWheels(wheels.tyres());
    for (std::size_t i = 0; i < kWheels; i++) {
        REQUIRE(seated[i]);
        TyreStand stand;
        stand.hub = seated[i]->centre;
        stand.foot = {stand.hub.x, 0.0, stand.hub.z};
        stand.radius = wheels.tyres()[i]->radius;
        stand.pressed = 0.01;
        stand.onRoad = true;
        now.pose.wheels[i].stand = stand;
        now.pose.wheels[i].road = 0.0;
    }
    OtherCar::Around around;
    around.ground = &ground;
    const auto laid = [&](double away) {
        around.toPlayer = away;
        const OtherCar::Drawn drawn = car.draw(now, around, 0.02);
        CHECK(drawn.nodes.size() == model.nodes.size());
        CHECK(drawn.patches.size() == drawn.tyres.size());
        return drawn.tyres.size();
    };
    CHECK(laid(17.0) == 0);
    CHECK(laid(14.9) == 4);
    CHECK(laid(17.0) == 4);
    CHECK(laid(18.1) == 0);
    CHECK(laid(15.1) == 0);
    around.ground = nullptr;
    CHECK(laid(5.0) == 0);
}

TEST_CASE("other cars: each has its own water to throw up, of all that is in the air") {
    int asked = 0;
    TyreSpray spray([&] { return asked++ % 7 / 7.0; });
    TyreSpray::Car car;
    car.speed = 50.0;
    car.wetness = 1.0;
    std::array<TyreSpray::Due, 3> due;
    // So little time that it takes several frames to make up one puff behind a car
    for (int frame = 0; frame < 3; frame++) {
        for (TyreSpray::Due& each : due)
            spray.throwUp(0.004, car, 2.0, each);
        spray.advance(0.004, nullptr, {});
        CHECK(spray.seen().empty());
    }
    for (TyreSpray::Due& each : due) {
        CHECK(each.rear == doctest::Approx(0.96));
        spray.throwUp(0.004, car, 2.0, each);
    }
    spray.advance(0.004, nullptr, {});
    CHECK(spray.seen().size() == 3);
    // Beside the front tyres and in the plume too, in time
    for (int frame = 0; frame < 2; frame++)
        for (TyreSpray::Due& each : due) {
            spray.throwUp(0.004, car, 2.0, each);
            CHECK(each.front > 0.0);
        }
    spray.advance(0.004, nullptr, {});
    // A second one behind each, and one of each plume
    CHECK(spray.seen().size() == 6);
}
