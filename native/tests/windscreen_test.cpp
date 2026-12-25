// The glass before and beside the driver, against the web's own code (tools/windscreen-reference.ts)
#include "content/windscreen.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <string>

namespace {

namespace glass_found {

using namespace lcd;
using Json = nlohmann::json;

const Json& cars() {
    static const Json all = [] {
        std::ifstream in(LCD_REPOSITORY "/native/tests/windscreen_reference.json");
        REQUIRE(in);
        return Json::parse(in).at("cars");
    }();
    return all;
}

Vector3 vectorAt(const Json& from, std::size_t i = 0) {
    return {from[i].get<double>(), from[i + 1].get<double>(), from[i + 2].get<double>()};
}

Model modelOf(const Json& parts) {
    Model out;
    for (const Json& p : parts) {
        MeshPart part;
        part.material = out.materials.size();
        part.geometry = std::to_string(out.meshes.size());
        const Json& at = p.at("positions");
        for (std::size_t i = 0; i < at.size(); i += 3) {
            Vertex v{};
            v.position = {at[i].get<float>(), at[i + 1].get<float>(), at[i + 2].get<float>()};
            part.vertices.push_back(v);
        }
        part.indices = p.at("indices").get<std::vector<std::uint32_t>>();
        Material material;
        material.name = p.at("material").get<std::string>();
        material.alphaMode = p.at("seeThrough").get<bool>() ? AlphaMode::Blend : AlphaMode::Opaque;
        out.materials.push_back(material);
        Mesh mesh;
        mesh.parts.push_back(std::move(part));
        const std::size_t above = out.nodes.size();
        Node holder;
        holder.name = p.at("under").get<std::string>();
        holder.local = p.at("world").get<Matrix>();
        holder.children = {above + 1};
        Node node;
        node.name = p.at("name").get<std::string>();
        node.local = placement({}, {});
        node.parent = above;
        node.mesh = out.meshes.size();
        node.hidden = p.at("hidden").get<bool>();
        out.meshes.push_back(std::move(mesh));
        out.roots.push_back(above);
        out.nodes.push_back(std::move(holder));
        out.nodes.push_back(std::move(node));
    }
    out.scenes.push_back({"", "", out.roots});
    out.shownScene = 0;
    return out;
}

void near(const Vector3& got, const Json& expected) {
    CHECK(length(got - vectorAt(expected)) <= 1e-12);
}

} // namespace glass_found
using namespace glass_found;

} // namespace

TEST_CASE("a car's windscreen and side windows are the ones the web finds") {
    std::size_t open = 0;
    std::size_t sides = 0;
    std::size_t both = 0;
    for (const Json& car : cars()) {
        const Model model = modelOf(car.at("parts"));
        const Vector3 eye = vectorAt(car.at("eye"));
        const std::optional<Windscreen> glass = findWindscreen(model, eye);
        const Json& expected = car.at("glass");
        REQUIRE(glass.has_value() == !expected.is_null());
        if (glass) {
            REQUIRE(glass->parts.size() == expected.at("names").size());
            for (std::size_t i = 0; i < glass->parts.size(); i++)
                CHECK(model.nodes[glass->parts[i].node].name == expected.at("names")[i].get<std::string>());
            both += glass->parts.size() > 1;
            CHECK(glass->fronts == expected.at("fronts").get<bool>());
            near(glass->origin, expected.at("origin"));
            near(glass->across, expected.at("across"));
            near(glass->up, expected.at("up"));
            near(glass->out, expected.at("out"));
            const auto reach = expected.at("reach").get<std::array<double, 4>>();
            CHECK(glass->left == doctest::Approx(reach[0]).epsilon(1e-12));
            CHECK(glass->right == doctest::Approx(reach[1]).epsilon(1e-12));
            CHECK(glass->bottom == doctest::Approx(reach[2]).epsilon(1e-12));
            CHECK(glass->top == doctest::Approx(reach[3]).epsilon(1e-12));
            const Vector3 corner = glass->origin + glass->across * glass->right + glass->up * glass->top;
            CHECK(length(glass->onGlass(corner) - Vector3{glass->width(), glass->height(), 0.0}) < 1e-12);
        } else {
            open++;
        }
        const std::vector<SideWindow> found = findSideWindows(model, eye);
        REQUIRE(found.size() == car.at("sides").size());
        for (std::size_t i = 0; i < found.size(); i++) {
            sides++;
            CHECK(model.nodes[found[i].part.node].name == car.at("sides")[i].at("name").get<std::string>());
            CHECK(found[i].fronts == car.at("sides")[i].at("fronts").get<bool>());
        }
    }
    CHECK(open >= 4);
    CHECK(sides > 50);
    CHECK(both > 5);
}

