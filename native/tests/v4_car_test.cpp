// Physics V4's car against upstream's Rust (`lc-sim`, revision 10): its data read as the Rust reads it, and
// its drives (tests/v4_drives_reference.json)
#include "tests/v4_reference.hpp"
#include "v4/aero_map.hpp"
#include "v4/body_outline.hpp"
#include "v4/car_config.hpp"
#include "v4/driveline.hpp"
#include "v4/kinematics.hpp"
#include "v4/suspension.hpp"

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

TEST_CASE("physics V4: the air's map, the V4 axle and the driveline hold together") {
    for (const auto& [id, envelope] : cars()["cars"].items()) {
        CAPTURE(id);
        const v4::CarPhysicsConfig c = v4::readCarConfig(envelope["config"]);
        const v4::AeroMap4D map = v4::AeroMap4D::fromConfig(c);
        // On a node the map gives its own sample, rounded to a float
        const double rf = map.rhFront.at(7), rr = map.rhRear.at(9), yaw = map.yaw.at(2),
                     roll = map.roll.at(3);
        const v4::AeroSample4D exact = map.evaluateExact(rf, rr, yaw, roll);
        const v4::AeroSample4D read = map.sample(rf, rr, yaw, roll);
        CHECK(read.clAFront == doctest::Approx(static_cast<float>(exact.clAFront)).epsilon(1e-9));
        CHECK(read.cdA == doctest::Approx(static_cast<float>(exact.cdA)).epsilon(1e-9));
        CHECK(read.clARear + read.clAFront > 0.0); // downforce, counted positive as the data does
    }
    for (const bool front : {true, false}) {
        CAPTURE(front);
        const v4::DoubleWishboneHardpoints hp = v4::buildDoubleWishboneHardpoints(
            std::nullopt, front, std::nullopt, {v4::KinematicsGeometry::Gt3, {}, {}, false});
        const v4::AxleV4 axle(hp, front, 0.0);
        REQUIRE(axle.wishbone() != nullptr);
        v4::AxleKinematicsState st;
        axle.solveAxle({0.02, 0.02}, 0.0, 1.6, {0.33, 0.33}, st);
        CHECK(st.left.uprightCamberRad == doctest::Approx(st.right.uprightCamberRad));
        CHECK(st.left.wheelSteerRad == doctest::Approx(-st.right.wheelSteerRad));
        CHECK(std::fabs(st.rollCentreLatOffsetM) < 1e-9);
    }
    const v4::DrivelineV4Params p = v4::DrivelineV4Params::forCar(0.2, 1300.0, 1.2, std::nullopt);
    const v4::SalisburyDiff diff = p.salisbury(50.0, 0.3, 0.5, 2.0, 45.0, 45.0);
    v4::DrivelineV4State st;
    v4::DrivelineV4Input in;
    in.h = 0.0005;
    in.omegaEng = 300.0;
    in.ratio = 10.0;
    in.clutchCapNm = 800.0;
    in.driven = {2, 3};
    in.wheelOmega = {30.0, 30.0, 30.0, 30.0};
    in.wheelFree = in.wheelOmega;
    in.wheelInertia = {1.2, 1.2, 1.2, 1.2};
    v4::DrivelineV4Output out;
    for (int k = 0; k < 200; ++k) {
        out = v4::solveDrivelineV4(p, st, in, diff);
        in.omegaEng = out.omegaEng;
        in.wheelOmega = in.wheelFree = out.wheelOmega;
    }
    // Engine at the wheels' speed through the gear and nothing pushing: all of it turns on as it was
    CHECK(out.omegaEng == doctest::Approx(300.0));
    CHECK(out.wheelOmega[2] == doctest::Approx(30.0));
    CHECK(st.mode == v4::DiffMode::Locked);
}
