// Physics V4's car against upstream's Rust (`lc-sim`, revision 10): its data read as the Rust reads it, and
// its drives (tests/v4_drives_reference.json)
#include "tests/v4_reference.hpp"
#include "v4/body_outline.hpp"
#include "v4/car_config.hpp"
#include "v4/kinematics.hpp"

#include <cmath>

namespace {

using namespace lcd;
using namespace lcd::v4test;

const Json& cars() {
    static const Json all = readReference("v4_cars_reference.json");
    return all;
}

} // namespace

TEST_CASE("physics V4: every car's data reads as the Rust reads it") {
    int n = 0;
    for (const auto& [id, envelope] : cars()["cars"].items()) {
        CAPTURE(id);
        v4::CarPhysicsConfig c;
        CHECK_NOTHROW(c = v4::readCarConfig(envelope["config"]));
        CHECK(c.screenName == envelope["config"]["screenName"].get<std::string>());
        CHECK(c.tyreCompounds.size() == envelope["config"]["tyreCompounds"].size());
        CHECK(c.gearbox.ratios.size() == envelope["config"]["gearbox"]["ratios"].size());
        ++n;
    }
    CHECK(n == 8);
}

TEST_CASE("physics V4: the wishbone's table and each car's outline hold together") {
    for (const bool front : {true, false}) {
        for (const auto geometry : {v4::KinematicsGeometry::F1, v4::KinematicsGeometry::Gt3}) {
            CAPTURE(front);
            const v4::DoubleWishboneHardpoints hp = v4::buildDoubleWishboneHardpoints(
                std::nullopt, front, std::nullopt, {geometry, {}, {}, false});
            CHECK(std::isfinite(hp.rackTravelPerSteerRad));
            v4::CornerKinematicsState left, right;
            v4::solveCornerKinematics3d(hp, 0.02, 0.1, true, 0.33, left);
            v4::solveCornerKinematics3d(hp, 0.02, -0.1, false, 0.33, right);
            // Mirror images: the left wheel turned one way is the right one turned the other
            CHECK(left.wheelSteerRad == doctest::Approx(-right.wheelSteerRad));
            CHECK(left.uprightCamberRad == doctest::Approx(right.uprightCamberRad));
            // The rack's ratio is measured so that a small steer turns the wheel by as much
            v4::solveCornerKinematics3d(hp, 0.0, 0.001, true, 0.33, left);
            CHECK(left.wheelSteerRad == doctest::Approx(0.001).epsilon(0.05));
        }
    }
    for (const auto& [id, envelope] : cars()["cars"].items()) {
        CAPTURE(id);
        const v4::CarPhysicsConfig c = v4::readCarConfig(envelope["config"]);
        const auto box = v4::contactBoxOfConfig(c, std::nullopt);
        REQUIRE(box.has_value());
        CHECK(box->halfLengthM > 1.5);
        CHECK(box->halfWidthM > 0.8);
        CHECK(box->reachM > box->halfLengthM);
    }
}
