#include "content/body_floor.hpp"
#include "content/model.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <random>
#include <string>

namespace {

struct PartReference {
    std::size_t mesh, part, vertices, indices;
    std::uint64_t positions, uvs, indexHash;
    double normalSums[6];
};
struct FloorReference {
    double floor, gap;
};
/// More than any
constexpr double kNoGap = 1e9;
struct ShapeReference {
    /// x, y and z of five triangles' corners
    float places[45];
    double gap;
    /// Over a floor 0.03 m high at the rear axle and 0.11 m at the front
    double raked;
};
struct NodeReference {
    const char* name;
    double world[16];
};
struct MaterialReference {
    const char* name;
    double color[4];
    double metallic, roughness, specular;
    double specularColor[3];
    double clearcoat, clearcoatRoughness, alphaTest;
    bool transparent, doubleSided;
    int map, normalMap;
};
struct ImageReference {
    int width, height;
    double average[4];
    std::uint64_t exact;
};
#include "model_reference.inc"

const std::filesystem::path kBonneville =
    LCD_REPOSITORY "/test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/bonneville-58.glb";

class Fnv {
public:
    template <typename T> void add(const T& value) {
        unsigned char bytes[sizeof(T)];
        std::memcpy(bytes, &value, sizeof(T));
        for (const unsigned char b : bytes)
            hash = (hash ^ b) * 0x100000001b3ULL;
    }
    std::uint64_t hash = 0xcbf29ce484222325ULL;
};

const lcd::Model& bonneville() {
    static const lcd::Model model = lcd::loadModel(kBonneville);
    return model;
}

std::vector<std::byte> bytesOf(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    std::vector<std::byte> bytes(text.size());
    std::memcpy(bytes.data(), text.data(), text.size());
    return bytes;
}

/// A GLB of this description and data
std::vector<std::byte> glb(std::string json, std::vector<float> data = {}) {
    while (json.size() % 4 != 0)
        json += ' ';
    const std::size_t binary = data.size() * sizeof(float);
    std::vector<std::byte> out;
    const auto word = [&](std::uint32_t value) {
        for (int i = 0; i < 4; i++)
            out.push_back(static_cast<std::byte>(value >> (8 * i)));
    };
    word(0x46546C67);
    word(2);
    word(static_cast<std::uint32_t>(28 + json.size() + binary));
    word(static_cast<std::uint32_t>(json.size()));
    word(0x4E4F534A);
    for (const char c : json)
        out.push_back(static_cast<std::byte>(c));
    word(static_cast<std::uint32_t>(binary));
    word(0x004E4942);
    const std::size_t at = out.size();
    out.resize(at + binary);
    if (binary > 0)
        std::memcpy(out.data() + at, data.data(), binary);
    return out;
}

/// One triangle, whose normals are its positions
std::string triangle(const std::string& accessor, const std::string& more = "") {
    return R"({"asset": {"version": "2.0"}, "buffers": [{"byteLength": 36}],
        "bufferViews": [{"buffer": 0, "byteLength": 36}], "accessors": [)" +
           accessor + R"(], "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 0}}]}])" +
           more + "}";
}
const std::string kAccessor = R"({"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3"})";
const std::vector<float> kData{0, 0, 0, 1, 0, 0, 0, 1, 0};

} // namespace

TEST_CASE("the Bonneville's meshes are the web version's") {
    const lcd::Model& model = bonneville();
    CHECK(model.meshes.size() == 50);
    CHECK(model.ignoredExtensions.empty());
    std::size_t parts = 0;
    for (const lcd::Mesh& mesh : model.meshes)
        parts += mesh.parts.size();
    REQUIRE(parts == std::size(kParts));
    for (const PartReference& expected : kParts) {
        CAPTURE(expected.mesh);
        CAPTURE(expected.part);
        const lcd::MeshPart& part = model.meshes.at(expected.mesh).parts.at(expected.part);
        CHECK(part.vertices.size() == expected.vertices);
        CHECK(part.indices.size() == expected.indices);
        Fnv positions, uvs, indices;
        double normalSums[6]{};
        for (std::size_t i = 0; i < part.vertices.size(); i++) {
            const lcd::Vertex& v = part.vertices[i];
            positions.add(v.position);
            uvs.add(v.uv);
            for (std::size_t c = 0; c < 3; c++) {
                const double value = v.normal[c];
                normalSums[c] += value;
                normalSums[3 + c] += value * static_cast<double>((i * 7) % 13) / 12.0;
            }
        }
        for (const std::uint32_t i : part.indices)
            indices.add(i);
        CHECK(positions.hash == expected.positions);
        // The web's decoder rounds 1 in 200 of them one step (1/127) differently
        const double tolerance = (2.0 + 0.01 * static_cast<double>(part.vertices.size())) / 127.0;
        for (std::size_t c = 0; c < 6; c++)
            CHECK(std::fabs(normalSums[c] - expected.normalSums[c]) < tolerance);
        CHECK(uvs.hash == expected.uvs);
        CHECK(indices.hash == expected.indexHash);
    }
}

