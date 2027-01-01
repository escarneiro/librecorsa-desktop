// What the packages of LibreCorsa's own cars say of their look, and a lamp's lit parts beside the web's
// (tools/lamp-islands-reference.ts)
#include "content/car_look.hpp"
#include "content/car_rig.hpp"
#include "content/headlamps.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <filesystem>
#include <fstream>
#include <set>
#include <string>

namespace {

using namespace lcd;
using Json = nlohmann::json;

std::string refusal(const std::string& json) {
    try {
        carLookOf(json);
    } catch (const std::runtime_error& e) {
        return e.what();
    }
    return "";
}

constexpr const char* kLamps =
    R"({"halfWidth":0.7,"height":0.5,"frontAt":2,"flare":0.3,"rearFlare":0.2,
        "rear":[[0.6,0.7,-2.1,0.15],[0,0.4,-2,0.1]],"islands":[[0.25,0.25],[0.75,0.75,0.5]]})";

/// A square of two triangles, in the picture from (u, v) on and as large as there in the world
void square(MeshPart& part, float u, float v, float size, float z) {
    const auto first = static_cast<std::uint32_t>(part.vertices.size());
    for (const auto& [x, y] : {std::pair{0.0f, 0.0f}, {size, 0.0f}, {size, size}, {0.0f, size}})
        part.vertices.push_back({{x + u - 0.5f, 0.4f + y, z}, {0.0f, 0.0f, 1.0f}, {u + x, v + y}});
    for (const std::uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u})
        part.indices.push_back(first + i);
}

const Matrix kStill{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

/// With headlamps and tail lamps of one material
Model lampModel() {
    Model model;
    Material lamps;
    lamps.name = "Car_Lights";
    model.materials.push_back(lamps);
    for (const float z : {2.0f, -2.0f}) {
        Mesh mesh;
        MeshPart& part = mesh.parts.emplace_back();
        part.material = 0;
        part.geometry = std::to_string(z);
        square(part, 0.125f, 0.125f, 0.25f, z);
        square(part, 0.625f, 0.625f, 0.25f, z);
        square(part, 0.625f, 0.125f, 0.25f, z);
        Node node;
        node.name = z > 0 ? "front" : "back";
        node.local = kStill;
        node.parent = 2;
        node.mesh = model.meshes.size();
        model.nodes.push_back(node);
        model.meshes.push_back(mesh);
    }
    Node body;
    body.name = "BODY";
    body.local = kStill;
    body.parent = 3;
    body.children = {0, 1};
    Node car;
    car.name = "CAR";
    car.local = kStill;
    car.children = {2};
    model.nodes.push_back(body);
    model.nodes.push_back(car);
    model.roots = {3};
    return model;
}

} // namespace

TEST_CASE("a lamp's triangles join into the web's pieces, and the same ones glow") {
    std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/lamp_islands_reference.json");
    REQUIRE(in);
    const Json reference = Json::parse(in);
    std::set<float> kinds;
    int lit = 0;
    int dark = 0;
    for (const Json& c : reference.at("cases")) {
        const auto places = c.at("places").get<std::vector<std::array<float, 2>>>();
        std::vector<LampIsland> islands;
        for (const Json& i : c.at("islands"))
            islands.push_back({i[0], i[1], i.size() > 2 ? i[2].get<double>() : 1.0});
        const std::vector<float> glow = islandGlow(places, islands);
        CHECK(glow == c.at("glow").get<std::vector<float>>());
        for (const float g : glow)
            (g >= 0.0f ? lit : dark)++;
    }
    CHECK(lit > 100);
    CHECK(dark > 100);
}

TEST_CASE("the picture of a lamp's lit parts is white where they are, as strongly as they glow") {
    MeshPart part = lampModel().meshes[0].parts[0];
    std::vector<std::array<float, 2>> places;
    for (const std::uint32_t i : part.indices)
        places.push_back(part.vertices[i].uv);
    const std::vector<LampIsland> islands{{0.25, 0.25, 1.0}, {0.75, 0.75, 0.5}};
    const std::optional<Image> mask = islandMask(places, islands, 64);
    REQUIRE(mask);
    CHECK(mask->width == 64);
    CHECK(mask->height == 64);
    const auto at = [&](int x, int y) { return mask->pixels[static_cast<std::size_t>(y * 64 + x) * 4]; };
    CHECK(at(16, 16) == 255);
    CHECK(at(48, 48) == 128);
    // The third square isn't named
    CHECK(at(48, 16) == 0);
    CHECK(at(0, 0) == 0);
    // A texel over the edge, and no farther
    CHECK(at(8, 16) == 255);
    CHECK(at(7, 16) == 255);
    CHECK(at(6, 16) == 0);
    CHECK(at(23, 16) == 255);
    CHECK(at(24, 16) == 255);
    CHECK(at(25, 16) == 0);
    CHECK(mask->pixels[3] == 255);
    CHECK_FALSE(islandMask(places, std::vector<LampIsland>{{0.5, 0.5, 1.0}}, 64));
    // The picture repeats: in another of its copies it is the same
    for (std::array<float, 2>& place : places) {
        place[0] -= 1.0f;
        place[1] += 2.0f;
    }
    const std::optional<Image> beside = islandMask(places, islands, 64);
    REQUIRE(beside);
    CHECK(beside->pixels == mask->pixels);
}

