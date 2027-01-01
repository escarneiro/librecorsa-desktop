// A circuit's model made ready to draw, against the web's scene builder run on the same made-up models
// (tools/circuit-model-reference.ts), and the reading of a picture's alpha
#include "content/circuit_model.hpp"
#include "content/shadow_casters.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <array>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace lcd;
using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json all = [] {
        std::ifstream in(kRepository / "native/tests/circuit_model_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

std::vector<std::byte> decoded(const std::string& base64) {
    static constexpr std::string_view kDigits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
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

TrackMesh meshOf(const Json& c) {
    TrackMesh mesh;
    mesh.url = "made-up.glb";
    for (const Json& name : c.at("cutMaterials"))
        mesh.cutMaterials.push_back(name.get<std::string>());
    for (const Json& box : c.at("cutBoxes")) {
        SceneryCutBox b{};
        for (std::size_t i = 0; i < 6; i++)
            b[i] = box.at(i).get<double>();
        mesh.cutBoxes.push_back(b);
    }
    mesh.noShadowMeshes = c.value("noShadowMeshes", std::vector<std::string>{});
    mesh.roadMaterials = c.value("roadMaterials", std::vector<std::string>{});
    mesh.noShadowMaterials = c.value("noShadowMaterials", std::vector<std::string>{});
    return mesh;
}

std::string nameOf(SurfaceKind kind) {
    switch (kind) {
    case SurfaceKind::Asphalt:
        return "asphalt";
    case SurfaceKind::Kerb:
        return "kerb";
    case SurfaceKind::Gravel:
        return "gravel";
    case SurfaceKind::Grass:
        return "grass";
    case SurfaceKind::Concrete:
        return "concrete";
    default:
        return "";
    }
}

std::string nameOf(WetKind kind) {
    switch (kind) {
    case WetKind::Paint:
        return "paint";
    case WetKind::Asphalt:
        return "asphalt";
    case WetKind::Hard:
        return "hard";
    case WetKind::Metal:
        return "metal";
    case WetKind::Soft:
        return "soft";
    case WetKind::ByColour:
        return "auto";
    case WetKind::Other:
        return "generic";
    default:
        return "";
    }
}

/// Whether the node and all above it are drawn
bool drawn(const Model& model, std::size_t n) {
    for (std::optional<std::size_t> at = n; at; at = model.nodes[*at].parent)
        if (model.nodes[*at].hidden)
            return false;
    return true;
}

Image picture(int width, int height, auto alphaAt) {
    Image image;
    image.width = width;
    image.height = height;
    image.pixels.resize(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4, std::uint8_t{200});
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++)
            image.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4 + 3] =
                static_cast<std::uint8_t>(alphaAt(x, y));
    return image;
}

} // namespace

