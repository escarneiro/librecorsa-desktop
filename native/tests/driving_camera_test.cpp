#include "content/car_rig.hpp"
#include "content/track_file.hpp"
#include "sim/driver_seat.hpp"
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

SeatShift shiftIn(const Json& j) {
    return {.forwards = j.value("fwd", 0.0),
            .up = j.value("up", 0.0),
            .right = j.value("right", 0.0),
            .tilt = j.value("tiltDeg", 0.0),
            .wider = j.value("fovDeg", 0.0)};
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
        const CarRig rig(carWith(car["cameras"], car["driver"]), car["drop"].get<double>());
        own += car["cameras"].contains("shoulder") && car["driver"];
        without += !car["driver"].get<bool>();
        const CarSeat seat{shiftIn(car["seat"]["cockpit"]), shiftIn(car["seat"]["dash"])};
        CHECK(seat.cockpit == keptShift(seat.cockpit));
        CHECK_FALSE(seat.cockpit == SeatShift{});
        for (const char* whose : {"eyes", "seated"}) {
            const bool seated = whose[0] == 's';
            REQUIRE(car[whose].size() == 5);
            for (const auto& [name, theirs] : car[whose].items()) {
                CAPTURE(name);
                CAPTURE(seated);
                const DrivingView view = viewOf(name);
                const CarEye* cars = rig.eye(view);
                REQUIRE(cars);
                const CarEye eye = seatedEye(*cars, view, seated ? seat : CarSeat{},
                                             seated ? car["wider"].get<double>() : 0.0);
                CHECK(distance(eye.position, vector(theirs)) < 1e-12);
                CHECK(std::abs(eye.pitch - theirs[3].get<double>()) < 1e-12);
                CHECK(std::abs(eye.fieldOfViewDeg - theirs[4].get<double>()) < 1e-9);
            }
        }
        // Outside the car, and no body to put it on
        for (const DrivingView view :
             {DrivingView::Chase, DrivingView::Helicopter, DrivingView::Around, DrivingView::Hood})
            CHECK(rig.eye(view) == nullptr);
    }
    CHECK(own > 3);
    CHECK(without > 10);
}

TEST_CASE("a seat moves by the web version's steps, within its limits") {
    int ends = 0;
    REQUIRE(reference().at("moved").size() == 30);
    for (const Json& steps : reference().at("moved")) {
        CarSeat seat;
        for (const Json& s : steps) {
            SeatShift* shift = shiftOf(seat, viewOf(s[0]));
            REQUIRE(shift);
            *shift = s[1].is_null() ? SeatShift{} : shiftedBy(*shift, shiftIn(s[1]));
            CHECK(*shift == shiftIn(s[2]));
            ends +=
                std::abs(shift->up) == 0.3 || std::abs(shift->tilt) == 20.0 || std::abs(shift->wider) == 30.0;
        }
    }
    CHECK(ends > 20);
    CarSeat seat;
    CHECK(shiftOf(seat, DrivingView::Hood) == nullptr);
    CHECK(shiftOf(seat, DrivingView::Shoulder) == nullptr);
}