TEST_CASE("a car's look is read, and what makes no sense is refused") {
    const CarLook look =
        carLookOf(std::string(R"({"lamps":)") + kLamps +
                  R"(,"overWheel":{"fromEye":[0,0.02,0.56],"pitchDeg":-4,"fov":58},"cockpitForward":0.1})");
    REQUIRE(look.lamps);
    CHECK(look.lamps->halfWidth == 0.7);
    CHECK(look.lamps->height == 0.5);
    CHECK(look.lamps->frontAt == 2.0);
    CHECK(look.lamps->flare == 0.3);
    CHECK(look.lamps->rearFlare == 0.2);
    CHECK(look.lamps->rear ==
          std::vector<std::array<double, 4>>{{0.6, 0.7, -2.1, 0.15}, {0.0, 0.4, -2.0, 0.1}});
    REQUIRE(look.lamps->islands.size() == 2);
    CHECK(look.lamps->islands[0].glow == 1.0);
    CHECK(look.lamps->islands[1].v == 0.75);
    CHECK(look.lamps->islands[1].glow == 0.5);
    REQUIRE(look.overWheel);
    CHECK(look.overWheel->fromEye.z == 0.56);
    CHECK(look.overWheel->pitchDeg == -4.0);
    CHECK(look.overWheel->fieldOfViewDeg == 58.0);
    CHECK(look.cockpitForward == 0.1);
    const CarLook none = carLookOf("{}");
    CHECK_FALSE(none.lamps);
    CHECK_FALSE(none.overWheel);
    CHECK(none.cockpitForward == 0.0);

    CHECK(refusal("[]") == "look must be an object");
    CHECK(refusal(R"({"lamps":{"halfWidth":0.7}})") == "look.lamps.height is missing");
    CHECK(refusal(R"({"lamps":7})") == "look.lamps.halfWidth is missing");
    CHECK(refusal(R"({"cockpitForward":"far"})") == "look.cockpitForward must be a number");
    CHECK(refusal(R"({"cockpitForward":30})") == "look.cockpitForward is out of range");
    CHECK(refusal(R"({"overWheel":{"fromEye":[0,1]}})") == "look.overWheel.fromEye must be three numbers");
    CHECK(refusal(R"({"overWheel":3})") == "look.overWheel.fromEye must be three numbers");
    Json bad = Json::parse(kLamps);
    bad["rear"] = Json::parse("[[1,2,3]]");
    CHECK(refusal(Json{{"lamps", bad}}.dump()) == "look.lamps.rear must have four numbers for each lamp");
    bad = Json::parse(kLamps);
    bad["islands"] = Json::parse("[[0.5]]");
    CHECK(refusal(Json{{"lamps", bad}}.dump()) == "look.lamps.islands must have two or three numbers each");
    bad["islands"] = Json::parse("[[0.5,1.5]]");
    CHECK(refusal(Json{{"lamps", bad}}.dump()) == "look.lamps.islands is out of range");
}