TEST_CASE("the Bonneville's nodes are where the web version has them") {
    const lcd::Model& model = bonneville();
    const std::vector<lcd::Matrix> world = model.worldMatrices();
    REQUIRE(model.nodes.size() == std::size(kNodes));
    for (std::size_t n = 0; n < model.nodes.size(); n++) {
        CAPTURE(kNodes[n].name);
        CHECK(model.nodes[n].name == kNodes[n].name);
        for (std::size_t i = 0; i < 16; i++)
            CHECK(std::fabs(world[n][i] - kNodes[n].world[i]) < 1e-12);
    }
    CHECK(model.nodes.back().extras.find("wheelCentres") != std::string::npos);
}

TEST_CASE("the Bonneville's materials are the web version's") {
    const lcd::Model& model = bonneville();
    REQUIRE(model.materials.size() == std::size(kMaterials));
    CHECK(model.materials.size() == 37);
    const auto index = [](const std::optional<std::size_t>& t) { return t ? static_cast<int>(*t) : -1; };
    for (std::size_t i = 0; i < model.materials.size(); i++) {
        const lcd::Material& m = model.materials[i];
        const MaterialReference& expected = kMaterials[i];
        CAPTURE(expected.name);
        CHECK(m.name == expected.name);
        for (std::size_t c = 0; c < 4; c++)
            CHECK(m.baseColor[c] == expected.color[c]);
        CHECK(m.metallic == expected.metallic);
        CHECK(m.roughness == expected.roughness);
        CHECK(m.specular == expected.specular);
        for (std::size_t c = 0; c < 3; c++)
            CHECK(m.specularColor[c] == expected.specularColor[c]);
        CHECK(m.clearcoat == expected.clearcoat);
        CHECK(m.clearcoatRoughness == expected.clearcoatRoughness);
        CHECK((m.alphaMode == lcd::AlphaMode::Blend) == expected.transparent);
        CHECK((m.alphaMode == lcd::AlphaMode::Mask ? m.alphaCutoff : 0.0) == expected.alphaTest);
        CHECK(m.doubleSided == expected.doubleSided);
        CHECK(index(m.baseColorTexture) == expected.map);
        CHECK(index(m.normalTexture) == expected.normalMap);
    }
}

TEST_CASE("the Bonneville's pictures look as they do to another decoder") {
    const lcd::Model& model = bonneville();
    REQUIRE(model.images.size() == std::size(kImages));
    for (std::size_t i = 0; i < model.images.size(); i++) {
        CAPTURE(i);
        const lcd::Image& image = model.images[i];
        const ImageReference& expected = kImages[i];
        CHECK(image.width == expected.width);
        CHECK(image.height == expected.height);
        double sums[4]{};
        Fnv exact;
        for (std::size_t p = 0; p < image.pixels.size(); p++) {
            sums[p % 4] += image.pixels[p];
            exact.add(image.pixels[p]);
        }
        for (std::size_t c = 0; c < 4; c++)
            CHECK(std::fabs(sums[c] * 4.0 / static_cast<double>(image.pixels.size()) - expected.average[c]) <
                  0.5);
        if (expected.exact != 0)
            CHECK(exact.hash == expected.exact);
    }
    REQUIRE(model.textures.size() == 34);
    CHECK(model.textures[0].wrapU == lcd::Wrap::Repeat);
    CHECK(model.textures[0].mipmaps);
    CHECK(model.textures[4].wrapV == lcd::Wrap::Clamp);
    CHECK_FALSE(model.textures[4].smooth);
    CHECK_FALSE(model.textures[4].mipmaps);
}

