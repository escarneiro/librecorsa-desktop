#include "content/track_file.hpp"
#include "content/track_scenery.hpp"

#include <doctest/doctest.h>

#include <bit>
#include <cstdint>
#include <string>

namespace {

struct ShapeReference {
    const char* name;
    /// Three for each triangle
    std::size_t corners;
    std::uint64_t hash;
    double colour[3];
    double roughness, metallic;
    bool doubleSided;
};
#include "scenery_reference.inc"

/// As `Fnv` in tools/scenery-reference.ts
std::uint64_t hashOf(const lcd::MeshPart& part) {
    std::uint64_t hash = 0xcbf29ce484222325ULL;
    const auto add = [&](const auto& values) {
        for (const float value : values) {
            const auto bits = std::bit_cast<std::uint32_t>(value);
            for (int i = 0; i < 32; i += 8)
                hash = (hash ^ ((bits >> i) & 0xFFU)) * 0x100000001b3ULL;
        }
    };
    for (const std::uint32_t i : part.indices) {
        add(part.vertices[i].position);
        add(part.vertices[i].normal);
        add(part.vertices[i].uv);
    }
    return hash;
}

lcd::TrackPictures pictures() {
    const lcd::Image dot{1, 1, {255, 255, 255, 255}};
    return {dot, dot, dot, dot};
}

struct Found {
    const lcd::MeshPart& part;
    const lcd::Material& material;
};

Found find(const lcd::Model& model, const std::string& name) {
    for (const lcd::Mesh& mesh : model.meshes)
        if (mesh.name == name)
            return {mesh.parts.at(0), model.materials.at(mesh.parts.at(0).material.value())};
    FAIL("nothing called " << name);
    throw std::logic_error("unreachable");
}

template <std::size_t N>
void checkScenery(const char* file, const ShapeReference (&shapes)[N], const double (&grass)[6]) {
    const lcd::Track track(lcd::loadTrack(std::string(LCD_REPOSITORY) + file));
    const lcd::Model model = lcd::makeTrackScenery(track, pictures());
    CHECK(model.meshes.size() == N + 1);
    for (const ShapeReference& expected : shapes) {
        const std::string name = expected.name;
        CAPTURE(name);
        const auto [part, material] = find(model, name);
        CHECK(part.indices.size() == expected.corners);
        CHECK(hashOf(part) == expected.hash);
        for (std::size_t i = 0; i < 3; i++)
            CHECK(material.baseColor[i] == doctest::Approx(expected.colour[i]).epsilon(1e-5));
        // The road's is raised by what the web draws over it
        CHECK(material.roughness == (name == "Road" ? 0.86 : expected.roughness));
        CHECK(material.metallic == expected.metallic);
        CHECK(material.doubleSided == expected.doubleSided);
    }
    const auto [field, unused] = find(model, "Grass");
    for (std::size_t i = 0; i < 3; i++) {
        CHECK(field.vertices.front().position[i] == doctest::Approx(grass[i]).epsilon(1e-6));
        CHECK(field.vertices.back().position[i] == doctest::Approx(grass[3 + i]).epsilon(1e-6));
    }
}

} // namespace

TEST_CASE("the Test Pad's scenery is the web version's, to the last bit") {
    checkScenery("/test-content/tracks/test_pad/track_data.json", kTestPadShapes, kTestPadGrass);
}

TEST_CASE("so is that of a circuit with hills and banking") {
    checkScenery("/native/tests/hilly_track.json", kHillyShapes, kHillyGrass);
}

TEST_CASE("the ground faces up") {
    const lcd::Track track(lcd::loadTrack(LCD_REPOSITORY "/test-content/tracks/test_pad/track_data.json"));
    const lcd::Model model = lcd::makeTrackScenery(track, pictures());
    for (const char* name : {"Road", "Run-off", "Kerbs, red", "Kerbs, white", "Start line, light", "Grass"}) {
        CAPTURE(std::string(name));
        const lcd::MeshPart& part = find(model, name).part;
        bool up = true;
        for (std::size_t i = 0; i < part.indices.size(); i += 3) {
            const auto& a = part.vertices[part.indices[i]].position;
            const auto& b = part.vertices[part.indices[i + 1]].position;
            const auto& c = part.vertices[part.indices[i + 2]].position;
            // The height of (b - a) x (c - a)
            up = up && (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]) > 0.0F;
        }
        CHECK(up);
    }
}
