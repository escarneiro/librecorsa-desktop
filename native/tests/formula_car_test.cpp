// The single-seaters' moving parts and their steering wheel's page beside the web's
// (tools/formula-car-reference.ts), and their livery's places
#include "content/car_livery.hpp"
#include "content/dash_page.hpp"
#include "content/formula_car.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>

namespace {

using namespace lcd;
using Json = nlohmann::json;

constexpr Matrix kStill{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(std::filesystem::path(LCD_REPOSITORY) / "native/tests/formula_car_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

std::size_t add(Model& model, const std::string& name, const Matrix& local,
                std::optional<std::size_t> parent) {
    Node node;
    node.name = name;
    node.local = local;
    node.parent = parent;
    model.nodes.push_back(node);
    const std::size_t n = model.nodes.size() - 1;
    if (parent)
        model.nodes[*parent].children.push_back(n);
    else
        model.roots.push_back(n);
    return n;
}

double apart(const Matrix& a, const Matrix& b) {
    double most = 0.0;
    for (std::size_t i = 0; i < a.size(); i++)
        most = std::max(most, std::abs(a[i] - b[i]));
    return most;
}

Json noted(const Page& page) {
    Json out = Json::array();
    for (const Stroke& s : page) {
        const Json colour{s.colour[0], s.colour[1], s.colour[2]};
        if (s.words.empty())
            out.push_back({s.box[0], s.box[1], s.box[2], s.box[3], colour});
        else
            out.push_back(
                {s.box[0], s.box[1], s.words, s.size, s.byMiddle ? "middle" : "alphabetic", colour});
    }
    return out;
}

/// What of a page of the tool's is compared: fonts by their size alone
Json noted(const Json& page) {
    Json out = Json::array();
    for (const Json& s : page) {
        if (s.size() == 5) {
            out.push_back(s);
            continue;
        }
        const std::string font = s[3].get<std::string>();
        out.push_back(
            {s[0], s[1], s[2], std::stoi(font.substr(font.find_first_of("0123456789"))), s[5], s[8]});
    }
    return out;
}

} // namespace

TEST_CASE("a single-seater's suspension follows its wheels as the web's") {
    std::size_t checked = 0;
    for (const Json& car : reference()["cars"]) {
        Model model;
        const std::size_t root = add(model, "LC26", kStill, std::nullopt);
        const std::size_t body = add(model, "BODY", kStill, root);
        for (const Json& arm : car["arms"]) {
            const std::size_t n = add(model, arm["name"], arm["local"].get<Matrix>(), body);
            model.nodes[n].extras = Json{{"arm", {{"kind", arm["kind"]}, {"tip", arm["tip"]}}}}.dump();
        }
        constexpr std::array<const char*, kWheels> kNames{"WHEEL_LF", "WHEEL_RF", "WHEEL_LR", "WHEEL_RR"};
        for (std::size_t i = 0; i < kWheels; i++) {
            const Json& c = car["centres"][i];
            add(model, kNames[i], placement({c[0], c[1], c[2]}, {}), root);
        }
        const SuspensionArms arms(model);
        for (const Json& frame : car["frames"]) {
            std::array<SuspensionArms::Hub, kWheels> hubs;
            for (std::size_t i = 0; i < kWheels; i++) {
                const Json& hub = frame["hubs"][i];
                hubs[i] = {{hub[0], hub[1], hub[2]}, hub[3]};
            }
            std::vector<CarDriver::Posed> out;
            arms.pose(hubs, inverted(frame["body"].get<Matrix>()), out);
            REQUIRE(out.size() == frame["arms"].size());
            for (std::size_t i = 0; i < out.size(); i++) {
                CAPTURE(model.nodes[out[i].node].name);
                CHECK(apart(out[i].local, frame["arms"][i].get<Matrix>()) < 1e-9);
                checked++;
            }
        }
    }
    CHECK(checked > 200);
}

TEST_CASE("a flap is painted where it lies shut, and turns from there as it opens") {
    Model model;
    const std::size_t root = add(model, "LC26", kStill, std::nullopt);
    const std::size_t body = add(model, "BODY", kStill, root);
    add(model, "STEER_BASE", kStill, body);
    const Matrix shut = placement({0.0, 0.9, -2.2}, aroundAxis({1.0, 0.0, 0.0}, 0.5));
    const Matrix open = placement({0.0, 0.92, -2.2}, aroundAxis({1.0, 0.0, 0.0}, 0.1));
    const std::size_t rear = add(model, "WING_REAR_1", shut, body);
    const std::size_t front = add(model, "FRONTWINGMOVING_FL_1", shut, body);
    Material paint;
    paint.name = kPaintZones[0];
    model.materials.push_back(paint);
    Mesh mesh;
    MeshPart part;
    part.vertices = {{{0.1F, 0.0F, 0.2F}, {0.0F, 1.0F, 0.0F}, {}}};
    part.material = 0;
    mesh.parts.push_back(part);
    for (const std::size_t n : {rear, front}) {
        model.nodes[n].extras = Json{{"aeroClosed", shut}, {"aeroOpen", open}}.dump();
        model.meshes.push_back(mesh);
        model.nodes[n].mesh = model.meshes.size() - 1;
    }
    const std::vector<Material> plain = model.materials;
    REQUIRE(isFormulaCar(model));
    dressFormula(model, plain);
    CHECK(model.nodes[2].name == "STEER");

    const auto at = [&](std::size_t n, const Matrix& place) {
        const auto& p = model.meshes[*model.nodes[n].mesh].parts[0].vertices[0].position;
        return transformed({p[0], p[1], p[2]}, place);
    };
    const Vector3 lies = transformed({0.1, 0.0, 0.2}, shut);
    const Vector3 stands = transformed({0.1, 0.0, 0.2}, open);
    const auto near = [](const Vector3& a, const Vector3& b) { return dot(a - b, a - b) < 1e-10; };
    CHECK(near(at(rear, kStill), lies));

    std::vector<CarDriver::Posed> out;
    WingFlaps(model).pose({0.0, 1.0}, out);
    std::map<std::size_t, Matrix> places;
    for (const CarDriver::Posed& one : out)
        places[one.node] = one.local;
    CHECK(near(at(rear, places.at(rear)), stands));
    CHECK((!places.contains(front) || near(at(front, places.at(front)), lies)));

    const LiverySlots slots = liverySlotsOf(model);
    REQUIRE(slots.projection != nullptr);
    CHECK(slots.projection->formula);
    CHECK(slots.projected.size() == 1);
}

TEST_CASE("a single-seater's wheel shows its flaps and what was just changed as the web's") {
    for (const Json& wheel : reference()["wheels"]) {
        WheelNotices notices;
        std::size_t noticed = 0;
        for (const Json& frame : wheel["frames"]) {
            const Json& car = frame["car"];
            DashReadings now;
            now.car.gear = car["gear"];
            now.car.rpm = car["rpm"];
            now.car.speedKmh = car["speedKmh"];
            now.lapMs = car["currentLapTimeMs"];
            now.tyres = car["tireTempsC"].get<std::array<double, 4>>();
            now.tyreWindow = car["tireOptimalTempC"].get<std::array<double, 2>>();
            const Json& sign = frame["sign"];
            now.flaps = FlapSign{sign["open"].get<bool>()        ? FlapSign::State::Open
                                 : sign["available"].get<bool>() ? FlapSign::State::Armed
                                 : sign["queued"].get<bool>()    ? FlapSign::State::Queued
                                                                 : FlapSign::State::Idle,
                                 wheel["onStraights"].get<bool>()};
            for (std::size_t i = 0; i < kNumberDials; i++)
                now.dials[i] = frame["tuner"][std::string(kTunerDialNames[i])].get<double>();
            now.energyMode = frame["tuner"]["ersMode"].get<std::string>();
            const double ms = frame["nowMs"];
            const WheelNotice* const notice = notices.look(now, ms);
            noticed += notice != nullptr ? 1 : 0;
            const Json here = noted(wheelPage(now, {8800.0, 12400.0}, ms, notice));
            const Json there = noted(frame["page"]);
            REQUIRE(here.size() == there.size());
            for (std::size_t i = 0; i < here.size(); i++)
                for (std::size_t k = 0; k < there[i].size(); k++) {
                    const bool same =
                        there[i][k].is_number()
                            ? std::abs(here[i][k].get<double>() - there[i][k].get<double>()) < 1e-9
                            : here[i][k] == there[i][k];
                    CHECK_MESSAGE(same, here[i].dump() << " for " << there[i].dump());
                }
        }
        CHECK(noticed > 15);
    }
}