TEST_CASE("a circuit's model is made ready as the web's scene builder makes it") {
    const Json& cases = reference().at("cases");
    REQUIRE(cases.size() >= 100);
    std::size_t parts = 0;
    std::size_t casting = 0;
    std::size_t leaves = 0;
    std::size_t sparse = 0;
    std::size_t others = 0;
    std::size_t roads = 0;
    std::size_t closer = 0;
    std::size_t cables = 0;
    std::array<std::size_t, 6> surfaces{};
    std::array<std::size_t, 8> wet{};
    for (std::size_t c = 0; c < cases.size(); c++) {
        CAPTURE(c);
        const Json& expected = cases[c];
        Model model = parseModel(decoded(expected.at("glb").get<std::string>()));
        for (Texture& t : model.textures)
            t.wrapU = t.wrapV = Wrap::Clamp;
        const TrackMesh mesh = meshOf(expected);
        CHECK(isBaked(model, "roadFitted") == expected.at("roadFitted").get<bool>());
        CHECK(isBaked(model, "seamsFilled") == expected.at("seamsFilled").get<bool>());
        findCircuitCasters(model, mesh);
        prepareCircuitModel(model, mesh);
        const Json& nodes = expected.at("nodes");
        REQUIRE(nodes.size() == model.nodes.size());
        for (std::size_t n = 0; n < nodes.size(); n++) {
            CAPTURE(n);
            // Without a mesh, or not in the shown scene
            if (nodes[n].is_null())
                continue;
            REQUIRE(model.nodes[n].mesh);
            const Mesh& own = model.meshes[*model.nodes[n].mesh];
            REQUIRE(own.parts.size() == nodes[n].size());
            const bool shown = drawn(model, n);
            for (std::size_t p = 0; p < own.parts.size(); p++) {
                CAPTURE(p);
                const Json& part = nodes[n][p];
                const MeshPart& mine = own.parts[p];
                const std::vector<std::uint32_t> triangles =
                    shown ? mine.indices : std::vector<std::uint32_t>{};
                CHECK(triangles == part.at("triangles").get<std::vector<std::uint32_t>>());
                if (!part.contains("material") || triangles.empty())
                    continue;
                parts++;
                const bool casts = p < model.nodes[n].casts.size() && model.nodes[n].casts[p];
                CHECK(casts == part.at("casts").get<bool>());
                casting += casts ? 1 : 0;
                const Json& look = part.at("material");
                REQUIRE(mine.material);
                const Material& m = model.materials[*mine.material];
                CAPTURE(m.name);
                if (look.at("metalness").get<double>() >= 0) {
                    CHECK(m.metallic == look.at("metalness").get<double>());
                    CHECK(m.roughness == look.at("roughness").get<double>());
                } else {
                    CHECK(m.unlit);
                }
                const bool blend = m.alphaMode == AlphaMode::Blend;
                CHECK(blend == look.at("blend").get<bool>());
                CHECK((m.alphaMode == AlphaMode::Mask ? m.alphaCutoff : 0.0) == look.at("alphaTest").get<double>());
                CHECK(m.depthWrite == look.at("depthWrite").get<bool>());
                CHECK(m.depthBias == look.at("depthBias").get<double>());
                CHECK(m.drawOrder == look.at("order").get<int>());
                CHECK(m.leaf == look.at("leaf").get<bool>());
                CHECK(m.coverage == look.at("coverage").get<bool>());
                CHECK(m.sparse == look.at("sparse").get<bool>());
                CHECK(m.cable == look.at("cable").get<double>());
                cables += m.cable > 0.0 ? 1 : 0;
                CHECK(nameOf(m.wet) == look.at("wet").get<std::string>());
                wet[static_cast<std::size_t>(m.wet)]++;
                CHECK(nameOf(m.surface) == look.value("surface", ""));
                CHECK(m.road == look.value("road", false));
                CHECK((m.groundDetail ? m.groundDetail->tile : 0.0) == look.value("closer", 0.0));
                if (look.contains("glows") && !m.unlit)
                    CHECK((m.emissiveTexture && !m.groundDetail) == look.at("glows").get<bool>());
                if (m.groundDetail)
                    CHECK(model.textures[*m.emissiveTexture].wrapU == Wrap::Repeat);
                roads += m.road ? 1 : 0;
                closer += m.groundDetail ? 1 : 0;
                surfaces[static_cast<std::size_t>(m.surface)]++;
                leaves += m.leaf ? 1 : 0;
                sparse += m.sparse ? 1 : 0;
                others += m.coverage && !m.sparse && !m.leaf ? 1 : 0;
            }
        }
    }
    // Enough of them drawn to have tried the rules
    CHECK(parts > 500);
    CHECK(casting > 150);
    CHECK(parts - casting > 150);
    CHECK(leaves > 50);
    CHECK(sparse > 50);
    CHECK(others > 50);
    CHECK(roads > 30);
    CHECK(closer > 30);
    CHECK(cables > 30);
    for (const std::size_t kind : surfaces)
        CHECK(kind > 15);
    for (const std::size_t kind : wet)
        CHECK(kind > 5);
}

TEST_CASE("a circuit's nodes outside its scene aren't drawn") {
    // CARLA's Town13 leaves its lap's old walls in the file so
    Model model;
    model.meshes.emplace_back().parts.emplace_back().vertices.resize(3);
    for (const char* name : {"Track_Model", "Road", "Track_Collider_Wall_Left"})
        model.nodes.emplace_back().name = name;
    model.nodes[0].children = {1};
    model.nodes[1].parent = 0;
    for (const std::size_t n : {1U, 2U})
        model.nodes[n].mesh = 0;
    for (Node& node : model.nodes)
        node.local = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    model.roots = {0};
    model.scenes.push_back({"", "", {0}});
    model.shownScene = 0;
    prepareCircuitModel(model, TrackMesh{});
    CHECK_FALSE(model.nodes[0].hidden);
    CHECK_FALSE(model.nodes[1].hidden);
    CHECK(model.nodes[2].hidden);
}

