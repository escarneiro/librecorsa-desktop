// Cars' materials made ready to draw, and the dirt and water on them, against the web's code run on the same
// made-up cars and drives (tools/car-finish-reference.ts)
#include "content/car_finish.hpp"
#include "sim/car_grime.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace lcd;
using Json = nlohmann::json;

Json read(const std::filesystem::path& file) {
    std::ifstream in(file);
    REQUIRE(in);
    return Json::parse(in);
}

const Json& reference() {
    static const Json all =
        read(std::filesystem::path(LCD_REPOSITORY) / "native/tests/car_finish_reference.json");
    return all;
}

std::vector<std::byte> decoded(const std::string& base64) {
    static constexpr std::string_view kDigits =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::vector<std::byte> out;
    unsigned buffer = 0;
    int bits = 0;
    for (const char c : base64) {
        if (c == '=')
            break;
        buffer = buffer << 6 | static_cast<unsigned>(kDigits.find(c));
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            out.push_back(static_cast<std::byte>((buffer >> bits) & 0xFF));
        }
    }
    return out;
}

const char* nameOf(const Material& m) {
    if (m.finish.surface == CarSurface::Glass)
        return "glass";
    if (m.finish.surface == CarSurface::Body)
        return m.finish.flake != 0.0 || m.finish.peel != 0.0 ? "paint" : "body";
    return "";
}

struct Met {
    std::size_t materials = 0;
    std::size_t lifted = 0;
    std::size_t naps = 0;
    std::size_t brushed = 0;
    std::size_t glass = 0;
    std::size_t painted = 0;
    std::size_t fillers = 0;
};

/// @param slack how far a cabin's lifted colours may be off, as a share: other decoders of JPEG files differ
/// a little
void compare(const Model& model, const Json& expected, Met& met, double slack = 0.0) {
    REQUIRE(expected.size() == model.materials.size());
    for (std::size_t i = 0; i < expected.size(); i++) {
        const Json& e = expected[i];
        // Unlit, or on nothing
        if (e.is_null())
            continue;
        const Material& m = model.materials[i];
        CAPTURE(i);
        CAPTURE(m.name);
        CHECK(m.name == e.at("name").get<std::string>());
        const auto colour = e.at("colour").get<std::array<double, 4>>();
        for (std::size_t c = 0; c < 4; c++)
            CHECK(std::abs(m.baseColor[c] - colour[c]) <= slack * colour[c]);
        CHECK(m.metallic == e.at("metalness").get<double>());
        CHECK(m.roughness == e.at("roughness").get<double>());
        CHECK(m.metalnessMapped() == e.at("metalMap").get<bool>());
        CHECK(m.roughnessMapped() == e.at("roughMap").get<bool>());
        CHECK(m.physical == e.at("physical").get<bool>());
        const auto lies = [&](const std::optional<std::size_t>& texture, const PicturePlace& place,
                              const char* key) {
            CAPTURE(key);
            REQUIRE(texture.has_value() == !e.at(key).is_null());
            if (!texture)
                return;
            const auto rows = place.rows();
            const auto at = e.at(key).get<std::array<double, 7>>();
            CHECK(model.textures[*texture].image == static_cast<std::size_t>(at[0]));
            for (std::size_t k = 0; k < 6; k++)
                CHECK(rows[k / 3][k % 3] == doctest::Approx(at[k + 1]).epsilon(1e-12));
        };
        const bool mapped = m.metalnessMapped() || m.roughnessMapped();
        lies(mapped ? m.metallicRoughnessTexture : std::nullopt, m.metallicRoughnessPlace, "metalRoughAt");
        lies(m.specularTexture, m.specularPlace, "specularAt");
        lies(m.clearcoatTexture, m.clearcoatPlace, "clearcoatAt");
        CHECK(m.clearcoat == e.at("clearcoat").get<double>());
        CHECK(m.clearcoatRoughness == e.at("clearcoatRoughness").get<double>());
        const std::array<double, 4> specular{m.specularColor[0], m.specularColor[1], m.specularColor[2],
                                             m.specular};
        CHECK(specular == e.at("specular").get<std::array<double, 4>>());
        REQUIRE(m.finish.nap.has_value() == !e.at("nap").is_null());
        if (m.finish.nap)
            CHECK(*m.finish.nap == e.at("nap").get<std::array<double, 3>>());
        CHECK(m.finish.brushed == e.at("brushed").get<bool>());
        CHECK(m.finish.reflection == e.at("reflection").get<double>());
        CHECK(m.finish.flake == e.at("flake").get<double>());
        CHECK(m.finish.peel == e.at("peel").get<double>());
        CHECK(nameOf(m) == e.at("surface").get<std::string>());
        met.materials++;
        met.lifted += e.at("lift").get<double>() > 1.0 ? 1 : 0;
        met.naps += m.finish.nap ? 1 : 0;
        met.brushed += m.finish.brushed ? 1 : 0;
        met.glass += m.finish.surface == CarSurface::Glass ? 1 : 0;
        met.painted += m.finish.flake > 0.0 ? 1 : 0;
        met.fillers +=
            m.metallicRoughnessTexture && !(m.metalnessFromTexture && m.roughnessFromTexture) ? 1 : 0;
    }
}

} // namespace

