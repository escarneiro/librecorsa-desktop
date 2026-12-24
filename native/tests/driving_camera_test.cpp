#include "content/car_rig.hpp"
#include "sim/driving_camera.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace {

using namespace lcd;
using Json = nlohmann::json;

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(LCD_REPOSITORY "/native/tests/driving_camera_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

Vector3 vector(const Json& j, std::size_t from = 0) {
    return {j[from], j[from + 1], j[from + 2]};
}

Quaternion turn(const Json& j, std::size_t from = 0) {
    return {j[from], j[from + 1], j[from + 2], j[from + 3]};
}

DrivingView viewOf(const std::string& name) {
    const auto view = drivingViewNamed(name);
    REQUIRE(view);
    return *view;
}

Model carWith(const Json& cameras, bool driver) {
    Model model;
    const auto add = [&](const char* name, const std::string& extras) {
        model.nodes.push_back(
            {name, placement({}, {}), std::nullopt, {}, std::nullopt, extras, false, std::nullopt});
    };
    add("CAR", Json{{"cameras", cameras}}.dump());
    if (driver)
        add("DRIVER", "");
    return model;
}

} // namespace

TEST_CASE("the views on a car are where the web version has them") {
    REQUIRE(reference().at("cars").size() == 40);
    int own = 0;
    int without = 0;
    for (const Json& car : reference().at("cars")) {
        const CarRig rig(carWith(car["cameras"], car["driver"]), car["drop"]);
        own += car["cameras"].contains("shoulder") && car["driver"];
        without += !car["driver"].get<bool>();
        for (const auto& [name, theirs] : car["eyes"].items()) {
            CAPTURE(name);
            const CarEye* eye = rig.eye(viewOf(name));
            REQUIRE(eye);
            CHECK(distance(eye->position, vector(theirs)) < 1e-12);
            CHECK(std::abs(eye->pitch - theirs[3].get<double>()) < 1e-12);
            CHECK(std::abs(eye->fieldOfViewDeg - theirs[4].get<double>()) < 1e-9);
        }
        // Outside the car, and no body to put it on
        for (const DrivingView view :
             {DrivingView::Chase, DrivingView::Helicopter, DrivingView::Around, DrivingView::Hood})
            CHECK(rig.eye(view) == nullptr);
    }
    CHECK(own > 3);
    CHECK(without > 10);
}

TEST_CASE("every view's camera goes where the web version's does, shaken as it is") {
    const auto modes = reference().at("modes").get<std::vector<std::string>>();
    REQUIRE(modes.size() == 10);
    std::map<std::string, double> most;
    double worst = 0.0;
    for (const Json& drive : reference().at("drives")) {
        const Json& car = reference().at("cars")[drive["car"].get<std::size_t>()];
        std::map<DrivingView, CarEye> eyes;
        for (const auto& [name, e] : car["eyes"].items())
            eyes[viewOf(name)] = {vector(e), e[3], e[4]};
        const Json& w = drive["wanted"];
        const CameraFeel wanted{.widening = w["speedFov"], .shake = w["shake"], .outside = w["outside"]};
        // Not halfway between the axles, which the camera makes up for
        const CarShape shape{drive["wheelbase"], drive["gravityHeight"], 0.2};
        for (auto& [view, eye] : eyes)
            eye.position.z -= shape.middle;
        std::vector<DrivingCamera> cameras(modes.size() + 1);
        for (const Json& f : drive["frames"]) {
            CarPose pose;
            pose.position = vector(f["position"]);
            pose.orientation = turn(f["turn"]);
            pose.velocity = vector(f["velocity"]);
            pose.longitudinalG = f["g"][0];
            pose.lateralG = f["g"][1];
            pose.verticalG = f["g"][2];
            const DrivingCamera::Road road{
                f["travels"].get<std::array<double, 4>>(), {f["kerb"][0], f["kerb"][1]}, f["kmh"]};
            for (std::size_t i = 0; i < cameras.size(); i++) {
                const std::string name = i < modes.size() ? modes[i] : f["roaming"].get<std::string>();
                CAPTURE(name);
                const DrivingView view = viewOf(name);
                const ViewTraits& traits = traitsOf(view);
                CameraFeelNow feel;
                if (traits.onCar || traits.chases)
                    feel = cameraFeelNow(wanted, traits.onCar, road.kmh);
                if (f["reset"])
                    cameras[i].reset();
                const auto eye = eyes.find(view);
                const DrivingCamera::View got = cameras[i].update(
                    f["dt"], view, eye == eyes.end() ? nullptr : &eye->second, pose, shape, road, feel);
                const Json& theirs = f["seen"][i];
                const Quaternion q = turn(theirs, 3);
                const double off = std::max({distance(got.place.position, vector(theirs)),
                                             distance(got.place.looking, rotated({0.0, 0.0, -1.0}, q)),
                                             distance(got.place.up, rotated({0.0, 1.0, 0.0}, q)),
                                             std::abs(got.fieldOfViewDeg - theirs[7].get<double>())});
                CHECK(off < 1e-8);
                worst = std::max(worst, off);
                // How far the shake moved it from its place on the car
                if (eye != eyes.end()) {
                    const Vector3 still =
                        cameraOnCar(eye->second.position + Vector3{0.0, 0.0, shape.middle}, 0.0, pose, {})
                            .position;
                    most[name] = std::max(most[name], distance(got.place.position, still));
                }
            }
        }
    }
    MESSAGE("at most " << worst << " away");
    CHECK(most["cockpit"] > 0.001);
    CHECK(most["dash"] > 0.004);
}

TEST_CASE("the camera key and a closed cabin's exposure are the web version's") {
    for (const Json& e : reference().at("exposures")) {
        CHECK(cabinExposure(viewOf(e["mode"]), true) == e["closed"].get<double>());
        CHECK(cabinExposure(viewOf(e["mode"]), false) == e["open"].get<double>());
    }
    // Its round, with the port's own views in between
    for (const auto& [from, to] : reference().at("after").items()) {
        CAPTURE(from);
        DrivingView next = viewAfter(viewOf(from));
        while (next == DrivingView::Hood || next == DrivingView::Bumper || next == DrivingView::Around)
            next = viewAfter(next);
        CHECK(traitsOf(next).name == to.get<std::string>());
    }
    for (std::size_t i = 0; i < kDrivingViews; i++) {
        const auto view = static_cast<DrivingView>(i);
        CHECK(drivingViewNamed(traitsOf(view).name) == view);
    }
    CHECK_FALSE(drivingViewNamed("tv_side"));
}

TEST_CASE("a held camera stays still in a pause") {
    DrivingCamera camera;
    const CarEye eye{{0.3, 1.0, 0.0}, 0.0, 60.0};
    CarPose car;
    const DrivingCamera::Road road{{3.0, 1.0, -4.0, 2.0}, {true, false}, 200.0};
    const CameraFeelNow feel{.shake = 1.0};
    const auto at = [&](double seconds) {
        return camera.update(seconds, DrivingView::Dash, &eye, car, {}, road, feel).place.position;
    };
    at(0.016);
    const Vector3 there = at(0.016);
    CHECK(at(0.0) == there);
    CHECK(at(0.0) == there);
    CHECK(at(0.016) != there);
}
