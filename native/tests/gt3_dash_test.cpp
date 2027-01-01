// The dashes of the GT3 cars that come with the game, against the web's own code
// (tools/gt3-dash-reference.ts)
#include "content/car_dash.hpp"
#include "content/car_mirrors.hpp"
#include "content/gt3_dash.hpp"
#include "sim/drive_state.hpp"
#include "sim/race.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>

namespace {

using namespace lcd;
using Json = nlohmann::json;

const Matrix kStill{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

Matrix movedTo(const Json& place) {
    Matrix out = kStill;
    for (std::size_t i = 0; i < 3; i++)
        out[12 + i] = place[i].get<double>();
    return out;
}

/// CAR with a BODY, and on that a node for each part
Model carWith(const Json& parts, const Json& body) {
    Model model;
    model.nodes.resize(2);
    model.nodes[0].name = "CAR";
    model.nodes[0].local = kStill;
    model.nodes[0].children = {1};
    model.nodes[1].name = "BODY";
    model.nodes[1].local = movedTo(body);
    model.nodes[1].parent = 0;
    model.roots = {0};
    for (const Json& from : parts) {
        Material material;
        material.name = from["material"].get<std::string>();
        model.materials.push_back(material);
        MeshPart part;
        part.material = model.materials.size() - 1;
        const Json& at = from["triangles"]["at"];
        const Json& uv = from["triangles"]["uv"];
        for (std::size_t i = 0; 3 * i < at.size(); i++) {
            part.vertices.push_back(
                {{at[3 * i], at[3 * i + 1], at[3 * i + 2]}, {}, {uv[2 * i], uv[2 * i + 1]}});
            part.indices.push_back(static_cast<std::uint32_t>(i));
        }
        model.meshes.push_back({"part", {}, {part}});
        Node node;
        node.name = "PART";
        node.local = movedTo(from["place"]);
        node.parent = 1;
        node.mesh = model.meshes.size() - 1;
        model.nodes[1].children.push_back(model.nodes.size());
        model.nodes.push_back(node);
    }
    return model;
}

DashReadings readingsOf(const Json& t) {
    const auto maybe = [](const Json& v) {
        return v.is_null() ? std::nullopt : std::optional(v.get<double>());
    };
    DashReadings out;
    out.car.rpm = t["rpm"];
    out.car.gear = t["gear"];
    out.car.speedKmh = t["speedKmh"];
    out.car.fuel = t["fuelKg"];
    out.lap = t["lapCount"];
    out.lapMs = t["currentLapTimeMs"];
    out.lastMs = maybe(t["lastLapTimeMs"]);
    out.bestMs = maybe(t["bestLapTimeMs"]);
    out.deltaMs = maybe(t["deltaMs"]);
    out.tyres = t["tyres"].get<std::array<double, 4>>();
    out.tyreWindow = t["window"].get<std::array<double, 2>>();
    if (t.contains("wear")) {
        out.tyreWear = t["wear"].get<std::array<double, 4>>();
        out.charge = t["charge"];
        out.motorPower = t["motorKw"];
    }
    out.tractionControl = t["tc"].get<int>();
    out.abs = t["abs"].get<int>();
    out.engineMap = t["map"];
    out.brakeBias = t["bias"];
    out.tractionWorks = t["tcWorks"];
    out.absWorks = t["absWorks"];
    if (const Json& race = t["race"]; !race.is_null()) {
        out.raceLap = race["lap"].get<int>();
        out.position = race["position"].get<std::size_t>();
        out.yellow = race["yellow"];
    }
    if (const Json& from = t["damage"]; !from.is_null()) {
        DamageReading& d = out.damage.emplace();
        d.front = from["front"];
        d.rear = from["rear"];
        d.left = from["left"];
        d.right = from["right"];
        d.suspension = from["suspension"].get<std::array<double, 4>>();
        d.punctured = from["punctured"].get<std::array<bool, 4>>();
        d.overall = from["overall"];
        d.out = from["terminal"];
    }
    if (const Json& call = t["call"]; !call.is_null())
        out.call = std::make_shared<const LimitsCall>(LimitsCall{
            .kind = call["kind"] == "penalty" ? LimitsCall::Kind::Penalty : LimitsCall::Kind::Warning,
            .text = call["text"],
            .detail = {},
            .wall = false});
    return out;
}

/// As the tool's canvas notes it, where a letter is 0.6 of its size wide
Json noted(const Page& page) {
    Json out = Json::array();
    for (const Stroke& s : page) {
        const Json colour{s.colour[0], s.colour[1], s.colour[2]};
        if (s.words.empty() && s.size == 0) {
            out.push_back({s.box[0], s.box[1], s.box[2], s.box[3], colour});
            continue;
        }
        CHECK(s.byMiddle);
        CHECK(s.align == Stroke::Align::Centre);
        if (s.plate > 0.0) {
            const double wide =
                std::min(s.widest, static_cast<double>(s.words.size() -
                                                       (s.words.find("°") == std::string::npos ? 0 : 1)) *
                                           s.size * 0.6 +
                                       s.plate);
            out.push_back(
                {s.box[0] - wide / 2.0, s.box[1] - s.size / 2.0 - 1.0, wide, s.size + 2.0, Json{0, 0, 0}});
        }
        out.push_back({s.box[0], s.box[1], s.words, s.size, s.widest, colour});
    }
    return out;
}

bool alike(const Json& a, const Json& b, double tolerance) {
    if (a.is_number() && b.is_number())
        return std::abs(a.get<double>() - b.get<double>()) <= tolerance;
    if (!a.is_array() || !b.is_array())
        return a == b;
    return a.size() == b.size() &&
           std::ranges::equal(a, b, [&](const Json& x, const Json& y) { return alike(x, y, tolerance); });
}

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/gt3_dash_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

Json sheetAt(const char* material, double x, double y, double z, double w, double h) {
    const Json at{x, y, z, x, y + h, z, x + w, y + h, z, x, y, z, x + w, y + h, z, x + w, y, z};
    return {{"material", material},
            {"place", {0, 0, 0}},
            {"triangles", {{"at", at}, {"uv", {0, 0, 0, 1, 1, 1, 0, 0, 1, 1, 1, 0}}}}};
}

} // namespace

TEST_CASE("the GT3 dashes show what the web's do, where the web's do") {
    std::size_t pages = 0;
    std::size_t lenses = 0;
    for (const Json& car : reference()["cars"]) {
        CAPTURE(&car - &reference()["cars"][0]);
        Model model = carWith(car["parts"], car["body"]);
        const std::size_t nodes = model.nodes.size();
        const bool inWheel = car["kind"] == "lmdh";
        if (inWheel)
            model.nodes[1].name = "STEER";
        const CarLook::WheelPage wheel{"light_004", {"light_006"}};
        const CarDash dash(model, car["revLights"].get<std::array<double, 2>>(), inWheel ? &wheel : nullptr);
        if (inWheel)
            CHECK(model.meshes[*model.nodes[4].mesh].parts[0].indices.empty());

        // The page's screen, as it is now
        const std::size_t at = car["overlay"] ? nodes : 3;
        REQUIRE(at < model.nodes.size());
        const MeshPart& part = model.meshes[*model.nodes[at].mesh].parts[0];
        const Material& glass = model.materials[*part.material];
        REQUIRE(glass.emissiveTexture);
        CHECK_FALSE(glass.baseColorTexture);
        CHECK(glass.roughness == doctest::Approx(0.18));
        const Image& blank = model.images[model.textures[*glass.emissiveTexture].image];
        CHECK(Json{blank.width, blank.height} == car["size"]);
        Json places = Json::array();
        Json uv = Json::array();
        // Triangles may begin at another corner
        for (const std::uint32_t i : part.indices) {
            places.push_back({part.vertices[i].position[0], part.vertices[i].position[1],
                              part.vertices[i].position[2], part.vertices[i].uv[0],
                              1.0 - part.vertices[i].uv[1]});
        }
        REQUIRE(places.size() * 3 == car["at"].size());
        for (std::size_t i = 0; i < places.size(); i++) {
            bool found = false;
            for (std::size_t k = i / 3 * 3; k < i / 3 * 3 + 3; k++)
                found = found || alike(places[i],
                                       {car["at"][3 * k], car["at"][3 * k + 1], car["at"][3 * k + 2],
                                        car["uv"][2 * k], car["uv"][2 * k + 1]},
                                       2e-5);
            CHECK(found);
        }

        CarDash::Memory memory;
        Json shown;
        for (const Json& frame : car["frames"]) {
            CAPTURE(&frame - &car["frames"][0]);
            CarSurroundings day;
            day.sunElevationDeg = 90.0;
            const CarDash::Frame now =
                dash.update(memory, readingsOf(frame["car"]), day, frame["seconds"].get<double>());
            CHECK(now.screens.size() <= 1);
            for (const CarDash::Change& change : now.screens) {
                CHECK(change.texture == *glass.emissiveTexture);
                CHECK(change.units == (inWheel          ? std::array{800, 520}
                                       : car["overlay"] ? std::array{880, 600}
                                                        : std::array{800, 600}));
                CHECK(Json{change.width, change.height} == car["size"]);
                shown = noted(change.page);
            }
            if (const Json& page = frame["page"]; !page.is_null()) {
                const bool same = alike(shown, page, 1e-3);
                CHECK(same);
                if (!same && shown.size() == page.size())
                    for (std::size_t i = 0; i < page.size(); i++)
                        if (!alike(shown[i], page[i], 1e-3)) {
                            MESSAGE(shown[i].dump(), " there ", page[i].dump());
                            break;
                        }
                pages++;
            }
            REQUIRE_FALSE(now.glow.empty());
            CHECK(now.glow[0].node == at);
            CHECK(now.glow[0].light[1] == doctest::Approx(car["glow"].get<double>()));
            if (const Json& lights = frame["lights"]; !lights.is_null()) {
                // The tool's lenses are in the order of its mesh, ours from the driver's left
                std::vector<std::pair<double, Json>> there;
                for (std::size_t i = 0; i < lights.size(); i++)
                    there.push_back({-car["parts"][2]["triangles"]["at"][36 * i].get<double>(), lights[i]});
                std::ranges::sort(there, {}, &std::pair<double, Json>::first);
                REQUIRE(now.glow.size() == 1 + there.size());
                for (std::size_t i = 0; i < there.size(); i++) {
                    const PartGlow& glow = now.glow[1 + i];
                    CHECK(alike(Json(glow.light), there[i].second, 1e-4));
                    CHECK(glow.through == PartGlow::Through::Nothing);
                    // And each has its own triangles
                    const MeshPart& lens = model.meshes[*model.nodes[glow.node].mesh].parts[glow.part];
                    CHECK(lens.indices.size() == 12);
                    for (const std::uint32_t v : lens.indices)
                        CHECK(std::abs(lens.vertices[v].position[0] + there[i].first) < 0.0065);
                    lenses++;
                }
            }
        }
    }
    CHECK(pages > 200);
    CHECK(lenses > 1000);
}

TEST_CASE("a GT3 dash's glow goes down at night, and a car without one has none") {
    Model amg = carWith(
        Json::array({sheetAt("other", 0, 0, 0, 1, 1), sheetAt("dash_lcd_page", 0.3, 0.7, 0.3, 0.12, 0.09)}),
        {0, 0, 0});
    const CarDash dash(amg, {6000.0, 7000.0});
    CarDash::Memory memory;
    CarSurroundings night;
    night.sunElevationDeg = -30.0;
    CHECK(dash.update(memory, {}, night, 0.01).glow.at(0).light[0] == doctest::Approx(1.5 * 0.4));
    Model plain = carWith(Json::array({sheetAt("other", 0, 0, 0, 1, 1)}), {0, 0, 0});
    const std::size_t materials = plain.materials.size();
    CarDash::Memory none;
    CHECK(CarDash(plain, {6000.0, 7000.0}).update(none, {}, night, 0.01).glow.empty());
    CHECK(plain.materials.size() == materials);
}

TEST_CASE("the GT3 dashes' readings are the drive's") {
    DriveState car;
    car.aids.traction = 4;
    car.aids.abs = 7;
    car.engineMap = 3;
    car.brakeBias = 61.5;
    DashReadings now = dashReadingsOf(car, 0.25);
    CHECK(now.tractionControl == 4);
    CHECK(now.abs == 7);
    CHECK(now.engineMap == 3.0);
    CHECK(now.brakeBias == 61.5);
    CHECK_FALSE(now.tractionWorks);
    CHECK_FALSE(now.absWorks);
    CHECK_FALSE(now.raceLap);
    CHECK_FALSE(now.position);
    CHECK_FALSE(now.yellow);
    CHECK_FALSE(now.damage);
    CHECK(now.call == nullptr);

    // A hair's cut doesn't count
    car.traction = 0.99;
    CHECK_FALSE(dashReadingsOf(car, {}).tractionWorks);
    car.traction = 0.9;
    car.brakes = 0.8;
    car.damage = DamageReading{.front = 0.4};
    car.limits.call = std::make_shared<const LimitsCall>();
    RaceState race;
    race.lap = 5;
    race.yellow = Yellow::Double;
    car.race = std::make_shared<const RaceState>(race);
    now = dashReadingsOf(car, {});
    CHECK(now.tractionWorks);
    CHECK(now.absWorks);
    CHECK(now.raceLap == 5);
    // Nobody's place
    CHECK_FALSE(now.position);
    CHECK(now.yellow);
    REQUIRE(now.damage);
    CHECK(now.damage->front == 0.4);
    CHECK(now.call == car.limits.call);
    race.position = 2;
    car.race = std::make_shared<const RaceState>(race);
    CHECK(dashReadingsOf(car, {}).position == 2);
}

TEST_CASE("a GT3 dash's glass is dark, its own, and drawn anew twenty times a second at most") {
    Model model = carWith(
        Json::array({sheetAt("MI_Mercedes_AMG_GT3_Evo_Cockpit_Screen", 0.3, 0.7, 0.3, 0.12, 0.09),
                     sheetAt("MI_Mercedes_AMG_GT3_Evo_Interactive_Lights", 0.35, 0.82, 0.16, 0.01, 0.01)}),
        {0, 0, 0});
    model.images.push_back({1, 1, {1, 2, 3, 255}});
    model.textures.push_back({});
    Material& photo = model.materials[0];
    photo.baseColorTexture = photo.emissiveTexture = 0;
    photo.metallic = 1.0;
    for (Mesh& mesh : model.meshes)
        mesh.parts[0].geometry = "shared";
    // Another node shows the same meshes, and keeps them as they are
    for (const std::size_t mesh : {0U, 1U}) {
        Node twin;
        twin.name = "TWIN";
        twin.local = kStill;
        twin.mesh = mesh;
        model.roots.push_back(model.nodes.size());
        model.nodes.push_back(twin);
    }
    const CarDash dash(model, {6000.0, 7000.0});
    const MeshPart& part = model.meshes[*model.nodes[2].mesh].parts[0];
    CHECK(part.geometry.empty());
    const Material& glass = model.materials[*part.material];
    CHECK_FALSE(glass.baseColorTexture);
    CHECK(glass.baseColor[0] == doctest::Approx(0.02));
    CHECK(glass.emissive[1] == 1.0);
    CHECK(glass.metallic == 0.0);
    const MeshPart& lens = model.meshes[*model.nodes[3].mesh].parts[0];
    CHECK(lens.geometry.empty());
    const Material& light = model.materials[*lens.material];
    CHECK(light.unlit);
    CHECK(light.doubleSided);
    CHECK(light.baseColor[0] == 0.0);
    for (const std::size_t twin : {4U, 5U}) {
        const MeshPart& kept = model.meshes[*model.nodes[twin].mesh].parts[0];
        CHECK(kept.geometry == "shared");
        CHECK(kept.material == twin - 4);
    }

    CarDash::Memory memory;
    DashReadings now;
    int drawn = 0;
    for (int i = 0; i < 100; i++) {
        now.lapMs += 10.0;
        drawn += static_cast<int>(dash.update(memory, now, {}, 0.01).screens.size());
    }
    CHECK(drawn == 20);
    // And not at all while nothing on it changes
    for (int i = 0; i < 20; i++)
        dash.update(memory, now, {}, 0.01);
    for (int i = 0; i < 20; i++)
        CHECK(dash.update(memory, now, {}, 0.01).screens.empty());
}

TEST_CASE("the M4's page hangs on its body") {
    for (const Json& car : reference()["cars"]) {
        if (!car["overlay"])
            continue;
        Model model = carWith(car["parts"], car["body"]);
        const std::size_t page = model.nodes.size();
        const CarDash dash(model, {6000.0, 7000.0});
        REQUIRE(model.nodes.size() == page + 1);
        CHECK(model.nodes[page].parent == 1);
        CHECK(model.nodes[1].children.back() == page);
        CHECK(model.worldMatrices()[page][12] == doctest::Approx(car["body"][0].get<double>()));
        const MeshPart& part = model.meshes[*model.nodes[page].mesh].parts[0];
        // Each triangle's front is the side that the driver sees
        for (std::size_t i = 0; i < part.indices.size(); i += 3) {
            const auto at = [&](std::size_t k) {
                const auto& p = part.vertices[part.indices[i + k]].position;
                return Vector3{p[0], p[1], p[2]};
            };
            const Vector3 front = cross(at(1) - at(0), at(2) - at(0));
            CHECK(dot(front, Vector3{0.311, 0.96, -0.39} - at(0)) > 0.0);
        }
    }
}

TEST_CASE("the AMG GT3's glass is a mirror without a mark, in no other car") {
    const Json glass = sheetAt("WorldGridMaterial", 0.85, 0.86, 0.05, 0.15, 0.09);
    const Json lights = sheetAt("MI_Mercedes_AMG_GT3_Evo_Interactive_Lights", 0.35, 0.82, 0.16, 0.1, 0.01);
    const Vector3 eye{0.38, 0.95, -0.55};
    Model amg = carWith(Json::array({glass, lights}), {0, 0, 0});
    // After its dash has been made, as the program does it
    const CarDash dash(amg, {6000.0, 7000.0});
    const CarMirrors mirrors(amg, eye);
    REQUIRE(mirrors.live());
    CHECK(mirrors.corners().size() == 6);
    CHECK(mirrors.coverSides());
    REQUIRE(mirrors.parts().size() == 1);
    CHECK(mirrors.parts()[0].node == 2);
    Model other = carWith(Json::array({glass}), {0, 0, 0});
    CHECK_FALSE(CarMirrors(other, eye).live());
}
