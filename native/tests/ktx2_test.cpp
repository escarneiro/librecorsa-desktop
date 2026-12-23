// KTX2 pictures, against the web's own loader (tools/ktx2-reference.ts)
#include "content/circuit_model.hpp"
#include "content/ktx2.hpp"
#include "content/model.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>

namespace {

using namespace lcd;
using Json = nlohmann::json;
namespace fs = std::filesystem;

const fs::path kTests = fs::path(LCD_REPOSITORY) / "native/tests";

/// Pictures of one's own can be checked instead: the tool's FOLDER, and what it printed
fs::path orElse(const char* name, const fs::path& usual) {
    const char* other = std::getenv(name);
    return other != nullptr ? fs::path(other) : usual;
}

std::vector<std::byte> bytesOf(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    REQUIRE_MESSAGE(in, file.string());
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    const auto bytes = std::as_bytes(std::span(text));
    return {bytes.begin(), bytes.end()};
}

std::vector<std::byte> picture(const std::string& name) {
    return bytesOf(kTests / "ktx2" / name);
}

std::string hashOf(const std::vector<std::uint8_t>& bytes) {
    std::uint32_t h = 0x811c9dc5u;
    for (const std::uint8_t b : bytes)
        h = (h ^ b) * 0x01000193u;
    char text[9];
    std::snprintf(text, sizeof text, "%08x", static_cast<unsigned>(h));
    return text;
}

const char* nameOf(Image::Packing packing) {
    constexpr const char* kNames[] = {"rgba", "bc1", "bc3", "bc7"};
    return kNames[static_cast<int>(packing)];
}

template <class T> void put(std::vector<std::byte>& file, std::size_t at, T value) {
    REQUIRE(at + sizeof value <= file.size());
    std::memcpy(file.data() + at, &value, sizeof value);
}

/// A model of one triangle whose texture has these sources, each a picture of its own
std::vector<std::byte> modelWith(const std::string& texture, const std::vector<std::vector<std::byte>>& pictures,
                                 const std::string& required = "[]") {
    std::vector<std::byte> bin(3 * 3 * 4 + 3 * 3 * 4);
    const float corners[] = {0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 1, 0, 0, 1};
    std::memcpy(bin.data(), corners, sizeof corners);
    std::string views = R"({"buffer": 0, "byteLength": 72})";
    std::string images;
    for (const auto& p : pictures) {
        views += R"(, {"buffer": 0, "byteOffset": )" + std::to_string(bin.size()) + R"(, "byteLength": )" +
                 std::to_string(p.size()) + "}";
        images += (images.empty() ? "" : ", ") + (R"({"bufferView": )" + std::to_string(&p - pictures.data() + 1) + "}");
        bin.insert(bin.end(), p.begin(), p.end());
        bin.resize((bin.size() + 3) / 4 * 4);
    }
    std::string json = R"({"asset": {"version": "2.0"}, "extensionsRequired": )" + required +
                       R"(, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": [{"mesh": 0}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "NORMAL": 1}, "material": 0}]}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3"},
                      {"bufferView": 0, "byteOffset": 36, "componentType": 5126, "count": 3, "type": "VEC3"}],
        "materials": [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}],
        "textures": [)" + texture + R"(], "images": [)" + images + R"(], "bufferViews": [)" + views +
                       R"(], "buffers": [{"byteLength": )" + std::to_string(bin.size()) + "}]}";
    json.resize((json.size() + 3) / 4 * 4, ' ');
    std::vector<std::byte> file(12 + 8 + json.size() + 8 + bin.size());
    const auto word = [&](std::size_t at, std::size_t value) { put(file, at, static_cast<std::uint32_t>(value)); };
    word(0, 0x46546c67);
    word(4, 2);
    word(8, file.size());
    word(12, json.size());
    word(16, 0x4e4f534a);
    std::memcpy(file.data() + 20, json.data(), json.size());
    word(20 + json.size(), bin.size());
    word(24 + json.size(), 0x004e4942);
    std::memcpy(file.data() + 28 + json.size(), bin.data(), bin.size());
    return file;
}

} // namespace

TEST_CASE("KTX2 pictures come packed as the web's loader gives them to a desktop") {
    std::ifstream in(orElse("LCD_KTX2_REFERENCE", kTests / "ktx2_reference.json"));
    REQUIRE(in);
    const Json all = Json::parse(in);
    const fs::path folder = orElse("LCD_KTX2_FOLDER", kTests / "ktx2");
    CHECK(all.size() >= 12);
    for (const Json& expected : all) {
        const std::string file = expected["file"];
        CAPTURE(file);
        const Image image = decodeImage(bytesOf(folder / file));
        CHECK(image.width == expected["width"].get<int>());
        CHECK(image.height == expected["height"].get<int>());
        CHECK(std::string(nameOf(image.packing)) == expected["packing"].get<std::string>());
        REQUIRE(image.ktx2);
        CHECK(image.ktx2->srgb == expected["srgb"].get<bool>());
        const Json& levels = expected["levels"];
        REQUIRE(image.ktx2->smaller.size() + 1 == levels.size());
        for (std::size_t i = 0; i < levels.size(); i++) {
            CAPTURE(i);
            const auto& pixels = i == 0 ? image.pixels : image.ktx2->smaller[i - 1];
            CHECK(pixels.size() == levels[i]["bytes"].get<std::size_t>());
            CHECK(hashOf(pixels) == levels[i]["hash"].get<std::string>());
        }
    }
}

