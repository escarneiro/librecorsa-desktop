// The liveries of mod cars, against the web's own code (tools/livery-reference.ts)
#include "content/car_livery.hpp"
#include "content/game_content.hpp"
#include "content/player_settings.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <random>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace lcd;
using Json = nlohmann::json;
namespace fs = std::filesystem;

const fs::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json all = [] {
        // Or a car of one's own, checked locally (the tool's MODEL)
        const char* other = std::getenv("LCD_LIVERY_REFERENCE");
        std::ifstream in(other ? fs::path(other) : kRepository / "native/tests/car_livery_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return all;
}

std::string decoded(const std::string& base64) {
    static constexpr std::string_view kDigits = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    unsigned bits = 0;
    int have = 0;
    for (const char c : base64) {
        if (c == '=')
            break;
        bits = bits << 6 | static_cast<unsigned>(kDigits.find(c));
        if ((have += 6) >= 8)
            out.push_back(static_cast<char>(bits >> (have -= 8) & 0xFF));
    }
    return out;
}

Model modelOf(const Json& car) {
    if (car.contains("file"))
        return loadModel(kRepository / car["file"].get<std::string>());
    const std::string bytes = decoded(car["glb"].get<std::string>());
    return parseModel(std::as_bytes(std::span(bytes)));
}

/// A folder of its own under the system's temporary one, gone afterwards
struct Folder {
    fs::path path;
    Folder() : path(fs::temp_directory_path() / ("lcd-livery-" + std::to_string(std::random_device{}()))) {
        fs::create_directories(path);
    }
    ~Folder() {
        std::error_code ignored;
        fs::remove_all(path, ignored);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;

    void write(const fs::path& file, const std::string& text) const {
        fs::create_directories((path / file).parent_path());
        std::ofstream(path / file, std::ios::binary) << text;
    }
};

/// A picture of one pixel
const std::string& pixel() {
    static const std::string png = decoded(
        "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mNk+M9QDwADhgGAWjR9awAAAABJRU5ErkJggg==");
    return png;
}

} // namespace

TEST_CASE("liveries: the one a car wears, its folder and its picture are the web's") {
    const Folder mods;
    for (const Json& p : reference()["packages"]) {
        const std::string manifest = p["manifest"].get<std::string>();
        mods.write(fs::path(Json::parse(manifest)["id"].get<std::string>()) / "mod.json", manifest);
    }
    const GameContent content = readGameContent({{mods.path}, std::nullopt});
    // The web's "/mods/<package>/<path>"
    const auto local = [&](const Json& url) { return mods.path / url.get<std::string>().substr(6); };
    int checked = 0;
    for (const Json& p : reference()["packages"])
        for (const Json& answer : p["answers"]) {
            const ContentCar* car = content.car(answer["car"].get<std::string>());
            REQUIRE(car != nullptr);
            CarSkins kept;
            if (!answer["kept"].is_null())
                kept[car->id] = answer["kept"].get<std::string>();
            INFO(answer.dump());
            const ManifestSkin* worn = wornSkin(*car, kept);
            REQUIRE((worn == nullptr) == answer["worn"].is_null());
            checked++;
            if (worn == nullptr)
                continue;
            CHECK(skinId(*car, *worn) == answer["worn"].get<std::string>());
            CHECK(skinPicture(*car, *worn).lexically_normal() == local(answer["picture"]).lexically_normal());
            const std::optional<Livery> livery = liveryOf(*car, *worn);
            const Json& web = answer["livery"];
            REQUIRE(livery.has_value() == !web.is_null());
            if (!livery)
                continue;
            CHECK(livery->folder.lexically_normal() == local(web["folder"]).lexically_normal());
            CHECK((livery->files ? Json(*livery->files) : Json()) == web["files"]);
            CHECK(livery->variant == (web["variant"].is_null() ? "base" : web["variant"].get<std::string>()));
        }
    if (std::getenv("LCD_LIVERY_REFERENCE") == nullptr)
        CHECK(checked > 100);
}

TEST_CASE("liveries: the materials they repaint and the parts they show are the web's") {
    const Folder folder;
    int coats = 0;
    int hiddenParts = 0;
    for (const Json& car : reference()["cars"]) {
        const Model model = modelOf(car);
        const LiverySlots slots = liverySlotsOf(model);
        // As the tool has them: all but one
        for (const LiverySlots::Slot& slot : slots.repainted)
            if (slot.file != "missing.png")
                folder.write(slot.file, pixel());
        for (const Json& answer : car["answers"]) {
            INFO(answer.dump());
            std::vector<std::size_t> found;
            for (const LiverySlots::Slot& slot : slots.repainted)
                found.push_back(slot.material);
            CHECK(found == answer["slots"].get<std::vector<std::size_t>>());
            std::optional<Livery> livery;
            if (const Json& skin = answer["skin"]; !skin.is_null()) {
                livery.emplace(Livery{folder.path, std::nullopt});
                if (skin.contains("files"))
                    livery->files = skin["files"].get<std::vector<std::string>>();
                livery->variant = skin.value("variant", "base");
            }
            const LiveryPaint paint = readLivery(slots, livery);
            // The file each repainted material shows, as the web names it
            std::map<std::size_t, std::string> file;
            for (const LiverySlots::Slot& slot : slots.repainted)
                file[slot.material] = slot.file;
            Json shown = Json::object();
            std::map<std::size_t, std::string> ofImage;
            for (const LiveryPaint::Coat& coat : paint.coats) {
                REQUIRE(coat.image < paint.images.size());
                CHECK(paint.images[coat.image].width == 1);
                shown[std::to_string(coat.material)] = "/skins/worn/" + file.at(coat.material);
                // One picture a file, and no picture for two
                CHECK(ofImage.try_emplace(coat.image, file.at(coat.material)).first->second == file.at(coat.material));
            }
            CHECK(ofImage.size() == paint.images.size());
            std::set<std::string> names;
            for (const auto& [image, name] : ofImage)
                names.insert(name);
            CHECK(names.size() == paint.images.size());
            CHECK(shown == answer["coats"]);
            coats += static_cast<int>(paint.coats.size());
            // The web's are those with something to draw
            std::set<std::size_t> hidden;
            for (const std::size_t node : paint.hidden)
                if (model.nodes[node].mesh)
                    hidden.insert(node);
            CHECK(std::vector<std::size_t>(hidden.begin(), hidden.end()) ==
                  answer["hidden"].get<std::vector<std::size_t>>());
            hiddenParts += static_cast<int>(hidden.size());
        }
    }
    CHECK(coats > 0);
    if (std::getenv("LCD_LIVERY_REFERENCE") == nullptr) {
        CHECK(coats > 300);
        CHECK(hiddenParts > 100);
    }
}

TEST_CASE("liveries: a file that can't be read leaves the model's paint and says so") {
    const Folder folder;
    folder.write("worn/good.png", pixel());
    folder.write("worn/broken.png", "not a picture");
    folder.write("outside.png", pixel());
    const LiverySlots slots{.repainted = {{0, "broken.png"}, {1, "good.png"}, {2, "none.png"}, {3, "../outside.png"},
                                          {4, "good.png"}, {5, "broken.png"}},
                            .parts = {}};
    const LiveryPaint paint = readLivery(slots, Livery{folder.path / "worn", std::nullopt});
    REQUIRE(paint.coats.size() == 2);
    CHECK(paint.coats[0].material == 1);
    CHECK(paint.coats[1].material == 4);
    CHECK(paint.images.size() == 1);
    CHECK(paint.coats[0].image == 0);
    CHECK(paint.coats[1].image == 0);
    // Each file once
    REQUIRE(paint.notes.size() == 3);
    CHECK(paint.notes[0].find("broken.png") != std::string::npos);
    CHECK(paint.notes[1].find("none.png: no such file") != std::string::npos);
    CHECK(paint.notes[2].find("not a path in the livery's folder") != std::string::npos);
}

TEST_CASE("liveries: the choices kept are read as the web reads its own") {
    int taken = 0;
    for (const Json& c : reference()["kept"]) {
        const Json file = {{"desktop", {{"carSkins", c["saved"]}}}};
        INFO(file.dump());
        const CarSkins kept = parsePlayerSettings(file.dump()).carSkins;
        CHECK(Json(kept) == (c["taken"].empty() ? Json(CarSkins{}) : c["taken"]));
        taken += static_cast<int>(kept.size());
    }
    if (std::getenv("LCD_LIVERY_REFERENCE") == nullptr)
        CHECK(taken > 50);

    // Written and read back, with the rest of the file kept
    const Folder folder;
    folder.write("settings.json", R"({"other": 1, "desktop": {"windowMode": "windowed"}})");
    SettingsFile file(folder.path / "settings.json");
    PlayerSettings s = file.load();
    CHECK(s.carSkins.empty());
    s.carSkins["mod:a.b/car"] = "mod:a.b/red";
    file.save(s);
    CHECK(file.load().carSkins == CarSkins{{"mod:a.b/car", "mod:a.b/red"}});
    s.carSkins.clear();
    file.save(s);
    CHECK(file.load().carSkins.empty());
}