TEST_CASE("a car's materials are made ready as the web makes them") {
    const Json& models = reference().at("models");
    REQUIRE(models.size() >= 100);
    Met met;
    for (std::size_t c = 0; c < models.size(); c++) {
        CAPTURE(c);
        Model model = parseModel(decoded(models[c].at("glb").get<std::string>()));
        finishCar(model);
        compare(model, models[c].at("materials"), met);
    }
    // Enough of them to have tried the rules
    CHECK(met.materials > 800);
    CHECK(met.lifted > 20);
    CHECK(met.naps > 30);
    CHECK(met.brushed > 20);
    CHECK(met.glass > 40);
    CHECK(met.painted > 100);
    CHECK(met.fillers > 30);
}

TEST_CASE("cars of one's own are made ready as the web makes them") {
    const char* file = std::getenv("LCD_FINISH_REFERENCE");
    if (file == nullptr)
        return;
    const Json cars = read(file);
    for (const Json& car : cars.at("models")) {
        const std::string path = car.at("file").get<std::string>();
        CAPTURE(path);
        Model model = loadModel(path);
        finishCar(model);
        Met met;
        compare(model, car.at("materials"), met, 0.02);
        MESSAGE(path << ": " << met.materials << " materials, " << met.lifted << " lifted, " << met.painted
                     << " painted");
    }
}

TEST_CASE("only what the driver wears stays clean") {
    Model model;
    for (const char* name : {"a", "b", "c"})
        model.materials.emplace_back().name = name;
    const auto wearing = [&](const char* node, std::size_t material) {
        model.meshes.emplace_back().parts.emplace_back().material = material;
        Node& n = model.nodes.emplace_back();
        n.name = node;
        n.mesh = model.meshes.size() - 1;
    };
    wearing("DRIVER_body", 0);
    wearing("DRIVER_body", 1);
    wearing("door", 1);
    wearing("door", 2);
    finishCar(model);
    CHECK_FALSE(model.materials[0].finish.dirties);
    CHECK(model.materials[1].finish.dirties);
    CHECK(model.materials[2].finish.dirties);
    CHECK(model.materials[0].finish.surface == CarSurface::Body);
}

TEST_CASE("a name as long as a book is only a name") {
    Model model;
    model.materials.emplace_back().name = std::string(2'000'000, 'x') + "paint";
    finishCar(model);
    CHECK(model.materials[0].finish.flake == 0.0);
}

TEST_CASE("a car gathers dirt and water as in the web") {
    const Json& drives = reference().at("grime");
    std::size_t dirty = 0;
    std::size_t wet = 0;
    for (const Json& drive : drives) {
        CarGrime now;
        for (const Json& frame : drive) {
            GrimeSource source;
            source.tyres = frame.at("tyres").get<std::array<double, 4>>();
            source.speed = frame.at("speedMs").get<double>();
            source.mud = frame.at("mud").get<double>();
            source.rain = frame.at("rain").get<double>();
            now = grimeAfter(now, source, frame.at("seconds").get<double>());
            // The web gives neither while there is almost nothing
            if (frame.at("dirt").is_null()) {
                CHECK(now.dirt <= 1e-3);
                CHECK(now.wet <= 1e-3);
                continue;
            }
            CHECK(now.dirt == frame.at("dirt").get<double>());
            CHECK(now.wet == frame.at("wet").get<double>());
            dirty += now.dirt > 1e-3 ? 1 : 0;
            wet += now.wet > 1e-3 ? 1 : 0;
        }
    }
    CHECK(dirty > 500);
    CHECK(wet > 300);

    CarGrime rally;
    for (int i = 0; i < 1000; i++)
        rally = grimeAfter(rally, {{1.0, 1.0, 1.0, 1.0}, 60.0, 1.0, 0.0}, 0.1);
    CHECK(rally.dirt == 1.0);
}