TEST_CASE("headlamps with a plan are where it says, and only their lit parts glow") {
    Model model = lampModel();
    model.images.resize(1);
    const CarLook look = carLookOf(std::string(R"({"lamps":)") + kLamps + "}");
    Headlamps lamps(model, CarLamps(model), "gt3", 0.0, {}, &*look.lamps);
    lamps.lightParts(model, look.lamps->islands);

    // Its front's are another material now, the tail lamps' the same as before
    REQUIRE(model.materials.size() == 2);
    CHECK(model.meshes[0].parts[0].material == 1);
    CHECK(model.meshes[1].parts[0].material == 0);
    CHECK_FALSE(model.materials[0].emissiveTexture);
    REQUIRE(model.materials[1].emissiveTexture);
    const Image& mask = model.images[model.textures[*model.materials[1].emissiveTexture].image];
    CHECK(mask.width == 512);
    CHECK(mask.pixels[(128 * 512 + 128) * 4] == 255);
    CHECK(mask.pixels[(384 * 512 + 384) * 4] == 128);

    const auto strength = [&](Headlamps::Beam beam) {
        const std::vector<PartGlow> glow = lamps.glass(beam, false);
        REQUIRE(glow.size() == 1);
        CHECK(glow[0].node == 0);
        return glow[0].light[2];
    };
    CHECK(strength(Headlamps::Beam::Low) == doctest::Approx(8.0));
    CHECK(strength(Headlamps::Beam::High) == doctest::Approx(10.0));

    const Vector3 behind{0.0, 1.0, -10.0};
    const std::vector<LampFlare> rear =
        lamps.flares(Headlamps::Beam::Low, true, false, kStill, behind, false);
    REQUIRE(rear.size() == 3);
    CHECK(rear[0].position.x == doctest::Approx(0.6));
    CHECK(rear[1].position.x == doctest::Approx(-0.6));
    CHECK(rear[0].position.y == doctest::Approx(0.7));
    CHECK(rear[2].position.x == doctest::Approx(0.0));
    CHECK(rear[2].position.y == doctest::Approx(0.4));
    const std::vector<LampFlare> front =
        lamps.flares(Headlamps::Beam::Low, false, false, kStill, {0.0, 1.0, 10.0}, false);
    REQUIRE(front.size() == 2);
    CHECK(std::abs(front[0].position.x) == doctest::Approx(0.7));
    CHECK(front[0].position.y == doctest::Approx(0.5));
    // How far ahead, and how large the glare is: twice that from a plan with twice as much
    LampPlan more = *look.lamps;
    more.frontAt += 1.0;
    more.flare *= 2.0;
    more.rearFlare *= 2.0;
    more.rear.clear();
    const Headlamps other(lampModel(), CarLamps(lampModel()), "gt3", 0.0, {}, &more);
    const auto frontOf = [&](const Headlamps& of) {
        return of.flares(Headlamps::Beam::Low, false, false, kStill, {0.0, 1.0, 10.0}, false).at(0);
    };
    CHECK(frontOf(other).position.z == doctest::Approx(frontOf(lamps).position.z + 1.0));
    CHECK(frontOf(other).size == doctest::Approx(frontOf(lamps).size * 2.0));
    more.rearFlare *= 2.0;
    const Headlamps large(lampModel(), CarLamps(lampModel()), "gt3", 0.0, {}, &more);
    const auto rearOf = [&](const Headlamps& of) {
        return of.flares(Headlamps::Beam::Low, true, false, kStill, behind, false).at(0);
    };
    CHECK(rearOf(large).size == doctest::Approx(rearOf(other).size * 2.0));

    // Without islands nothing changes
    Model plain = lampModel();
    Headlamps(plain, CarLamps(plain), "gt3", 0.0, {}, &*look.lamps).lightParts(plain, {});
    CHECK(plain.materials.size() == 1);
}

TEST_CASE("a car's own views stand where its look says, from the driver's eye") {
    Model model;
    Node car;
    car.name = "CAR";
    car.extras = R"({"cameras":{"cockpit":{"pos":[0.4,0.94,-0.58],"pitchDeg":-4,"fov":60}}})";
    car.local = kStill;
    model.nodes.push_back(car);
    model.roots.push_back(0);
    const CarRig usual(model);
    const CarRig own(
        model, {}, 360.0, 0.0,
        carLookOf(
            R"({"overWheel":{"fromEye":[0.1,0.02,0.56],"pitchDeg":-6,"fov":50},"cockpitForward":0.1})"));
    REQUIRE(own.eye(DrivingView::Cockpit));
    REQUIRE(own.eye(DrivingView::Dash));
    CHECK(usual.eye(DrivingView::Cockpit)->position.z == doctest::Approx(-0.58));
    CHECK(own.eye(DrivingView::Cockpit)->position.z == doctest::Approx(-0.48));
    // The view over the wheel isn't moved with it
    CHECK(own.eye(DrivingView::Dash)->position.x == doctest::Approx(0.5));
    CHECK(own.eye(DrivingView::Dash)->position.y == doctest::Approx(0.96));
    CHECK(own.eye(DrivingView::Dash)->position.z == doctest::Approx(-0.02));
    CHECK(own.eye(DrivingView::Dash)->pitch == doctest::Approx(-6.0 * 3.14159265358979 / 180.0));
    CHECK(own.eye(DrivingView::Dash)->fieldOfViewDeg == 50.0);
    CHECK(usual.eye(DrivingView::Dash)->position.z == doctest::Approx(-0.33));
}