TEST_CASE("KTX2 files that aren't one Basis Universal picture are refused") {
    CHECK_THROWS_AS(decodeImage(picture("refused-cube.ktx2")), std::runtime_error);
    CHECK_THROWS_AS(decodeImage(picture("refused-pile.ktx2")), std::runtime_error);

    const std::vector<std::byte> good = picture("uastc.ktx2");
    const auto changed = [&](std::size_t at, auto value) {
        std::vector<std::byte> bad = good;
        put(bad, at, value);
        return bad;
    };
    CHECK_NOTHROW(decodeImage(good));
    CHECK_FALSE(isKtx2(std::span(good).first(11)));
    // In a graphics card's own format
    CHECK_THROWS_AS(decodeImage(changed(12, std::uint32_t{146})), std::runtime_error);
    // Too large, and more copies than halving gives
    CHECK_THROWS_AS(decodeImage(changed(20, std::uint32_t{16'388})), std::runtime_error);
    CHECK_THROWS_AS(decodeImage(changed(24, std::uint32_t{16'388})), std::runtime_error);
    {
        std::vector<std::byte> bad = picture("uastc-small.ktx2");
        put(bad, 20, std::uint32_t{1});
        CHECK_THROWS_AS(decodeImage(bad), std::runtime_error);
    }
    // Places so far on that adding the length comes round to the file's start
    constexpr std::uint64_t kFar = ~std::uint64_t{0} - 15;
    CHECK_THROWS_AS(decodeImage(changed(80, kFar)), std::runtime_error);
    CHECK_THROWS_AS(decodeImage(changed(88, kFar)), std::runtime_error);
    CHECK_THROWS_AS(decodeImage(changed(48, ~std::uint32_t{0} - 15)), std::runtime_error);
    CHECK_THROWS_AS(decodeImage(changed(56, ~std::uint32_t{0} - 15)), std::runtime_error);
    CHECK_THROWS_AS(decodeImage(changed(64, kFar)), std::runtime_error);
    // Says that it unpacks to far more than its size needs
    CHECK_THROWS_AS(decodeImage(changed(96, std::uint64_t{1} << 30)), std::runtime_error);
}

TEST_CASE("A KTX2 file's colours are sRGB only with the usual primaries") {
    std::vector<std::byte> file = picture("uastc.ktx2");
    CHECK(decodeImage(file).ktx2->srgb);
    std::uint32_t description = 0;
    std::memcpy(&description, file.data() + 48, sizeof description);
    put(file, description + 13, std::uint8_t{0});
    CHECK_FALSE(decodeImage(file).ktx2->srgb);
}

TEST_CASE("Damaged KTX2 files are read or refused, never more") {
    std::mt19937 random(65);
    int read = 0;
    int refused = 0;
    // LCD_KTX2_DAMAGE=100000 for longer, with the address sanitizer
    const char* longer = std::getenv("LCD_KTX2_DAMAGE");
    const int rounds = longer != nullptr ? std::atoi(longer) : 300;
    for (const char* name : {"etc1s.ktx2", "etc1s-alpha.ktx2", "etc1s-odd.ktx2", "uastc.ktx2", "uastc-unpacked.ktx2"}) {
        const std::vector<std::byte> good = picture(name);
        for (int i = 0; i < rounds; i++) {
            std::vector<std::byte> bad = good;
            // The header more often than the rest
            const std::size_t reach = random() % 2 == 0 ? std::size_t{300} : bad.size();
            for (unsigned n = 1 + random() % 4; n > 0; n--)
                bad[random() % reach] = static_cast<std::byte>(random());
            if (random() % 4 == 0)
                bad.resize(random() % bad.size());
            if (!isKtx2(bad))
                continue;
            try {
                static_cast<void>(decodeKtx2(bad));
                read++;
            } catch (const std::runtime_error&) {
                refused++;
            }
        }
    }
    CHECK(read > 100);
    CHECK(refused > 100);
}

TEST_CASE("A model's texture takes its KTX2 picture first") {
    const std::vector<std::vector<std::byte>> pictures{picture("etc1s.ktx2"), picture("uastc.ktx2"),
                                                       picture("etc1s-single.ktx2")};
    const auto widthOf = [&](const std::string& texture, const std::string& required = "[]") {
        const Model model = parseModel(modelWith(texture, pictures, required));
        return model.images[model.textures[*model.materials[0].baseColorTexture].image].width;
    };
    const std::string basis = R"("KHR_texture_basisu": {"source": 1})";
    const std::string webp = R"("EXT_texture_webp": {"source": 2})";
    CHECK(widthOf(R"({"source": 0})") == 64);
    CHECK(widthOf(R"({"source": 0, "extensions": {)" + webp + "}}") == 36);
    CHECK(widthOf(R"({"source": 0, "extensions": {)" + webp + ", " + basis + "}}") == 32);
    CHECK(widthOf(R"({"extensions": {)" + basis + "}}", R"(["KHR_texture_basisu"])") == 32);
}

TEST_CASE("The web version can't look into a KTX2 picture for its alpha") {
    // Opaque, or with holes in it, and not packed: still "soft"
    const Image opaque = decodeImage(picture("uastc-odd.ktx2"));
    CHECK(opaque.packing == Image::Packing::Rgba);
    CHECK(alphaKind(opaque) == AlphaKind::Soft);
    const Image image = decodeImage(picture("etc1s-odd.ktx2"));
    CHECK(image.packing == Image::Packing::Rgba);
    CHECK(alphaKind(image) == AlphaKind::Soft);
    CHECK(alphaKind(decodeImage(picture("etc1s-single.ktx2"))) == AlphaKind::Soft);
}