TEST_CASE("a part named after the windscreen is no screen in the dash") {
    // The car's front pane alone
    Json car = cars()[0];
    car.at("parts") = Json::array({car.at("parts")[0]});
    Json& name = car.at("parts")[0].at("name");
    const auto found = [&] {
        return findWindscreen(modelOf(car.at("parts")), vectorAt(car.at("eye"))).has_value();
    };
    name = "GEO_Windscreen_SUB0";
    CHECK(found());
    name = "Dash_Screen";
    CHECK_FALSE(found());
}

TEST_CASE("the glass to draw rain on has its front where the driver sees it") {
    std::size_t sideSheets = 0;
    std::size_t mirrored = 0;
    std::size_t backs = 0;
    for (const Json& car : cars()) {
        const Model model = modelOf(car.at("parts"));
        const Vector3 eye = vectorAt(car.at("eye"));
        const CarGlass glass = carGlass(model, eye);
        const std::optional<Windscreen> windscreen = findWindscreen(model, eye);
        REQUIRE(glass.windscreen.has_value() == windscreen.has_value());
        if (!windscreen) {
            CHECK(glass.sheets.empty());
            continue;
        }
        const std::size_t sides = findSideWindows(model, eye).size();
        REQUIRE(glass.sheets.size() == windscreen->parts.size() + sides);
        CHECK(static_cast<std::size_t>(std::ranges::count(glass.sheets, true, &CarGlass::Sheet::side)) ==
              sides);
        sideSheets += sides;
        for (const Json& part : car.at("parts"))
            mirrored += part.at("world")[0].get<double>() < 0.0;
        std::size_t next = 0;
        double fronts = 0.0;
        double area = 0.0;
        for (const CarGlass::Sheet& sheet : glass.sheets) {
            CHECK(sheet.first == next);
            next += sheet.count;
            REQUIRE(next <= glass.corners.size());
            double own = 0.0;
            double seen = 0.0;
            for (std::size_t i = sheet.first; i < sheet.first + sheet.count; i += 3) {
                const auto at = [&](std::size_t k) {
                    const auto& p = glass.corners[i + k].place;
                    return Vector3{p[0], p[1], p[2]};
                };
                const Vector3 middle = (at(0) + at(1) + at(2)) / 3.0;
                if (!sheet.side)
                    CHECK(std::abs(windscreen->onGlass(middle).z) < 0.6);
                const Vector3 front = cross(at(1) - at(0), at(2) - at(0));
                own += length(front);
                seen += dot(front, eye - middle) > 0.0 ? length(front) : 0.0;
            }
            if (sheet.side) {
                CHECK((seen > 0.3 * own) == sheet.fronts);
            } else {
                CHECK(sheet.fronts == windscreen->fronts);
                fronts += seen;
                area += own;
            }
            backs += !sheet.fronts;
        }
        CHECK(next == glass.corners.size());
        CHECK((fronts > 0.3 * area) == windscreen->fronts);
    }
    CHECK(sideSheets > 50);
    CHECK(mirrored > 20);
    CHECK(backs > 20);
}

TEST_CASE("glass that its node stretches and mirrors keeps its normals upright") {
    Json car = cars()[0];
    Json front = car.at("parts")[0];
    // A sheet that leans in a node twice as high as it is wide, and mirrored
    front["world"] = Json(placement({0.1, 0.0, 0.0}, {}, {-1.0, 2.0, 1.0}));
    front["positions"] = {-0.6, 0.45, 0.75, 0.6, 0.45, 0.75, 0.6, 0.65, 0.35, -0.6, 0.65, 0.35};
    front["indices"] = {0, 1, 2, 0, 2, 3};
    car["parts"] = Json::array({front});
    Model model = modelOf(car.at("parts"));
    for (Vertex& v : model.meshes[0].parts[0].vertices) {
        // Square to it in its own space
        const Vector3 n = normalized(cross(Vector3{1.2, 0.0, 0.0}, Vector3{1.2, 0.2, -0.4}));
        v.normal = {static_cast<float>(n.x), static_cast<float>(n.y), static_cast<float>(n.z)};
    }
    const CarGlass glass = carGlass(model, {0.3, 1.1, 0.0});
    REQUIRE(glass.windscreen);
    REQUIRE(glass.corners.size() == 6);
    const auto at = [&](std::size_t k) {
        const auto& p = glass.corners[k].place;
        return Vector3{p[0], p[1], p[2]};
    };
    const Vector3 front3 = normalized(cross(at(1) - at(0), at(2) - at(0)));
    for (const CarGlass::Corner& corner : glass.corners)
        CHECK(dot(front3, Vector3{corner.normal[0], corner.normal[1], corner.normal[2]}) ==
              doctest::Approx(1.0).epsilon(1e-6));
}