TEST_CASE("a plain model is read, and an impossible one is refused") {
    const lcd::Model model = lcd::parseModel(glb(triangle(kAccessor), kData));
    REQUIRE(model.meshes.size() == 1);
    CHECK(model.meshes[0].parts[0].indices == std::vector<std::uint32_t>{0, 1, 2});
    CHECK(model.meshes[0].parts[0].vertices[1].position[0] == 1.0F);
    CHECK_FALSE(model.meshes[0].parts[0].material.has_value());

    const auto refused = [](const std::string& json) {
        CAPTURE(json);
        CHECK_THROWS_AS(lcd::parseModel(glb(json, kData)), std::runtime_error);
    };
    refused("[]");
    refused("{");
    refused(triangle(R"({"bufferView": 0, "componentType": 5126, "count": 4, "type": "VEC3"})"));
    refused(triangle(
        R"({"bufferView": 0, "componentType": 5126, "count": 18446744073709551615, "type": "VEC3"})"));
    refused(triangle(
        R"({"bufferView": 0, "byteOffset": 18446744073709551610, "componentType": 5126, "count": 3, "type": "VEC3"})"));
    refused(triangle(R"({"bufferView": 7, "componentType": 5126, "count": 3, "type": "VEC3"})"));
    refused(triangle(R"({"bufferView": 0, "componentType": 5126, "count": -3, "type": "VEC3"})"));
    refused(triangle(kAccessor, R"(, "extensionsRequired": ["KHR_draco_mesh_compression"])"));
    refused(triangle(kAccessor, R"(, "nodes": [{"children": [1]}, {"children": [0]}])"));
    refused(triangle(kAccessor, R"(, "nodes": [{"children": [0]}])"));
    refused(triangle(kAccessor, R"(, "nodes": [{"children": [1, 1]}, {}])"));
    refused(triangle(kAccessor, R"(, "nodes": [{"children": [2]}])"));
    refused(triangle(kAccessor, R"(, "nodes": [{"mesh": 1}])"));
    std::vector<float> notNumbers = kData;
    notNumbers[4] = std::nanf("");
    CHECK_THROWS_AS(lcd::parseModel(glb(triangle(kAccessor), notNumbers)), std::runtime_error);
    CHECK_THROWS_AS(lcd::loadModel("/no/such/file.glb"), std::runtime_error);
}

TEST_CASE("a mesh that doesn't say how it faces does as its triangles do") {
    std::string text = triangle(kAccessor);
    text.replace(text.find(R"(, "NORMAL": 0)"), 13, "");
    const lcd::Model model = lcd::parseModel(glb(text, kData));
    const lcd::MeshPart& part = model.meshes[0].parts[0];
    REQUIRE(part.vertices.size() == 3);
    for (const lcd::Vertex& v : part.vertices)
        CHECK(v.normal == std::array{0.0F, 0.0F, 1.0F});
    // Without places there is nothing to draw
    std::string lost = triangle(kAccessor);
    lost.replace(lost.find(R"("POSITION": 0, )"), 15, "");
    CHECK_THROWS_AS(lcd::parseModel(glb(lost, kData)), std::runtime_error);
}

TEST_CASE("the colours at a model's vertices are read, however the file keeps them") {
    // The triangle, then its colours in a view of their own
    const auto coloured = [](const std::string& accessor, const std::vector<float>& colours) {
        std::vector<float> data = kData;
        data.insert(data.end(), colours.begin(), colours.end());
        const std::string bytes = std::to_string(data.size() * 4);
        return lcd::parseModel(glb(R"({"asset": {"version": "2.0"}, "buffers": [{"byteLength": )" + bytes +
                                       R"(}], "bufferViews": [{"buffer": 0, "byteLength": 36}, {"buffer": 0,
            "byteOffset": 36, "byteLength": )" +
                                       std::to_string(colours.size() * 4) + R"(}], "accessors": [)" +
                                       kAccessor + ", " + accessor +
                                       R"(], "meshes": [{"primitives": [{"attributes": {"POSITION": 0,
            "NORMAL": 0, "COLOR_0": 1}}]}]})",
                                   data))
            .meshes[0]
            .parts[0]
            .colours;
    };
    using Colours = std::vector<lcd::VertexColour>;
    CHECK(lcd::parseModel(glb(triangle(kAccessor), kData)).meshes[0].parts[0].colours.empty());
    // Too much and too little are brought in; without an alpha it is there whole
    CHECK(coloured(R"({"bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC3"})",
                   {0.0F, 0.5F, 1.0F, -1.0F, 2.0F, 0.25F, 1.0F, 1.0F, 1.0F}) ==
          Colours{{0, 32768, 65535, 65535}, {0, 65535, 16384, 65535}, {65535, 65535, 65535, 65535}});
    CHECK(coloured(R"({"bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC4"})",
                   {0.0F, 0.2F, 0.4F, 0.6F, 1.0F, 1.0F, 1.0F, 0.0F, 0.0F, 0.0F, 0.0F, 1.0F}) ==
          Colours{{0, 13107, 26214, 39321}, {65535, 65535, 65535, 0}, {0, 0, 0, 65535}});
    const auto packed = [](const auto& numbers) {
        std::vector<float> out(sizeof numbers / sizeof(float));
        std::memcpy(out.data(), numbers.data(), sizeof numbers);
        return out;
    };
    CHECK(coloured(
              R"({"bufferView": 1, "componentType": 5121, "normalized": true, "count": 3, "type": "VEC4"})",
              packed(std::array<std::uint8_t, 12>{0, 1, 2, 3, 128, 254, 255, 0, 7, 8, 9, 10})) ==
          Colours{{0, 257, 514, 771}, {32896, 65278, 65535, 0}, {1799, 2056, 2313, 2570}});
    CHECK(coloured(
              R"({"bufferView": 1, "componentType": 5123, "normalized": true, "count": 3, "type": "VEC4"})",
              packed(std::array<std::uint16_t, 12>{0, 1, 2, 3, 40000, 65534, 65535, 0, 7, 8, 9, 10})) ==
          Colours{{0, 1, 2, 3}, {40000, 65534, 65535, 0}, {7, 8, 9, 10}});
    CHECK_THROWS_AS(coloured(R"({"bufferView": 1, "componentType": 5126, "count": 2, "type": "VEC3"})",
                             std::vector<float>(9, 1.0F)),
                    std::runtime_error);
}