TEST_CASE("a look places the eye from the steering wheel, lays the wiper down and mends glass") {
    const auto triangle = [](std::array<float, 3> a, std::array<float, 3> b, std::array<float, 3> c) {
        MeshPart part;
        for (const auto& at : {a, b, c})
            part.vertices.push_back({at, {0.0F, 1.0F, 0.0F}, {}});
        part.indices = {0, 1, 2};
        return part;
    };
    Model model;
    for (const char* name : {"black", "glass"}) {
        Material material;
        material.name = name;
        model.materials.push_back(material);
    }
    // A blade that stands on its pivot, and beside it a part that stays
    MeshPart body = triangle({0.0F, 1.0F, 1.0F}, {0.0F, 2.0F, 1.0F}, {0.01F, 2.0F, 1.0F});
    for (const float y : {1.0F, 2.0F, 3.0F}) {
        body.indices.push_back(static_cast<std::uint32_t>(body.vertices.size()));
        body.vertices.push_back({{0.5F, y, 1.0F}, {0.0F, 1.0F, 0.0F}, {}});
    }
    body.material = 0;
    // The same triangle again the other way round, and one of its own that looks into the car
    MeshPart glass = triangle({0.0F, 0.0F, 0.0F}, {1.0F, 0.0F, 0.0F}, {0.0F, 1.0F, 0.0F});
    glass.vertices.push_back({{1.0F, 1.0F, 0.0F}, {}, {}});
    glass.indices = {0, 1, 2, 2, 1, 0, 1, 2, 3};
    glass.material = 1;
    model.meshes.push_back({"body", {}, {body, glass}});
    model.meshes.push_back(
        {"wheel", {}, {triangle({-0.1F, 0.0F, 0.0F}, {0.3F, 0.0F, 0.0F}, {0.0F, 0.2F, 0.1F})}});
    for (const char* name : {"CAR", "BODY", "STEER"}) {
        Node node;
        node.name = name;
        node.local = kStill;
        model.nodes.push_back(node);
    }
    model.nodes[0].children = {1, 2};
    model.nodes[1].parent = model.nodes[2].parent = 0;
    model.nodes[1].mesh = 0;
    model.nodes[2].mesh = 1;
    model.nodes[2].local[13] = 0.7;
    model.roots = {0};

    wearLook(model, carLookOf(R"({"cockpit":{"fromWheel":[0,0.2,-0.3],"pitchDeg":-4,"fov":58},
        "mendedGlass":"glass","wiper":{"material":"black","low":[-0.1,0.9,0.9],"high":[0.1,2.1,1.1],
        "pivot":[0,1,1],"from":[0,1,0],"to":[-1,0,0]}})"));

    const std::optional<CarEye> eye = eyeOf(model, "cockpit");
    REQUIRE(eye);
    CHECK(eye->position.x == doctest::Approx(0.1));
    CHECK(eye->position.y == doctest::Approx(1.0));
    CHECK(eye->position.z == doctest::Approx(-0.25));
    CHECK(eye->fieldOfViewDeg == 58.0);
    // The blade has become a node of its own, which the wipers can sweep
    REQUIRE(model.nodes.size() == 4);
    CHECK(model.nodes[0].extras.find(R"("wiperNodes":["WIPER"])") != std::string::npos);
    CHECK(model.nodes[3].parent == 1);
    REQUIRE(model.nodes[3].mesh);
    const MeshPart& laid = model.meshes[*model.nodes[3].mesh].parts[0];
    REQUIRE(laid.indices.size() == 3);
    CHECK(laid.material == 0);
    CHECK(laid.vertices[0].position[1] == doctest::Approx(1.0));
    CHECK(laid.vertices[1].position[0] == doctest::Approx(-1.0));
    CHECK(laid.vertices[1].position[1] == doctest::Approx(1.0));
    CHECK(laid.vertices[1].normal[0] == doctest::Approx(-1.0));
    CHECK(model.meshes[0].parts[0].indices == std::vector<std::uint32_t>{3, 4, 5});
    // All face away from the eye, behind them: two triangles, no copy
    const MeshPart& mended = model.meshes[0].parts[1];
    REQUIRE(mended.indices.size() == 6);
    for (std::size_t i = 0; i < 6; i += 3) {
        const auto& a = mended.vertices[mended.indices[i]].position;
        const auto& b = mended.vertices[mended.indices[i + 1]].position;
        const auto& c = mended.vertices[mended.indices[i + 2]].position;
        CHECK((b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]) > 0.0F);
    }

    CHECK_THROWS(carLookOf(R"({"wiper":{"material":"black"}})"));
    CHECK_THROWS(carLookOf(R"({"cockpit":{"fromWheel":[0,1],"pitchDeg":0,"fov":58}})"));
    CHECK_THROWS(carLookOf(R"({"wheelPage":{"screen":""}})"));
}