TEST_CASE("every view's camera goes where the web version's does, shaken as it is") {
    REQUIRE(reference().at("drives").size() == 12);
    const Track track(loadTrack(LCD_REPOSITORY "/test-content/tracks/test_pad/track_data.json"));
    std::map<std::string, double> most;
    double mostMoved = 0.0;
    double worst = 0.0;
    int bobs = 0;
    for (const Json& drive : reference().at("drives")) {
        const Json& car = reference().at("cars")[drive["car"].get<std::size_t>()];
        const auto modes = drive["modes"].get<std::vector<std::string>>();
        REQUIRE(modes.size() >= 3);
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
        for (DrivingCamera& camera : cameras)
            camera.setStations(TracksideStations(track));
        double time = 0.0;
        for (const Json& f : drive["frames"]) {
            time += f["dt"].get<double>();
            CarPose pose;
            pose.position = vector(f["position"]);
            pose.orientation = turn(f["turn"]);
            pose.velocity = vector(f["velocity"]);
            pose.longitudinalG = f["g"][0];
            pose.lateralG = f["g"][1];
            pose.verticalG = f["g"][2];
            const DrivingCamera::Road road{f["travels"].get<std::array<double, 4>>(),
                                           {f["kerb"][0], f["kerb"][1]},
                                           f["kmh"],
                                           track.project(pose.position.x, pose.position.z, 0.0).s};
            const DrivingCamera::Head head{
                .free = drive["head"]["natural"],
                .driving = f["driving"],
                .load = {.forwards = f["forwards"],
                         .sideways = f["sideways"],
                         .ahead = vector(f["ahead"]),
                         .offMiddle = f["lateral"],
                         .upG = f["upG"],
                         .kmh = f["kmh"]},
                .helmet = f["helmet"].is_null() ? std::nullopt : std::optional<double>(f["helmet"]),
                .openCockpit = drive["head"]["open"],
                .look = f["look"].is_null() ? LookAngles{} : LookAngles{f["look"][0], f["look"][1]}};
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
                    f["dt"], view, eye == eyes.end() ? nullptr : &eye->second, pose, shape, road, feel, head);
                const Json& theirs = f["seen"][i];
                const Quaternion q = turn(theirs, 3);
                // The web's views behind the car bob on kerbs, at any speed; the port's leave that out
                Vector3 place = vector(theirs);
                if (traits.chases && road.kerbs.any()) {
                    place += rotated({0.0, 1.0, 0.0}, pose.orientation) * (-0.018 * std::sin(time * 95.0));
                    bobs++;
                }
                const double off = std::max({distance(got.place.position, place),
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
                    double& far = head.helmet ? mostMoved : most[name];
                    far = std::max(far, distance(got.place.position, still));
                }
            }
        }
    }
    MESSAGE("at most " << worst << " away");
    CHECK(most["cockpit"] > 0.001);
    CHECK(mostMoved > 0.05);
    CHECK(most["dash"] > 0.004);
    CHECK(bobs > 20);
}

TEST_CASE("a car standing on a kerb is seen standing still, from every view, however much shake is wanted") {
    const Track track(loadTrack(LCD_REPOSITORY "/test-content/tracks/test_pad/track_data.json"));
    const CarEye eye{{0.3, 1.0, 0.0}, 0.0, 60.0};
    const CarPose car;
    for (std::size_t i = 0; i < kDrivingViews; i++) {
        const auto view = static_cast<DrivingView>(i);
        CAPTURE(traitsOf(view).name);
        DrivingCamera camera;
        camera.setStations(TracksideStations(track));
        const auto look = [&] {
            return camera.update(0.016, view, traitsOf(view).onCar ? &eye : nullptr, car, {},
                                 {{}, {true, true}, 0.0}, {.shake = 1.0}, {});
        };
        // Trackside closes in for the kerb first
        DrivingCamera::View before = look();
        for (int k = 0; k < 1000; k++)
            before = look();
        for (int k = 0; k < 30; k++) {
            const DrivingCamera::View now = look();
            CHECK(distance(now.place.position, before.place.position) < 1e-5);
            CHECK(distance(now.place.looking, before.place.looking) < 1e-5);
        }
    }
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
    CHECK_FALSE(drivingViewNamed("orbit"));
}

TEST_CASE("a held camera stays still in a pause") {
    DrivingCamera camera;
    const CarEye eye{{0.3, 1.0, 0.0}, 0.0, 60.0};
    CarPose car;
    const DrivingCamera::Road road{{3.0, 1.0, -4.0, 2.0}, {true, false}, 200.0};
    const CameraFeelNow feel{.shake = 1.0};
    const auto at = [&](double seconds) {
        return camera.update(seconds, DrivingView::Dash, &eye, car, {}, road, feel, {}).place.position;
    };
    at(0.016);
    const Vector3 there = at(0.016);
    CHECK(at(0.0) == there);
    CHECK(at(0.0) == there);
    CHECK(at(0.016) != there);
}
