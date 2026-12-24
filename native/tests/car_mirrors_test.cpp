// A car's own mirrors against the web version's, on made-up glass (tests/mirrors_reference.json, from
// tools/mirrors-reference.ts)
#include "content/car_mirrors.hpp"
#include "content/car_rig.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <fstream>
#include <numbers>

namespace {

using namespace lcd;
using Json = nlohmann::json;

const Json& reference() {
    static const Json all = [] {
        std::ifstream file(LCD_REPOSITORY "/native/tests/mirrors_reference.json");
        REQUIRE(file);
        return Json::parse(file);
    }();
    return all;
}

Vector3 vector(const Json& j, std::size_t from = 0) {
    return {j[from], j[from + 1], j[from + 2]};
}

std::array<float, 3> single(const Vector3& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

std::vector<Vector3> cornersOf(const Json& mesh) {
    std::vector<Vector3> out;
    for (std::size_t i = 0; i < mesh.size(); i += 3)
        out.push_back(vector(mesh, i));
    return out;
}

void near(const Vector3& got, const Vector3& expected, double within) {
    CHECK(std::abs(got.x - expected.x) <= within);
    CHECK(std::abs(got.y - expected.y) <= within);
    CHECK(std::abs(got.z - expected.z) <= within);
}

/// A model with the car's glass, each piece a node of its own
/// @param turned the nodes are mirror images, which the points in them undo
Model modelOf(const Json& car, const std::string& extras, bool turned = false) {
    Model out;
    out.materials.emplace_back();
    out.scenes.emplace_back();
    out.shownScene = 0;
    for (const Json& mesh : car["meshes"]) {
        MeshPart part;
        part.material = 0;
        part.geometry = std::to_string(out.meshes.size());
        for (const Vector3& corner : cornersOf(mesh)) {
            Vertex v{};
            v.position = single(corner);
            if (turned)
                v.position[0] = -v.position[0];
            part.indices.push_back(static_cast<std::uint32_t>(part.vertices.size()));
            part.vertices.push_back(v);
        }
        Node node;
        node.name = "MIRROR_" + std::to_string(out.nodes.size());
        node.local = placement({}, {}, {turned ? -1.0 : 1.0, 1.0, 1.0});
        node.mesh = out.meshes.size();
        node.extras = extras;
        out.roots.push_back(out.nodes.size());
        out.nodes.push_back(node);
        Mesh whole;
        whole.parts.push_back(std::move(part));
        out.meshes.push_back(std::move(whole));
    }
    out.scenes[0].nodes = out.roots;
    return out;
}

TEST_CASE("mirror glass is aimed and its rear window fitted as in the web version") {
    REQUIRE(reference().at("cars").size() == 60);
    std::size_t none = 0;
    std::size_t looks = 0;
    for (const Json& car : reference().at("cars")) {
        const Vector3 eye = vector(car["eye"]);
        std::vector<MirrorPane> panes;
        std::size_t at = 0;
        for (const Json& mesh : car["meshes"]) {
            MirrorPane pane{cornersOf(mesh), {}};
            pane.islands = glassIslands(pane.corners, eye);
            bool reflects = false;
            for (const GlassIsland& island : pane.islands)
                reflects = reflects || island.normal;
            // The web leaves out a mesh with nothing to reflect
            if (!reflects)
                continue;
            for (const GlassIsland& island : pane.islands) {
                const Json& expected = car["islands"].at(at++);
                CHECK(island.triangles == expected["tris"].get<std::vector<std::size_t>>());
                REQUIRE(island.normal.has_value() == !expected["normal"].is_null());
                if (island.normal)
                    near(*island.normal, vector(expected["normal"]), 1e-12);
                else
                    none++;
                near(island.centre, vector(expected["centre"]), 1e-12);
                CHECK(std::abs(island.area - expected["area"].get<double>()) <= 1e-14);
                CHECK(std::abs(island.radius - expected["radius"].get<double>()) <= 1e-12);
            }
            panes.push_back(std::move(pane));
        }
        CHECK(at == car["islands"].size());
        const auto window = fitRearWindow(panes, eye);
        REQUIRE(window.has_value());
        const Json& view = car["view"];
        near(window->camera, vector(view["camera"]), 1e-12);
        CHECK(std::abs(window->left - view["left"].get<double>()) <= 1e-11);
        CHECK(std::abs(window->right - view["right"].get<double>()) <= 1e-11);
        CHECK(std::abs(window->bottom - view["bottom"].get<double>()) <= 1e-11);
        CHECK(std::abs(window->top - view["top"].get<double>()) <= 1e-11);
        CHECK(window->width == view["width"].get<std::uint32_t>());
        CHECK(window->height == view["height"].get<std::uint32_t>());
        for (const Json& look : car["looks"]) {
            const auto seen = mirrorLookup(vector(look["p"]), vector(look["n"]), eye, window->camera);
            REQUIRE(seen.has_value() == !look["at"].is_null());
            if (seen) {
                CHECK(std::abs((*seen)[0] - look["at"][0].get<double>()) <= 1e-11);
                CHECK(std::abs((*seen)[1] - look["at"][1].get<double>()) <= 1e-11);
                looks++;
            }
        }
    }
    CHECK(none >= 5);
    CHECK(looks >= 100);
}

TEST_CASE("panes of glass are apart from a tenth of a millimetre on") {
    const auto square = [](double from) {
        const Vector3 a{from, 1.0, 1.0}, b{from + 0.1, 1.0, 1.0}, c{from + 0.1, 1.1, 1.0}, d{from, 1.1, 1.0};
        return std::vector<Vector3>{a, b, c, a, c, d};
    };
    for (const auto& [gap, islands] : {std::pair(0.00002, 1U), std::pair(0.001, 2U)}) {
        std::vector<Vector3> corners = square(0.3);
        for (const Vector3& corner : square(0.4 + gap))
            corners.push_back(corner);
        CHECK(glassIslands(corners, {0.0, 1.0, 0.0}).size() == islands);
    }
}

TEST_CASE("a car's mirrors are found, and seen from where the web version sees them") {
    std::size_t seen = 0;
    std::size_t framed = 0;
    std::size_t looks = 0;
    for (const Json& car : reference().at("cars")) {
        const Vector3 eye = vector(car["eye"]);
        Model model = modelOf(car, R"({"mirror":true})");
        const CarMirrors mirrors(model, eye);
        REQUIRE(mirrors.live());
        CHECK(mirrors.window().width == car["view"]["width"].get<std::uint32_t>());
        CHECK(mirrors.coverSides() == car["coversSides"].get<bool>());
        const Matrix body = car["body"].get<Matrix>();
        for (const Json& look : car["seen"]) {
            const Matrix world = look["world"].get<Matrix>();
            const Onlooker from{{world[12], world[13], world[14]},
                                column(world, 0),
                                column(world, 1),
                                column(world, 2),
                                look["fov"].get<double>() * std::numbers::pi / 180.0,
                                look["aspect"].get<double>(),
                                look["tall"].get<double>(),
                                0.05};
            CHECK(mirrors.inView(body, from, false) == look["any"].get<bool>());
            CHECK(mirrors.inView(body, from, true) == look["framed"].get<bool>());
            seen += look["any"].get<bool>();
            framed += look["framed"].get<bool>();
            looks++;
        }
    }
    CHECK(looks == 2400);
    CHECK(seen > framed);
    CHECK(seen < looks);
}

TEST_CASE("live glass takes the place of the model's own, and can be dark instead") {
    // The one with glass that reflects nothing
    const Json& car = reference().at("cars").at(3);
    Model model = modelOf(car, R"({"mirror":true})");
    const CarMirrors mirrors(model, vector(car["eye"]));
    // Its second piece is only that, and stays as it is
    REQUIRE(car["meshes"].size() == 3);
    REQUIRE(mirrors.parts().size() == 2);
    CHECK(mirrors.parts()[0] == PartPlace{0, 0});
    CHECK(mirrors.parts()[1] == PartPlace{2, 0});
    REQUIRE(mirrors.dark().size() == 2);
    REQUIRE(model.materials.size() == 2);
    for (std::size_t i = 0; i < 2; i++) {
        CHECK(mirrors.dark()[i].at == mirrors.parts()[i]);
        CHECK(mirrors.dark()[i].material == 1);
    }
    const Json& off = reference().at("off");
    for (std::size_t i = 0; i < 3; i++)
        CHECK(model.materials[1].baseColor[i] ==
              doctest::Approx(off["color"][i].get<double>()).epsilon(1e-6));
    CHECK(model.materials[1].metallic == doctest::Approx(off["metalness"].get<double>()));
    CHECK(model.materials[1].roughness == doctest::Approx(off["roughness"].get<double>()));
    CHECK(model.materials[1].finish.reflection == doctest::Approx(off["reflection"].get<double>()));
    CHECK(model.materials[1].doubleSided == off["doubleSided"].get<bool>());

    REQUIRE(mirrors.sheets().size() == 2);
    CHECK(mirrors.sheets()[0].first == 0);
    CHECK(mirrors.sheets()[1].first == mirrors.sheets()[0].count);
    CHECK(mirrors.corners().size() == mirrors.sheets()[0].count + mirrors.sheets()[1].count);
    const std::vector<Vector3> first = cornersOf(car["meshes"][0]);
    REQUIRE(mirrors.sheets()[0].count == first.size());
    for (std::size_t i = 0; i < first.size(); i++) {
        CHECK(mirrors.corners()[i].place == single(first[i]));
        CHECK(mirrors.corners()[i].normal[2] < -0.5F);
    }

    for (const CarMirrors::Corner& corner : mirrors.corners())
        CHECK(std::hypot(corner.normal[0], corner.normal[1], corner.normal[2]) == doctest::Approx(1.0));

    // A node that is a mirror image: the same glass, which still faces the same way
    Model image = modelOf(car, R"({"mirror":true})", true);
    const CarMirrors same(image, vector(car["eye"]));
    REQUIRE(same.corners().size() == mirrors.corners().size());
    const auto facing = [](const CarMirrors& m, std::size_t t) {
        const auto at = [&](std::size_t k) {
            const auto& p = m.corners()[3 * t + k].place;
            return Vector3{p[0], p[1], p[2]};
        };
        return cross(at(1) - at(0), at(2) - at(0));
    };
    for (std::size_t t = 0; t < same.corners().size() / 3; t++) {
        CHECK(dot(facing(same, t), facing(mirrors, t)) < 0.0);
        CHECK(same.corners()[3 * t].normal[2] == doctest::Approx(mirrors.corners()[3 * t].normal[2]));
    }
}

TEST_CASE("the Bonneville's mirrors show the road behind") {
    Model model = loadModel(
        LCD_REPOSITORY "/test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/bonneville-58.glb");
    const std::optional<CarEye> eye = eyeOf(model, "cockpit");
    REQUIRE(eye.has_value());
    const CarMirrors mirrors(model, eye->position);
    REQUIRE(mirrors.live());
    CHECK(mirrors.coverSides());
    CHECK(mirrors.parts().size() == mirrors.sheets().size());
    const RearWindow& w = mirrors.window();
    // Straight back is in it, or nearly
    CHECK(w.left < 0.1);
    CHECK(w.right > -0.1);
    CHECK(w.bottom < 0.0);
    CHECK(w.top > 0.0);
}

TEST_CASE("a car whose mirrors aren't marked has none, but its polished glass can be dark") {
    const Json& car = reference().at("cars").at(1);
    Model plain = modelOf(car, "");
    const CarMirrors none(plain, vector(car["eye"]));
    CHECK_FALSE(none.live());
    CHECK(none.dark().empty());
    CHECK(plain.materials.size() == 1);

    Model polished = modelOf(car, R"({"mirror":false})");
    polished.materials[0].name = "INT_Mirror";
    polished.materials[0].metallic = 1.0;
    polished.materials[0].roughness = 0.1;
    const CarMirrors dark(polished, vector(car["eye"]));
    CHECK_FALSE(dark.live());
    CHECK(dark.dark().size() == car["meshes"].size());
    CHECK(polished.materials.size() == 2);

    for (const bool rough : {true, false}) {
        Model other = modelOf(car, "");
        other.materials[0] = polished.materials[0];
        (rough ? other.materials[0].roughness : other.materials[0].metallic) = 0.5;
        CHECK(CarMirrors(other, vector(car["eye"])).dark().empty());
    }
}

} // namespace
