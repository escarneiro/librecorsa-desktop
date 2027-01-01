// The liveries of mod cars, against the web's own code (tools/livery-reference.ts)
#include "content/car_file.hpp"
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

TEST_CASE("liveries: the paint of LibreCorsa's own cars, laid on the body or on its own map") {
    const Folder folder;
    const fs::path home = folder.path / "ann.car";
    for (const char* file : {"ann.car/a.png", "ann.car/b.png", "ann.car/c.png"})
        folder.write(file, pixel());
    folder.write("ann.car/car.glb", "glTF");
    folder.write(
        "ann.car/mod.json",
        R"({"format":1,"id":"ann.car","name":"Car","version":"1.0.0","credit":{"author":"Ann","license":"CC BY 4.0"},
        "cars":[{"id":"car","title":"Car","sub":"A car","badge":"GT","classId":"gt3","year":2020,"model":"car.glb","physics":"amg-gt3","sound":{"car":"amg-gt3"},"look":{"cockpitForward":0.25},"skins":[
        {"id":"laid","name":"Laid","swatch":["#111111","#222222"],"paint":{"atlas":"a.png","finish":"chrome","wingPanel":true,"carbon":0.3}},
        {"id":"plain","name":"Plain","swatch":["#111111","#222222"],"paint":{"atlas":"a.png"}},
        {"id":"mapped","name":"Mapped","swatch":["#111111","#222222"],"paint":{"picture":"b.png","finishPicture":"c.png"}},
        {"id":"glossy","name":"Glossy","swatch":["#111111","#222222"],"paint":{"picture":"b.png"}}]}]})");
    ContentPlaces places;
    places.own = folder.path;
    const GameContent content = readGameContent(places);
    REQUIRE(content.packages.size() == 1);
    INFO((content.packages[0].errors.empty() ? "" : content.packages[0].errors[0]));
    REQUIRE(content.cars.size() == 1);
    const ContentCar& car = content.cars[0];
    REQUIRE(car.skins.size() == 4);
    const std::optional<ModCar> mod = modCarOf(car.model);
    REQUIRE(mod);
    CHECK(mod->look.cockpitForward == 0.25);

    Model body;
    for (const char* name :
         {"glass", "MI_Mercedes_AMG_GT3_Evo_Livery", "body_paint_primary", "paint_accent"}) {
        Material& m = body.materials.emplace_back();
        m.name = name;
    }
    const LiverySlots slots = liverySlotsOf(body);
    // One way of laying it on, the first's
    CHECK(slots.projected == std::vector<std::size_t>{1});
    CHECK(slots.projection == projectedPaint("MI_Mercedes_AMG_GT3_Evo_Livery"));
    CHECK(slots.mapped == std::vector<std::size_t>{2});

    // The first one's too: the model has no paint of its own
    const LiveryPaint laid = readLivery(slots, liveryOf(car, car.skins[0]));
    CHECK(laid.notes.empty());
    REQUIRE(laid.coats.size() == 1);
    CHECK(laid.coats[0].material == 1);
    CHECK(laid.coats[0].projection == slots.projection);
    CHECK(laid.coats[0].wingPanel);
    CHECK(laid.coats[0].carbon == 0.3);
    REQUIRE(laid.coats[0].finish);
    CHECK(laid.coats[0].finish->metallic == 0.76);
    CHECK(laid.coats[0].finish->clearcoatRoughness == 0.07);

    const LiveryPaint plain = readLivery(slots, liveryOf(car, car.skins[1]));
    REQUIRE(plain.coats.size() == 1);
    CHECK_FALSE(plain.coats[0].wingPanel);
    CHECK(plain.coats[0].carbon == 0.7);
    CHECK(plain.coats[0].finish->roughness == paintFinish("gloss").roughness);

    const LiveryPaint mapped = readLivery(slots, liveryOf(car, car.skins[2]));
    REQUIRE(mapped.coats.size() == 1);
    CHECK(mapped.coats[0].material == 2);
    CHECK(mapped.coats[0].projection == nullptr);
    CHECK(mapped.coats[0].finishImage == 1);
    CHECK(mapped.images.size() == 2);
    // The picture says how rough and how metallic
    CHECK(mapped.coats[0].finish->roughness == 1.0);
    CHECK(mapped.coats[0].finish->clearcoat == 1.0);
    const LiveryPaint glossy = readLivery(slots, liveryOf(car, car.skins[3]));
    REQUIRE(glossy.coats.size() == 1);
    CHECK_FALSE(glossy.coats[0].finishImage);
    CHECK(glossy.coats[0].finish->roughness == paintFinish("gloss").roughness);
    CHECK(glossy.coats[0].finish->bumps == 1.0);

    fs::remove(home / "a.png");
    const LiveryPaint gone = readLivery(slots, liveryOf(car, car.skins[0]));
    CHECK(gone.coats.empty());
    REQUIRE(gone.notes.size() == 1);
    CHECK(gone.notes[0].find("a.png") != std::string::npos);

    // Each finish is another, and a name nobody knows is the usual one
    std::set<double> rough;
    for (const char* name : {"gloss", "satin", "matte", "metallic", "chrome"})
        rough.insert(paintFinish(name).roughness);
    CHECK(rough.size() == 5);
    CHECK(paintFinish("velvet").roughness == paintFinish("gloss").roughness);
    CHECK(projectedPaint("paint_accent")->flips);
    CHECK(projectedPaint("glass") == nullptr);
}