TEST_CASE("damaged files are refused or read, and never worse") {
    const std::vector<std::byte> good = bytesOf(kBonneville);
    REQUIRE(good.size() > 7'000'000);
    for (const std::size_t size : {std::size_t{0}, std::size_t{11}, std::size_t{12}, std::size_t{19},
                                   std::size_t{5000}, good.size() / 2, good.size() - 1})
        CHECK_THROWS_AS(lcd::parseModel(std::span(good).first(size)), std::runtime_error);

    // A smaller file, so that there is time for many: every way to damage the description and the data alike
    const std::vector<std::byte> small =
        glb(triangle(kAccessor, R"(, "nodes": [{"mesh": 0, "children": [1]}, {"scale": [1, 2, 3]}])"), kData);
    std::mt19937 random(1958);
    int refused = 0;
    const auto tryIt = [&](const std::vector<std::byte>& file) {
        try {
            lcd::parseModel(file);
        } catch (const std::runtime_error&) {
            refused++;
        }
    };
    constexpr int tries = 20'000;
    for (int i = 0; i < tries; i++) {
        std::vector<std::byte> bad = small;
        for (unsigned n = 1 + random() % 4; n > 0; n--)
            bad[random() % bad.size()] = static_cast<std::byte>(random());
        tryIt(bad);
    }
    CHECK(refused > tries / 2);
    CHECK(refused < tries);
}

TEST_CASE("the Bonneville's floor is as far from its physics' as in the web version") {
    lcd::Model model = lcd::loadModel(kBonneville);
    for (const FloorReference& r : kFloors) {
        lcd::CarData car;
        car.chassis.gravityHeight = r.floor + 0.39;
        car.aero.floorHeight = -0.39;
        const auto gap = lcd::floorGap(model, car);
        REQUIRE(gap);
        CHECK(std::abs(*gap - r.gap) < 1e-9);
    }
    // Nothing to measure
    CHECK_FALSE(lcd::floorGap({}, {}));
    for (lcd::Node& node : model.nodes)
        if (node.name == "BODY")
            node.name = "SHELL";
    CHECK_FALSE(lcd::floorGap(model, {}));
}

TEST_CASE("the floor of any shape is the web version's") {
    lcd::Model model;
    model.nodes.resize(3);
    for (lcd::Node& node : model.nodes)
        node.local = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    model.nodes[0].name = "BODY";
    model.nodes[0].mesh = 0;
    model.nodes[1].name = "WHEEL_LF";
    model.nodes[1].local[14] = 1.0;
    model.nodes[2].name = "WHEEL_LR";
    model.nodes[2].local[14] = -1.0;
    model.meshes.resize(1);
    int measured = 0;
    for (const ShapeReference& shape : kShapes) {
        lcd::MeshPart part;
        for (std::uint32_t i = 0; i < 15; i++) {
            lcd::Vertex corner{};
            std::copy_n(shape.places + i * 3UL, 3, corner.position.begin());
            part.vertices.push_back(corner);
            part.indices.push_back(i);
        }
        model.meshes[0].parts = {part};
        lcd::CarData car;
        car.aero.floorHeight = 0.0;
        car.chassis.gravityHeight = 0.0;
        const auto gap = lcd::floorGap(model, car);
        REQUIRE(gap.has_value() == (shape.gap != kNoGap));
        if (!gap)
            continue;
        CHECK(std::abs(*gap - shape.gap) < 1e-12);
        car.chassis.wheelbase = 2.0;
        car.chassis.gravityHeight = 0.4;
        car.aero.map.emplace();
        car.aero.map->frontPickup = 0.11 - 0.4;
        car.aero.map->rearPickup = 0.03 - 0.4;
        const auto raked = lcd::floorGap(model, car);
        REQUIRE(raked);
        CHECK(std::abs(*raked - shape.raked) < 1e-12);
        measured++;
    }
    CHECK(measured > 25);
}
