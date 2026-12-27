#include "content/tyre_look.hpp"
#include "content/tyre_seating.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <fstream>

namespace {

using Json = nlohmann::json;
using lcd::Vector3;

Vector3 vector(const Json& j) {
    return {j[0], j[1], j[2]};
}

/// tools/tyre-seating-reference.ts's: a leaning plane with steps across it, that ends somewhere
class SteppedRoad : public lcd::Ground {
public:
    explicit SteppedRoad(const Json& road) : road_(road) {}

    bool at(lcd::GroundPoint place, double from, lcd::GroundHit& hit) override {
        const auto n = [&](const char* key) { return road_[key].get<double>(); };
        const double t = place.x * std::cos(n("heading")) + place.z * std::sin(n("heading")) + n("offset");
        if (!road_["hasGround"].get<bool>() || t > n("end"))
            return false;
        const bool raised = std::fmod(std::floor(t / n("wide")), 2.0) == 0.0;
        const double height =
            n("height") + n("alongX") * place.x + n("alongZ") * place.z + (raised ? n("step") : 0.0);
        if (height > from)
            return false;
        hit.height = height;
        hit.normal = vector(road_["normal"]);
        return true;
    }

private:
    const Json& road_;
};

/// @param within more for what comes from a root or an arc cosine: close to nothing they make rounding larger
bool same(double a, double b, double within = 1e-9) {
    return std::abs(a - b) < within * std::max(1.0, std::abs(b));
}

template <typename Numbers> bool same(const Numbers& ours, const Json& theirs, double within = 1e-9) {
    if (ours.size() != theirs.size())
        return false;
    for (std::size_t i = 0; i < ours.size(); i++)
        if (!same(ours[i], theirs[i].template get<double>(), within))
            return false;
    return true;
}

lcd::TyreSeating::Wheels wheelsOf(const Json& from) {
    lcd::TyreSeating::Wheels out;
    for (std::size_t i = 0; i < lcd::kWheels; i++) {
        const Json& w = from[i];
        out[i] = {.centre = {w["x"], 0.3, w["z"]},
                  .frame = w["frame"].get<lcd::Matrix>(),
                  .tyre = {.at = {},
                           .radius = w["radius"],
                           .halfWidth = w["halfWidth"],
                           .bead = w["section"][0],
                           .shoulder = w["section"][1],
                           .crown = w["section"][2]}};
    }
    return out;
}

lcd::CarPose poseOf(const Json& picture) {
    lcd::CarPose car;
    car.position = vector(picture["position"]);
    const Json& q = picture["turn"];
    car.orientation = {q[0], q[1], q[2], q[3]};
    const double lead = picture["lead"];
    for (std::size_t i = 0; i < lcd::kWheels; i++) {
        const Json& t = picture["tyres"][i];
        lcd::TyreStand stand{.hub = vector(t["hub"]),
                             .hubSpeed = t["hubSpeed"],
                             .foot = vector(t["foot"]),
                             .radius = t["radius"],
                             .pressed = t["pressed"],
                             .onRoad = t["onRoad"],
                             .pulledAlong = t["along"],
                             .pulledSideways = t["sideways"],
                             .spinSpeed = t["spinSpeed"]};
        stand.hub.y += stand.hubSpeed * lead;
        car.wheels[i].steer = picture["drawn"][i]["steer"];
        car.wheels[i].spin = picture["drawn"][i]["spin"];
        car.wheels[i].stand = stand;
    }
    return car;
}

Json reference() {
    std::ifstream file(LCD_REPOSITORY "/native/tests/tyre_seating_reference.json");
    REQUIRE(file);
    return Json::parse(file);
}

TEST_CASE("a car's tyres are seated and shaped as the web version does") {
    std::size_t patches = 0;
    std::size_t steps = 0;
    const Json cars = reference();
    REQUIRE(cars.size() == 50);
    for (std::size_t c = 0; c < cars.size(); c++) {
        CAPTURE(c);
        const Json& car = cars[c];
        SteppedRoad road(car["road"]);
        lcd::TyreSeating seating(wheelsOf(car["wheels"]));
        // At the wheels' own places, as the reference's cars have no middle
        for (std::size_t p = 0; p < car["pictures"].size(); p++) {
            CAPTURE(p);
            const Json& picture = car["pictures"][p];
            const lcd::CarPose pose = poseOf(picture);
            const auto seated = seating.seat(pose, 0.0, road, picture["seconds"]);
            const double up = std::max(0.5, rotated({0.0, 1.0, 0.0}, pose.orientation).y);
            for (std::size_t i = 0; i < lcd::kWheels; i++) {
                CAPTURE(i);
                const Json& drawn = picture["drawn"][i];
                const Json& wheel = car["wheels"][i];
                const double under =
                    pose.position.y + rotated({wheel["x"], 0.0, wheel["z"]}, pose.orientation).y;
                CHECK(same((seated.car.wheels[i].hubHeight - under) / up, drawn["hub"].get<double>()));
                REQUIRE(seated.shapes[i]);
                const lcd::TyreShape& shape = *seated.shapes[i];
                CHECK(same(shape.turn, drawn["turn"]));
                CHECK(same(shape.section, drawn["section"], 1e-5));
                CHECK(same(shape.lean, drawn["lean"]));
                CHECK(same(shape.road, drawn["road"]));
                CHECK(same(shape.acrossBelow, drawn["across"][0]));
                CHECK(same(shape.acrossAbove, drawn["across"][1]));
                CHECK(same(shape.acrossEnds, drawn["across"][2]));
                CHECK(same(shape.alongBelow, drawn["along"][0]));
                CHECK(same(shape.alongAbove, drawn["along"][1]));
                CHECK(same(shape.alongEnds, drawn["along"][2]));
                steps +=
                    std::abs(shape.acrossEnds[1]) > 0.006 || std::abs(shape.alongEnds[1]) > 0.006 ? 1U : 0U;
                CHECK(seated.patches[i].has_value() == !drawn["patch"].is_null());
                if (!seated.patches[i] || drawn["patch"].is_null())
                    continue;
                patches++;
                // The web's quad: x along the wheel, y across it, and 12 mm over the road, which the renderer
                // adds here
                const lcd::TyrePatch& patch = *seated.patches[i];
                const lcd::Matrix ours = lcd::multiply(
                    lcd::inverted(lcd::placement(pose.position, pose.orientation)), patch.place);
                const auto theirs = drawn["patch"]["place"].get<lcd::Matrix>();
                const auto near = [](const Vector3& a, const Vector3& b, double within = 1e-9) {
                    return distance(a, b) < within;
                };
                CHECK(near(lcd::column(ours, 2) * patch.along, lcd::column(theirs, 0), 1e-5));
                CHECK(near(lcd::column(ours, 0) * patch.across, lcd::column(theirs, 1)));
                CHECK(near(lcd::column(ours, 1), lcd::column(theirs, 2)));
                CHECK(near(lcd::column(ours, 3) + lcd::column(ours, 1) * 0.012, lcd::column(theirs, 3)));
                CHECK(same(0.5 * patch.darkness, drawn["patch"]["darkness"].get<double>()));
            }
        }
    }
    CHECK(patches > 300);
    CHECK(steps > 40);
}

TEST_CASE("a car without its physics keeps its wheels where they are") {
    const Json cars = reference();
    lcd::TyreSeating seating(wheelsOf(cars[1]["wheels"]));
    lcd::CarPose car = poseOf(cars[1]["pictures"][0]);
    for (std::size_t i = 0; i < lcd::kWheels; i++) {
        car.wheels[i].hubHeight = 0.3 + 0.01 * static_cast<double>(i);
        car.wheels[i].stand.reset();
    }
    lcd::FlatGround ground;
    const auto seated = seating.seat(car, 0.0, ground, 0.01);
    for (std::size_t i = 0; i < lcd::kWheels; i++) {
        CHECK(seated.car.wheels[i].hubHeight == car.wheels[i].hubHeight);
        CHECK_FALSE(seated.shapes[i]);
        CHECK_FALSE(seated.patches[i]);
    }
}

TEST_CASE("a tyre shows what the drive did to it") {
    lcd::TyreReading tyre;
    tyre.wearPct = 35.0;
    tyre.temp = 120.0;
    tyre.graining = 0.25;
    tyre.blistering = 1.5;
    tyre.dirt = 0.75;
    const lcd::TyreLook look = lcd::tyreLookOf(tyre);
    CHECK(look.worn == 0.5);
    CHECK(look.hot == 0.5);
    CHECK(look.grained == 0.25);
    CHECK(look.blistered == 1.0);
    CHECK(look.pickedUp == 0.75);
    tyre.temp = 90.0;
    tyre.wearPct = 90.0;
    CHECK(lcd::tyreLookOf(tyre).hot == 0.0);
    CHECK(lcd::tyreLookOf(tyre).worn == 1.0);
}

} // namespace
