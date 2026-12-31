#include "content/car_wheels.hpp"
#include "content/model.hpp"
#include "content/stored_number.hpp"
#include "tests/base64.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <map>
#include <string>

namespace {

using Json = nlohmann::json;
using lcd::Vector3;

constexpr std::array<const char*, lcd::kWheels> kSides{"LF", "RF", "LR", "RR"};

const Json& reference() {
    static const Json all = [] {
        std::ifstream file(LCD_REPOSITORY "/native/tests/car_wheels_reference.json");
        REQUIRE(file);
        return Json::parse(file);
    }();
    return all;
}

Vector3 wide(const std::array<float, 3>& v) {
    return {v[0], v[1], v[2]};
}

Vector3 vector(const Json& j, std::size_t from) {
    return {j[from], j[from + 1], j[from + 2]};
}

/// The parts that aren't whole, without the discs that the wheels' own code adds
std::map<std::pair<std::size_t, std::size_t>, double> own(const std::vector<lcd::PartShare>& shares,
                                                          std::size_t nodes) {
    std::map<std::pair<std::size_t, std::size_t>, double> out;
    for (const lcd::PartShare& part : shares)
        if (part.at.node < nodes && part.share != 1.0)
            CHECK(out.insert({{part.at.node, part.at.part}, part.share}).second);
    return out;
}

TEST_CASE("a car's wheels are made ready and blurred as the web version does") {
    std::size_t straightened = 0;
    std::size_t refined = 0;
    std::size_t discs = 0;
    std::size_t gone = 0;
    std::size_t fading = 0;
    const Json& models = reference().at("models");
    REQUIRE(models.size() == 24);
    for (std::size_t c = 0; c < models.size(); c++) {
        CAPTURE(c);
        const Json& theirs = models[c];
        const lcd::Model before = lcd::parseModel(decoded(theirs["glb"].get<std::string>()));
        lcd::Model model = before;
        // By where it is in the picture, which straightening leaves and which halves with an edge
        const auto colourOf = [](const lcd::Vertex& v) {
            const std::uint16_t x = lcd::storedShare(0.5 + v.uv[0] / 8.0);
            return lcd::VertexColour{x, static_cast<std::uint16_t>(65535 - x), 1000, 65535};
        };
        for (lcd::Mesh& mesh : model.meshes)
            for (lcd::MeshPart& part : mesh.parts)
                for (const lcd::Vertex& v : part.vertices)
                    part.colours.push_back(colourOf(v));
        lcd::CarWheels wheels(model);

        const std::vector<lcd::Matrix> world = model.worldMatrices();
        for (const Json& part : theirs["parts"]) {
            const std::size_t node = part["at"][0];
            const std::size_t piece = part["at"][1];
            CAPTURE(model.nodes[node].name);
            const lcd::MeshPart& ours = model.meshes[*model.nodes[node].mesh].parts.at(piece);
            const lcd::MeshPart& was = before.meshes[*before.nodes[node].mesh].parts.at(piece);
            REQUIRE(ours.indices.size() == part["indices"].get<std::size_t>());
            refined += ours.indices.size() != was.indices.size() ? 1U : 0U;
            REQUIRE(ours.colours.size() == ours.vertices.size());
            if (ours.indices.size() != was.indices.size())
                for (std::size_t i = 0; i < ours.vertices.size(); i++)
                    for (std::size_t k = 0; k < 4; k++)
                        CHECK(std::abs(ours.colours[i][k] - colourOf(ours.vertices[i])[k]) <= 2);
            straightened += before.nodes[node].parent != model.nodes[node].parent ||
                                    before.nodes[node].local != model.nodes[node].local
                                ? 1U
                                : 0U;
            const lcd::Matrix& m = world[node];
            const Vector3 x = lcd::column(m, 0);
            const Vector3 y = lcd::column(m, 1);
            const Vector3 z = lcd::column(m, 2);
            for (const Json& corner : part["corners"]) {
                const lcd::Vertex& v = ours.vertices.at(ours.indices.at(corner[0].get<std::size_t>()));
                CHECK(distance(transformed(wide(v.position), m), vector(corner, 1)) < 1e-6);
                const Vector3 facing =
                    cross(y, z) * v.normal[0] + cross(z, x) * v.normal[1] + cross(x, y) * v.normal[2];
                CHECK(distance(normalized(facing), vector(corner, 4)) < 1e-5);
                CHECK(std::abs(v.uv[0] - corner[7].get<double>()) < 1e-6);
                CHECK(std::abs(v.uv[1] - corner[8].get<double>()) < 1e-6);
            }
        }

        std::map<std::string, std::size_t> discOf;
        for (std::size_t w = 0; w < lcd::kWheels; w++) {
            CAPTURE(kSides[w]);
            const Json wheel = theirs["wheels"].value(kSides[w], Json::object());
            const Json tyre = wheel.value("tyre", Json());
            REQUIRE(wheels.tyres()[w].has_value() == !tyre.is_null());
            if (const auto& ours = wheels.tyres()[w]) {
                CHECK(ours->at.node == tyre["at"][0].get<std::size_t>());
                CHECK(ours->at.part == tyre["at"][1].get<std::size_t>());
                CHECK(ours->radius == doctest::Approx(tyre["radius"].get<double>()).epsilon(1e-8));
                CHECK(ours->halfWidth == doctest::Approx(tyre["halfWidth"].get<double>()).epsilon(1e-8));
                CHECK(ours->bead == doctest::Approx(tyre["section"][0].get<double>()).epsilon(1e-6));
                CHECK(ours->shoulder == doctest::Approx(tyre["section"][1].get<double>()).epsilon(1e-6));
                CHECK(ours->crown == doctest::Approx(tyre["section"][2].get<double>()).epsilon(1e-6));
            }
            const Json disc = wheel.value("disc", Json());
            const std::string name = std::string("WHEEL_") + kSides[w] + "_BLURDISC";
            const auto made = std::ranges::find(model.nodes, name, &lcd::Node::name);
            REQUIRE((made != model.nodes.end()) == !disc.is_null());
            if (disc.is_null())
                continue;
            discs++;
            discOf[kSides[w]] = static_cast<std::size_t>(made - model.nodes.begin());
            CHECK(std::abs(made->local[12] - disc["face"].get<double>()) < 1e-6);
            const lcd::MeshPart& part = model.meshes[*made->mesh].parts.at(0);
            const lcd::Material& material = model.materials[*part.material];
            for (std::size_t i = 0; i < 3; i++)
                CHECK(material.baseColor[i] ==
                      doctest::Approx(disc["colour"][i].get<double>()).epsilon(1e-6));
            CHECK(material.metallic == disc["metalness"].get<double>());
            CHECK(material.roughness == disc["roughness"].get<double>());
            CHECK(part.indices.size() == 96);
            std::size_t next = 0;
            for (std::size_t k = 0; k < part.indices.size(); k++) {
                if (k >= 6 && k % 13 != 0)
                    continue;
                const Json& corner = disc["corners"].at(next++);
                const lcd::Vertex& v = part.vertices.at(part.indices[k]);
                CHECK(distance(wide(v.position), vector(corner, 0)) < 1e-6);
                CHECK(distance(wide(v.normal), vector(corner, 3)) < 1e-6);
                CHECK(std::abs(v.uv[0] - corner[6].get<double>()) < 1e-6);
                CHECK(std::abs(v.uv[1] - corner[7].get<double>()) < 1e-6);
            }
        }

        for (const Json& now : theirs["speeds"]) {
            const double speed = now["speed"];
            CAPTURE(speed);
            const auto shares = wheels.shares({speed, speed, speed, speed});
            const auto ours = own(shares, before.nodes.size());
            REQUIRE(ours.size() == now["shares"].size());
            for (const Json& part : now["shares"]) {
                const auto found = ours.find({part[0].get<std::size_t>(), part[1].get<std::size_t>()});
                REQUIRE(found != ours.end());
                CHECK(found->second == doctest::Approx(part[2].get<double>()).epsilon(1e-8));
                (found->second == 0.0 ? gone : fading)++;
            }
            for (const auto& [side, opacity] : now["discs"].items()) {
                const auto found =
                    std::ranges::find(shares, discOf.at(side), [](const auto& s) { return s.at.node; });
                // One that is whole may be left out
                const double share = found == shares.end() ? 1.0 : found->share;
                CHECK(0.82 * share == doctest::Approx(opacity.get<double>()).epsilon(1e-8));
            }
        }
    }
    CHECK(straightened > 50);
    CHECK(refined > 30);
    CHECK(discs > 8);
    CHECK(gone > 200);
    CHECK(fading > 50);
}

TEST_CASE("a tilted wheel's blurred rim stays one when it is straightened") {
    // Not so in the web version, which leaves its parts behind: they would show at rest and go at speed
    std::size_t tried = 0;
    for (const Json& theirs : reference().at("models")) {
        lcd::Model model = lcd::parseModel(decoded(theirs["glb"].get<std::string>()));
        const auto rim = std::ranges::find(model.nodes, "WHEEL_LF_RIMBLUR", &lcd::Node::name);
        const auto tyre = std::ranges::find(model.nodes, "WHEEL_LF_TYRE", &lcd::Node::name);
        if (rim == model.nodes.end() || !rim->mesh || tyre == model.nodes.end())
            continue;
        // One of its parts below another, and the whole wheel tilted
        const auto at = static_cast<std::size_t>(rim - model.nodes.begin());
        lcd::Model level = model;
        lcd::CarWheels asItWas(level);
        const lcd::Matrix tilt = lcd::placement({}, lcd::normalized(lcd::Quaternion{0.0, 0.05, 0.0, 1.0}));
        for (const std::size_t child : model.nodes[*rim->parent].children)
            model.nodes[child].local = lcd::multiply(tilt, model.nodes[child].local);
        lcd::Node nested;
        nested.name = "blurred";
        nested.local = lcd::placement({}, {});
        nested.mesh = model.nodes[at].mesh;
        nested.parent = at;
        model.nodes.push_back(nested);
        const std::size_t below = model.nodes.size() - 1;
        model.nodes[at].children.push_back(below);

        lcd::CarWheels wheels(model);
        // Still drawn in the same place, both of them
        const std::vector<lcd::Matrix> world = model.worldMatrices();
        const auto corner = [&](std::size_t node) {
            return transformed(wide(model.meshes[*model.nodes[node].mesh].parts[0].vertices[0].position),
                               world[node]);
        };
        CHECK(distance(corner(at), corner(below)) < 1e-6);
        const auto shareAt = [](lcd::CarWheels& of, double speed, std::size_t node) {
            for (const lcd::PartShare& part : of.shares({speed, speed, speed, speed}))
                if (part.at.node == node)
                    return part.share;
            return 1.0;
        };
        CHECK(shareAt(wheels, 0.0, at) == 0.0);
        CHECK(shareAt(wheels, 0.0, below) == 0.0);
        // Where there are no spokes that it could stand for, it never comes
        const double blurred = shareAt(asItWas, 30.0, at);
        CHECK(shareAt(wheels, 30.0, at) == blurred);
        CHECK(shareAt(wheels, 30.0, below) == blurred);
        tried += blurred == 1.0 ? 1U : 0U;
    }
    CHECK(tried > 0);
}

TEST_CASE("a wheel is drawn turning as the web version draws it") {
    for (const Json& drive : reference().at("spins")) {
        lcd::DrawnSpin spin;
        for (const Json& now : drive) {
            const double drawn = spin.next(lcd::kRightRear, now[0], now[1], 0.33, now[2]);
            // They wrap round at the same place, but for rounding
            CHECK(std::abs(std::remainder(drawn - now[3].get<double>(), 6.283185307179586)) < 1e-6);
        }
    }
}

} // namespace