TEST_CASE("a cable is as thick as its normals say, however many sides it has") {
    const auto cableOf = [](int sides, double radius) {
        Model model;
        model.materials.emplace_back().name = "bridge_cable";
        MeshPart& part = model.meshes.emplace_back().parts.emplace_back();
        part.material = 0;
        for (int i = 0; i <= sides; i++) {
            const double turned = 2.0 * std::numbers::pi * i / sides;
            const auto x = static_cast<float>(std::cos(turned));
            const auto z = static_cast<float>(std::sin(turned));
            const auto r = static_cast<float>(radius);
            for (const float y : {0.0F, 3.0F})
                part.vertices.push_back({{x * r, y, z * r}, {x, 0.0F, z}, {0.0F, 0.0F}});
        }
        for (std::uint32_t i = 0; i < static_cast<std::uint32_t>(sides); i++)
            for (const std::uint32_t corner : {0U, 1U, 2U, 2U, 1U, 3U})
                part.indices.push_back(2 * i + corner);
        Node& node = model.nodes.emplace_back();
        node.name = "Track_Model";
        node.mesh = 0;
        node.local = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
        model.roots = {0};
        prepareCircuitModel(model, TrackMesh{});
        return model.materials[*model.meshes[*model.nodes[0].mesh].parts[0].material].cable;
    };
    // The web's hexagon
    CHECK(cableOf(6, 0.03) == doctest::Approx(0.018).epsilon(1e-4));
    CHECK(cableOf(24, 0.03) == doctest::Approx(0.018).epsilon(1e-4));
    // Its edges are 4 cm long
    CHECK(cableOf(48, 0.3) == 0.0);
}

TEST_CASE("a picture's alpha tells an opaque, a cut-out and a soft one apart") {
    CHECK(alphaKind(picture(4, 4, [](int, int) { return 255; })) == AlphaKind::Opaque);
    CHECK(alphaKind(picture(300, 200, [](int x, int) { return x < 150 ? 255 : 0; })) == AlphaKind::Cutout);
    CHECK(alphaKind(picture(64, 64, [](int x, int y) { return (x * 64 + y) % 256; })) == AlphaKind::Soft);
    // Nearly all of it gone at a cut of a half: soft, or it would vanish
    CHECK(alphaKind(picture(128, 128, [](int x, int) { return x < 16 ? 100 : 0; })) == AlphaKind::Soft);
    CHECK(alphaKind(Image{}) == AlphaKind::Soft);
}

TEST_CASE("a picture's alpha is read as the web reads it in Chromium") {
    std::ifstream in(kRepository / "native/tests/alpha_kind_reference.json");
    REQUIRE(in);
    const Json all = Json::parse(in);
    const Json& cases = all.at("cases");
    REQUIRE(cases.size() > 100);
    std::size_t same = 0;
    std::size_t webp = 0;
    for (const Json& c : cases) {
        const std::string name = c.at("name").get<std::string>();
        CAPTURE(name);
        const std::vector<std::byte> file = decoded(c.at("file").get<std::string>());
        const Image image = decodeImage(file);
        // PNG and lossless WebP, at the size its name says
        CHECK(name.ends_with(" " + std::to_string(image.width) + "x" + std::to_string(image.height)));
        webp += std::string_view(reinterpret_cast<const char*>(file.data()) + 8, 4) == "WEBP" ? 1 : 0;
        const AlphaKind kind = alphaKind(image);
        const std::string said = kind == AlphaKind::Opaque ? "opaque" : kind == AlphaKind::Cutout ? "cutout" : "soft";
        CHECK(said == c.at("kind").get<std::string>());
        same += said == c.at("kind").get<std::string>() ? 1 : 0;
    }
    MESSAGE(same << " of " << cases.size() << " read alike");
    CHECK(webp > 50);
}

TEST_CASE("rain has its own way with each of a circuit's materials, but the road's is the road's") {
    Model model;
    const auto draw = [&](const std::string& top, std::size_t material) {
        MeshPart part;
        part.vertices = {
            {{0.0F, 0.0F, 0.0F}, {}, {}}, {{9.0F, 0.0F, 0.0F}, {}, {}}, {{0.0F, 0.0F, 9.0F}, {}, {}}};
        part.indices = {0, 2, 1};
        part.material = material;
        model.meshes.push_back({"", {}, {part}});
        Node node;
        node.name = top;
        node.mesh = model.meshes.size() - 1;
        node.local = {1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0, 0.0, 0.0, 0.0, 0.0, 1.0};
        model.roots.push_back(model.nodes.size());
        model.nodes.push_back(node);
    };
    for (const char* name : {"tarmac", "zebra", "house", "tarmac 2", "glass"})
        model.materials.emplace_back().name = name;
    draw("Track_Asphalt_Road", 0);
    draw("Scenery", 0);
    draw("Scenery", 1);
    draw("Scenery", 2);
    draw("Scenery", 3);
    draw("Scenery", 4);
    prepareCircuitModel(model, {});
    CHECK(model.materials[0].road);
    CHECK(model.materials[0].wet == WetKind::None);
    CHECK(model.materials[1].wet == WetKind::Paint);
    CHECK(model.materials[2].wet == WetKind::Other);
    CHECK(model.materials[3].wet == WetKind::Asphalt);
    CHECK(model.materials[4].wet == WetKind::None);
}