TEST_CASE("liveries: the M4 GT3's roll cage and cabin keep their own paint") {
    Model car;
    car.materials.resize(2);
    car.materials[0].name = "BMWMAT_GT3_EVO_car_paint1";
    car.materials[0].roughness = 0.37F;
    car.materials[1].name = "BMWMAT_Details_INT1";
    const auto add = [&](const char* name, std::size_t material) {
        Node node;
        node.name = name;
        node.mesh = car.meshes.size();
        MeshPart part;
        part.material = material;
        car.meshes.push_back({name, {}, {part}});
        car.nodes.push_back(node);
    };
    add("BMW:D_Body_14", 0);
    add("BMW:SM_Hood_0000", 0);
    add("BMW:SM_Interior_0000", 0);
    add("BMW:SM_Root_M4", 0);
    add("BMW:SM_Interior_0001", 1);
    add("D_Body_1", 0);
    keepCabinPaint(car);
    REQUIRE(car.materials.size() == 3);
    CHECK(car.materials[2].roughness == 0.37F);
    const auto worn = [&](std::size_t node) { return car.meshes[*car.nodes[node].mesh].parts[0].material; };
    CHECK(worn(0) == 2);
    CHECK(worn(1) == 0);
    CHECK(worn(2) == 2);
    CHECK(worn(3) == 2);
    CHECK(worn(4) == 1);
    CHECK(worn(5) == 0);
    const LiverySlots slots = liverySlotsOf(car);
    CHECK(slots.projected == std::vector<std::size_t>{0});
    REQUIRE(slots.projection != nullptr);
    // GT3_BODY_PROFILES["bmw-m4-gt3"]
    CHECK(slots.projection->low == std::array{-1.025, 0.05, -2.495});
    CHECK(slots.projection->high == std::array{1.025, 1.30, 2.445});
    CHECK(slots.projection->wingRearZ == -2.02);
    CHECK(slots.projection->hoodStartZ == 0.78);
    CHECK_FALSE(slots.projection->wingPanel);

    // Any other car stays as it is
    Model other;
    other.materials.resize(1);
    other.materials[0].name = "paint_primary";
    other.nodes.resize(1);
    other.nodes[0].name = "BMW:D_Body_1";
    other.nodes[0].mesh = 0;
    other.meshes.push_back({"body", {}, {car.meshes[0].parts[0]}});
    other.meshes[0].parts[0].material = 0;
    keepCabinPaint(other);
    CHECK(other.materials.size() == 1);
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
