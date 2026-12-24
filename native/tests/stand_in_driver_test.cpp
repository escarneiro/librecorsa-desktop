#include "content/car_rig.hpp"
#include "content/stand_in_driver.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <string>

namespace {

using Json = nlohmann::json;

lcd::Vector3 vector(const Json& j) {
    return {j[0], j[1], j[2]};
}
lcd::Quaternion turn(const Json& j) {
    return {j[3], j[4], j[5], j[6]};
}

/// A car with nothing but a place for a driver and a steering wheel
lcd::Model carWith(const Json& eye, const Json* wheel) {
    lcd::Model model;
    model.materials.resize(3);
    lcd::Node root;
    root.name = "CAR";
    root.local = lcd::placement({}, {});
    root.extras = Json{{"cameras", {{"cockpit", {{"pos", eye}, {"pitchDeg", -4.0}, {"fov", 60.0}}}}}}.dump();
    model.nodes.push_back(root);
    if (wheel != nullptr) {
        lcd::Node steer;
        steer.name = "STEER";
        steer.local = lcd::placement(vector(*wheel), turn(*wheel));
        model.nodes.push_back(steer);
    }
    return model;
}

std::size_t at(const lcd::Model& model, const std::string& name) {
    const auto found = std::ranges::find(model.nodes, name, &lcd::Node::name);
    REQUIRE(found != model.nodes.end());
    return static_cast<std::size_t>(found - model.nodes.begin());
}

} // namespace

TEST_CASE("a stand-in driver holds the wheel as the web version's does") {
    std::ifstream file(LCD_REPOSITORY "/native/tests/stand_in_driver_reference.json");
    REQUIRE(file);
    const Json all = Json::parse(file);
    std::size_t changes = 0;
    std::size_t cuts = 0;
    std::size_t whole = 0;
    for (const Json& car : all.at("cars")) {
        lcd::Model model = carWith(car["eye"], &car["wheel"]);
        const auto driver = lcd::StandInDriver::in(model);
        REQUIRE(driver);
        std::vector<std::size_t> nodes;
        for (const std::string name : all.at("names"))
            nodes.push_back(at(model, name));
        lcd::StandInDriver::Memory memory;
        for (const Json& frame : car["frames"]) {
            const int grips = memory.grips;
            const bool broken = frame["steer"].is_null();
            const auto parts =
                driver->pose(memory, broken ? std::nan("") : frame["steer"].get<double>(), frame["dt"]);
            changes += memory.grips != grips ? 1U : 0U;
            CHECK(parts.empty() == broken);
            for (const lcd::CarDriver::Posed& part : parts)
                model.nodes[part.node].local = part.local;
            for (std::size_t i = 0; i < nodes.size(); i++) {
                const Json& theirs = frame["parts"][i];
                const lcd::Matrix expected = lcd::placement(vector(theirs), turn(theirs));
                for (std::size_t k = 0; k < 16; k++)
                    CHECK(std::abs(model.nodes[nodes[i]].local[k] - expected[k]) < 1e-6);
            }
            lcd::Matrix camera;
            for (std::size_t k = 0; k < 16; k++)
                camera[k] = frame["camera"][k];
            REQUIRE(driver->limbs().size() == 4);
            for (std::size_t i = 0; i < 4; i++) {
                const lcd::StandInDriver::Limb& limb = driver->limbs()[i];
                const bool cut = lcd::cutByNearPlane(
                    limb, lcd::multiply(lcd::inverted(camera), model.nodes[limb.node].local),
                    vector(frame["near"]));
                CHECK(cut == (frame["cut"][i] == 1));
                (cut ? cuts : whole)++;
            }
        }
    }
    CHECK(changes > 40);
    CHECK(cuts > 200);
    CHECK(whole > 200);
}

TEST_CASE("only a car with a seat and no driver gets a stand-in") {
    const Json eye{0.3, 1.0, 0.1};
    const Json wheel{0.3, 0.7, 0.55, 0.2, 0.0, 0.0, 0.98};
    lcd::Model model = carWith(eye, &wheel);
    const std::size_t before = model.nodes.size();
    const auto driver = lcd::StandInDriver::in(model);
    REQUIRE(driver);
    CHECK(model.nodes.size() == before + 9);
    CHECK(driver->head() == std::vector{at(model, "DRIVER_HELMET"), at(model, "DRIVER_NECK")});
    CHECK(driver->body().size() == 7);
    // The helmet goes round the eye
    const lcd::Matrix helmet = model.worldMatrices()[at(model, "DRIVER_HELMET")];
    CHECK(helmet[12] == doctest::Approx(0.3));
    CHECK(helmet[13] == doctest::Approx(1.005));
    CHECK(helmet[14] == doctest::Approx(0.045));
    // Each part keeps what it is made of
    for (const lcd::Node& node : model.nodes)
        if (node.mesh)
            for (const lcd::MeshPart& part : model.meshes[*node.mesh].parts)
                REQUIRE(*part.material < model.materials.size());
    const auto madeOf = [&](const char* node, std::size_t part) {
        return model.materials[*model.meshes[*model.nodes[at(model, node)].mesh].parts.at(part).material]
            .name;
    };
    CHECK(madeOf("DRIVER_HELMET", 3) == "HELMET_VISOR");
    CHECK(madeOf("DRIVER_FOREARM_R", 1) == "GLOVES");

    // Without a wheel to hold there is only the helmet
    lcd::Model wheelless = carWith(eye, nullptr);
    const auto head = lcd::StandInDriver::in(wheelless);
    REQUIRE(head);
    CHECK(head->head().size() == 1);
    CHECK(head->body().empty());
    CHECK(head->limbs().empty());
    lcd::StandInDriver::Memory memory;
    CHECK(head->pose(memory, 1.0, 0.1).empty());

    lcd::Model taken = carWith(eye, &wheel);
    taken.nodes.push_back({});
    taken.nodes.back().name = "DRIVER";
    CHECK_FALSE(lcd::StandInDriver::in(taken));
    lcd::Model seatless = carWith(eye, &wheel);
    seatless.nodes[0].extras.clear();
    CHECK_FALSE(lcd::StandInDriver::in(seatless));
}
