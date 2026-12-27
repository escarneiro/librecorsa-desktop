#include "content/body_floor.hpp"
#include "content/car_rig.hpp"
#include "content/hood_view.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <numbers>
#include <string>

namespace {

using namespace lcd;

const std::string kCar =
    LCD_REPOSITORY "/test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/bonneville-58.glb";

/// A sheet across the car between two places seen from its side, `half` to each side of its middle
MeshPart sheet(double z1, double y1, double z2, double y2, double half = 0.7) {
    MeshPart part;
    const auto add = [&](double x, double y, double z) {
        Vertex v{};
        v.position = {static_cast<float>(x), static_cast<float>(y), static_cast<float>(z)};
        part.vertices.push_back(v);
    };
    add(-half, y1, z1);
    add(half, y1, z1);
    add(half, y2, z2);
    add(-half, y2, z2);
    part.indices = {0, 1, 2, 0, 2, 3};
    return part;
}

/// A node of its own for each part, all on `BODY` but the last, which is on `at`
Model carOf(const std::vector<MeshPart>& parts, const std::string& at = "BODY", bool hidden = false) {
    Model model;
    const auto node = [&](const std::string& name, std::optional<std::size_t> parent) {
        model.nodes.push_back({name, placement({}, {}), parent, {}, std::nullopt, {}, false, std::nullopt});
        return model.nodes.size() - 1;
    };
    const std::size_t car = node("CAR", std::nullopt);
    const std::size_t body = node("BODY", car);
    const std::size_t other = at == "BODY" ? body : node(at, at == "DRIVER" ? body : car);
    for (std::size_t i = 0; i < parts.size(); i++) {
        const std::size_t n = node("part", i + 1 == parts.size() ? other : body);
        model.nodes[n].mesh = model.meshes.size();
        model.nodes[n].hidden = hidden && i + 1 == parts.size();
        model.meshes.push_back({});
        model.meshes.back().parts.push_back(parts[i]);
    }
    return model;
}

const Vector3 kEye{0.35, 1.15, 0.0};
/// 45 degrees, at the eye's height less 5 cm where z is 0.7
const MeshPart kGlass = sheet(0.4, 1.4, 1.0, 0.8);
const MeshPart kHood = sheet(1.0, 0.8, 2.2, 0.6);

/// How far a ray goes before it meets the car's body, or nothing
std::optional<double> meetsCar(const Model& model, const std::vector<Matrix>& world, const Vector3& from,
                               const Vector3& along) {
    std::optional<double> nearest;
    for (std::size_t n = 0; n < model.nodes.size(); n++) {
        if (!model.nodes[n].mesh || model.nodes[n].hidden)
            continue;
        bool figure = false;
        for (std::optional<std::size_t> at = n; at; at = model.nodes[*at].parent)
            figure = figure || model.nodes[*at].name == "DRIVER";
        if (figure)
            continue;
        for (const MeshPart& part : model.meshes[*model.nodes[n].mesh].parts)
            for (std::size_t i = 0; i + 2 < part.indices.size(); i += 3) {
                const auto corner = [&](std::size_t c) {
                    const auto& p = part.vertices[part.indices[i + c]].position;
                    return transformed({p[0], p[1], p[2]}, world[n]);
                };
                const Vector3 a = corner(0);
                const Vector3 e1 = corner(1) - a;
                const Vector3 e2 = corner(2) - a;
                const Vector3 p = cross(along, e2);
                const double size = dot(e1, p);
                if (size == 0.0)
                    continue;
                const Vector3 s = from - a;
                const double u = dot(s, p) / size;
                const Vector3 q = cross(s, e1);
                const double v = dot(along, q) / size;
                const double t = dot(e2, q) / size;
                if (u >= 0.0 && v >= 0.0 && u + v <= 1.0 && t > 0.0 && (!nearest || t < *nearest))
                    nearest = t;
            }
    }
    return nearest;
}

Vector3 towards(double yawDeg, double pitchDeg) {
    const double yaw = yawDeg * std::numbers::pi / 180.0;
    const double pitch = pitchDeg * std::numbers::pi / 180.0;
    return {std::sin(yaw) * std::cos(pitch), std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
}

void seesTheRoad(const std::string& file) {
    CAPTURE(file);
    const Model model = loadModel(file);
    const CarRig rig(model);
    REQUIRE(rig.eye(DrivingView::Cockpit));
    REQUIRE(rig.eye(DrivingView::Bumper));
    const auto start = std::chrono::steady_clock::now();
    const auto place = hoodPlace(model, rig.eye(DrivingView::Cockpit)->position);
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    REQUIRE(place);
    REQUIRE(rig.eye(DrivingView::Hood));
    CHECK(rig.eye(DrivingView::Hood)->position == *place);
    const std::vector<Matrix> world = model.worldMatrices();
    MESSAGE("hood at " << place->y << " high, " << place->z << " ahead; worked out in " << ms << " ms");
    for (const CarEye* eye : {rig.eye(DrivingView::Hood), rig.eye(DrivingView::Bumper)})
        // As wide as the picture is; down to the road some 10 m ahead
        for (double yaw = -40.0; yaw <= 40.0; yaw += 10.0)
            for (const double pitch : {-4.0, 0.0, 10.0, 25.0}) {
                CAPTURE(yaw);
                CAPTURE(pitch);
                CHECK_FALSE(meetsCar(model, world, eye->position, towards(yaw, pitch)));
            }
    // Over the hood, not over the nose or the roof
    const auto under = meetsCar(model, world, *place, {0.0, -1.0, 0.0});
    REQUIRE(under);
    CHECK(*under > 0.1);
    CHECK(*under < 0.7);
    CHECK(place->z > rig.eye(DrivingView::Cockpit)->position.z);
    CHECK(place->z < rig.eye(DrivingView::Bumper)->position.z);
}

} // namespace

TEST_CASE("the hood view is just ahead of the windscreen, as high as the eye") {
    const auto place = hoodPlace(carOf({kGlass, kHood}), kEye);
    REQUIRE(place);
    CHECK(place->x == 0.0);
    CHECK(place->y == doctest::Approx(1.1));
    CHECK(place->z == doctest::Approx(0.82));
    // The first of the car from ahead counts, not what is behind the glass; off the middle too
    CHECK(hoodPlace(carOf({kHood, kGlass, sheet(0.5, 1.0, 0.5, 1.2)}), kEye)->z == doctest::Approx(0.82));
    MeshPart wiper = sheet(0.8, 1.0, 0.8, 1.2, 0.03);
    for (Vertex& v : wiper.vertices)
        v.position[0] += 0.16F;
    CHECK(hoodPlace(carOf({kGlass, kHood, wiper}), kEye)->z == doctest::Approx(0.92));
}

TEST_CASE("the hood view is clear of a tall hood") {
    // A scoop just lower than where the glass is felt for
    const auto over = hoodPlace(carOf({kGlass, kHood, sheet(1.2, 1.05, 1.6, 1.05, 0.3)}), kEye);
    REQUIRE(over);
    CHECK(over->y == doctest::Approx(1.17));
    CHECK(over->z == doctest::Approx(0.82));
    // In whichever order the model has them
    CHECK(hoodPlace(carOf({sheet(1.2, 1.05, 1.6, 1.05, 0.3), kGlass, kHood}), kEye)->y == doctest::Approx(1.17));
    // Low enough, it changes nothing
    CHECK(hoodPlace(carOf({kGlass, kHood, sheet(1.2, 0.95, 1.6, 0.95, 0.3)}), kEye)->y == doctest::Approx(1.1));
}

TEST_CASE("only the body's own shapes place the hood view") {
    const MeshPart tall = sheet(1.5, 0.5, 1.5, 2.0);
    CHECK(hoodPlace(carOf({kGlass, kHood, tall}), kEye)->z == doctest::Approx(1.62));
    CHECK(hoodPlace(carOf({kGlass, kHood, tall}, "DRIVER"), kEye)->z == doctest::Approx(0.82));
    CHECK(hoodPlace(carOf({kGlass, kHood, tall}, "WHEEL_LF"), kEye)->z == doctest::Approx(0.82));
    CHECK(hoodPlace(carOf({kGlass, kHood, tall}, "BODY", true), kEye)->z == doctest::Approx(0.82));
}

TEST_CASE("an open car's hood view is where a windscreen would be") {
    const auto place = hoodPlace(carOf({kHood}), kEye);
    REQUIRE(place);
    CHECK(place->y == doctest::Approx(1.1));
    CHECK(place->z == doctest::Approx(1.02));
    // A rear window is no windscreen
    CHECK(hoodPlace(carOf({kHood, sheet(-1.5, 0.9, -1.0, 1.3)}), kEye)->z == doctest::Approx(1.02));
    // Not past a short nose by more than a little
    CHECK(hoodPlace(carOf({sheet(0.2, 0.8, 0.5, 0.6)}), kEye)->z == doctest::Approx(0.62));
    CHECK_FALSE(hoodPlace(carOf({sheet(-2.0, 0.8, -0.5, 0.6)}), kEye));
    CHECK_FALSE(hoodPlace(Model{}, kEye));
}

TEST_CASE("the bumper and hood views see the road, with nothing of the car in the way") {
    seesTheRoad(kCar);
    // Other cars, such as one's own: LCD_VIEW_CARS=a.glb:b.glb
    if (const char* others = std::getenv("LCD_VIEW_CARS")) {
        std::string list = others;
        for (std::size_t at = 0; at < list.size();) {
            const std::size_t end = std::min(list.find(':', at), list.size());
            seesTheRoad(list.substr(at, end - at));
            at = end + 1;
        }
    }
}

TEST_CASE("the bumper view is at the model's own anchor, lowered with the body") {
    // `cameras.bumper` of the file, as the web takes it (ported-car-model.ts: its place and `bodyOffset`)
    const Model model = loadModel(kCar);
    const CarRig rig(model);
    REQUIRE(rig.eye(DrivingView::Bumper));
    CHECK(rig.eye(DrivingView::Bumper)->position == Vector3{0.0, 0.966, 2.314});
    CHECK(rig.eye(DrivingView::Bumper)->pitch == -2.0 * (std::numbers::pi / 180.0));
    CHECK(rig.eye(DrivingView::Bumper)->fieldOfViewDeg == 60.0);
    const CarRig low(model, 0.1);
    CHECK(low.eye(DrivingView::Bumper)->position.y == doctest::Approx(0.866));
    CHECK(low.eye(DrivingView::Hood)->position.y ==
          doctest::Approx(rig.eye(DrivingView::Hood)->position.y - 0.1));
    CHECK(low.eye(DrivingView::Hood)->position.z == rig.eye(DrivingView::Hood)->position.z);
}
