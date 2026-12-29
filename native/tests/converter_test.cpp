// What the Mods panel's converter needs to know: other games' cars and circuits recognised in folders and
// archives, taken out of an archive, Steam's libraries, and what the import tools print
#include "content/converter_output.hpp"
#include "content/convertible.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <map>
#include <random>
#include <span>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using Files = std::map<std::string, std::string>;

struct Folder {
    fs::path path = fs::temp_directory_path() / ("lcd-converter-" + std::to_string(std::random_device{}()));
    Folder() { fs::create_directories(path); }
    ~Folder() {
        std::error_code error;
        fs::remove_all(path, error);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
};

void write(const fs::path& file, const std::string& text) {
    fs::create_directories(file.parent_path());
    std::ofstream(file, std::ios::binary) << text;
}
std::string text(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::stringstream out;
    out << in.rdbuf();
    return out.str();
}

/// An archive of these files
class Packed final : public lcd::PackageSource {
public:
    explicit Packed(Files files) : texts_(std::move(files)) {
        for (const auto& [path, what] : texts_)
            files_.emplace_back(path, what.size());
    }
    void read(const std::string& path, const lcd::ByteSink& to) override {
        // In pieces, as a real one comes
        for (std::span<const std::byte> rest = std::as_bytes(std::span(texts_.at(path))); !rest.empty();) {
            const std::size_t now = std::min<std::size_t>(rest.size(), 7);
            to(rest.first(now));
            rest = rest.subspan(now);
        }
    }

private:
    Files texts_;
};

/// The same files on the disk and in an archive have to be taken for the same
std::vector<lcd::Convertible> found(const Files& files) {
    const Folder folder;
    for (const auto& [path, what] : files)
        write(folder.path / path, what);
    Packed packed(files);
    const auto disk = lcd::diskTree(folder.path);
    const auto archive = lcd::archiveTree(packed);
    std::vector<lcd::Convertible> out = lcd::convertiblesIn(*disk, "top");
    const std::vector<lcd::Convertible> other = lcd::convertiblesIn(*archive, "top");
    REQUIRE(out.size() == other.size());
    for (std::size_t i = 0; i < out.size(); i++) {
        CHECK(out[i].path == other[i].path);
        CHECK(out[i].name == other[i].name);
        CHECK(out[i].kind == other[i].kind);
        CHECK(out[i].file == other[i].file);
    }
    CHECK(lcd::whatElse(*disk) == lcd::whatElse(*archive));
    return out;
}

std::string kindOf(const Files& files) {
    const std::vector<lcd::Convertible> all = found(files);
    return all.size() == 1 && all[0].path.empty()
               ? all[0].kind + (all[0].file.empty() ? "" : ":" + all[0].file)
               : "";
}

std::string elseIn(Files files) {
    Packed packed(std::move(files));
    return lcd::whatElse(*lcd::archiveTree(packed));
}

} // namespace

TEST_CASE("converter: what a folder is") {
    CHECK(kindOf({{"car.kn5", ""}, {"data.acd", ""}}) == "ac-car");
    CHECK(kindOf({{"CAR.KN5", ""}, {"Data/Car.ini", ""}}) == "ac-car");
    CHECK(kindOf({{"car.kn5", ""}, {"data/engine.ini", ""}}).empty());
    CHECK(kindOf({{"data.acd", ""}, {"ui/ui_car.json", ""}}).empty());
    CHECK(kindOf({{"spa.kn5", ""}, {"ui/ui_track.json", ""}}) == "ac-track");
    CHECK(kindOf({{"Models_gp.ini", ""}, {"UI/gp/UI_track.json", ""}}) == "ac-track");
    CHECK(kindOf({{"models_gp.ini", ""}, {"ui/a/b/ui_track.json", ""}}).empty());
    CHECK(kindOf({{"surfaces.ini", ""}, {"ui/ui_track.json", ""}}).empty());
    CHECK(kindOf({{"aalborg.xml", "<?xml?>\n<PARAMS name=\"a\"\n type='trackdef' version=\"1\">"}}) ==
          "sd-track");
    CHECK(kindOf({{"other.xml", "<params type=\"robotdef\">type=\"trackdef\""}}).empty());
    CHECK(kindOf({{"car.xml", "<params><section name=\"Car\">"}, {"car.acc", ""}}) == "sd-car");
    CHECK(kindOf({{"car.xml", "<params><section name=\"Car\">"}, {"car.ac", ""}}) == "sd-car");
    CHECK(kindOf({{"car.xml", "<params><section name=\"Car\">"}}).empty());
    CHECK(kindOf({{"car.xml", "<params><section name=\"Engine\">"}, {"car.ac", ""}}).empty());
    CHECK(kindOf({{"mine.glb", ""}, {"Mine.json", "{}"}}) == "blender-track:mine.glb");
    CHECK(kindOf({{"mine.glb", ""}, {"yours.json", "{}"}}).empty());
    for (const char* kind : {"ac-track", "sd-track", "blender-track"})
        CHECK(lcd::isCircuitKind(kind));
    CHECK_FALSE(lcd::isCircuitKind("ac-car"));
}

TEST_CASE("converter: a download's cars and circuits, wherever they are") {
    const std::vector<lcd::Convertible> all = found({{"readme.txt", ""},
                                                     {"content/cars/one/one.kn5", ""},
                                                     {"content/cars/one/data.acd", ""},
                                                     // Inside one that is found already
                                                     {"content/cars/one/old/x.kn5", ""},
                                                     {"content/cars/one/old/data.acd", ""},
                                                     {"content/tracks/two/two.kn5", ""},
                                                     {"content/tracks/two/ui/ui_track.json", ""},
                                                     {"__MACOSX/three/three.kn5", ""},
                                                     {"__MACOSX/three/data.acd", ""},
                                                     {".hidden/four/four.kn5", ""},
                                                     {".hidden/four/data.acd", ""}});
    REQUIRE(all.size() == 2);
    CHECK(all[0].path == "content/cars/one");
    CHECK(all[0].name == "one");
    CHECK(all[0].kind == "ac-car");
    CHECK(all[1].path == "content/tracks/two");
    CHECK(all[1].kind == "ac-track");

    const std::vector<lcd::Convertible> whole = found({{"a.kn5", ""}, {"data.acd", ""}});
    REQUIRE(whole.size() == 1);
    CHECK(whole[0].path.empty());
    CHECK(whole[0].name == "top");

    CHECK(found({{"1/2/3/4/5/6/7/8/a.kn5", ""}, {"1/2/3/4/5/6/7/8/data.acd", ""}}).size() == 1);
    CHECK(found({{"1/2/3/4/5/6/7/8/9/a.kn5", ""}, {"1/2/3/4/5/6/7/8/9/data.acd", ""}}).empty());

    Files many;
    for (int i = 0; i < 12; i++) {
        many["c" + std::to_string(i) + "/a.kn5"] = "";
        many["c" + std::to_string(i) + "/data.acd"] = "";
    }
    Packed packed(many);
    CHECK(lcd::convertiblesIn(*lcd::archiveTree(packed), "top", 5).size() == 5);
}

TEST_CASE("converter: a link is not followed") {
    const Folder folder;
    write(folder.path / "real/a.kn5", "");
    write(folder.path / "real/data.acd", "");
    std::error_code error;
    fs::create_directory_symlink(folder.path / "real", folder.path / "zlink", error);
    if (error)
        return;
    CHECK(lcd::convertiblesIn(*lcd::diskTree(folder.path), "top").size() == 1);
}

TEST_CASE("converter: what a download holds instead") {
    CHECK(elseIn({{"cars/x/data.acd", ""}}).starts_with("It holds a car's data but not its model"));
    CHECK(elseIn({{"cars/x/Data/Car.ini", ""}}).starts_with("It holds a car's data but not its model"));
    CHECK(elseIn({{"x.kn5", ""}}).starts_with("It holds an Assetto Corsa model (.kn5) without"));
    CHECK(elseIn({{"x.kn5", ""}, {"data.acd", ""}}).starts_with("It holds an Assetto Corsa model"));
    CHECK(elseIn({{"a/skins/red/preview.jpg", ""}}).starts_with("It holds liveries"));
    CHECK(elseIn({{"apps/python/x/x.py", ""}}).starts_with("It is an Assetto Corsa app"));
    CHECK(elseIn({{"apps/other/x.py", ""}}).empty());
    CHECK(elseIn({{"extension/config/x.ini", ""}}).starts_with("It is an add-on"));
    CHECK(elseIn({{"x.cmpreset", ""}}).starts_with("It holds Content Manager presets"));
    CHECK(elseIn({{"in/car.7z", ""}}).starts_with("It holds another archive"));
    CHECK(elseIn({{"notes.txt", ""}}).empty());
}

TEST_CASE("converter: the name a car or circuit gives itself") {
    const auto name = [](const Files& files, const char* kind, const char* path = "") {
        Packed packed(files);
        return lcd::ownNameOf(*lcd::archiveTree(packed), {path, "folder", kind, ""});
    };
    CHECK(name({{"ui/ui_car.json", "{\n\t\"name\" : \"Lotus 49\",\n\"brand\": \"x\"}"}}, "ac-car") ==
          "Lotus 49");
    // As many are written: a line break in a text, which no JSON may have
    CHECK(name({{"a/UI/UI_Car.json", "{\"description\":\"a\nb\",\"name\":\"X\"}"}}, "ac-car", "a") == "X");
    CHECK(name({{"ui/gp/ui_track.json", "{\"name\":\"Spa GP\"}"}}, "ac-track") == "Spa GP");
    CHECK(name({{"ui/ui_track.json", "{\"name\":\"Spa\"}"}, {"ui/gp/ui_track.json", "{\"name\":\"GP\"}"}},
               "ac-track") == "Spa");
    CHECK(name({{"ui/ui_car.json", "{}"}}, "ac-car").empty());
    CHECK(name({{"ui/ui_car.json", "{\"name\":\"X\"}"}}, "sd-car").empty());
}

TEST_CASE("converter: one taken out of an archive") {
    const Folder folder;
    Packed packed({{"readme.txt", "terms"},
                   {"other.txt", std::string(1024 * 1024 + 1, 'x')},
                   {"picture.png", "p"},
                   {"cars/Licence.md", "mine"},
                   {"cars/one/a.kn5", "model"},
                   {"cars/one/readme.txt", "its own"},
                   {"cars/one/skins/#7 red/x.dds", "paint"},
                   {"cars/one/../../../out.txt", "bad"},
                   {"cars/one/c:/out.txt", "bad"},
                   {"cars/oneself/b.kn5", "another"}});
    const fs::path place =
        lcd::unpackConvertible(packed, {"cars/one", "one", "ac-car", ""}, folder.path / "in");
    CHECK(place == folder.path / "in" / "one");
    CHECK(text(place / "a.kn5") == "model");
    // A livery's name that no package may have
    CHECK(text(place / "skins/#7 red/x.dds") == "paint");
    CHECK(text(place / "readme.txt") == "its own");
    CHECK(text(place / "Licence.md") == "mine");
    CHECK_FALSE(fs::exists(place / "other.txt"));
    CHECK_FALSE(fs::exists(place / "picture.png"));
    CHECK_FALSE(fs::exists(folder.path / "out.txt"));
    CHECK_FALSE(fs::exists(place / "b.kn5"));
    std::size_t files = 0;
    for (const auto& entry : fs::recursive_directory_iterator(folder.path))
        files += entry.is_regular_file() ? 1 : 0;
    CHECK(files == 4);
}

TEST_CASE("converter: Assetto Corsa in Steam's libraries") {
    const Folder folder;
    const fs::path steam = folder.path / "Steam";
    const fs::path games = folder.path / "my \\ games";
    write(steam / "steamapps/common/assettocorsa/content/cars/x", "");
    CHECK(lcd::assettoCorsaFolders({steam, folder.path / "none"}).size() == 1);
    CHECK(lcd::assettoCorsaFolders({steam, steam}).size() == 1);
    fs::remove_all(steam / "steamapps");
    write(games / "steamapps/common/assettocorsa/content/cars/x", "");
    std::string escaped = games.string();
    escaped.replace(escaped.find('\\'), 1, "\\\\");
    write(steam / "steamapps/libraryfolders.vdf", "\"libraryfolders\"\n{\n\"0\"\n{\n\t\"path\"\t\t\"" +
                                                      steam.string() + "\"\n}\n\"1\"\n{\n\t\"path\"\t\t\"" +
                                                      escaped + "\"\n}\n}\n");
    const std::vector<fs::path> all = lcd::assettoCorsaFolders({steam});
    REQUIRE(all.size() == 1);
    CHECK(all[0] == fs::canonical(games / "steamapps/common/assettocorsa"));
}

TEST_CASE("converter: what the import tools print") {
    using Step = lcd::ConverterOutput::Step;
    lcd::ConverterOutput out;
    CHECK(out.percent() == -1.0);
    CHECK(out.reason().empty());
    out.add("==> Reading the car\n  ==> [2/4 gp] Meas");
    REQUIRE(out.steps().size() == 1);
    out.add(
        "uring\r\nprogress: 40% measuring its road\nprogress: 41.5 %\nprogress: soon\nprogress: 50 metres\n");
    REQUIRE(out.steps().size() == 2);
    CHECK(out.steps()[0].title == "Reading the car");
    CHECK(out.steps()[0].state == Step::Done);
    CHECK(out.steps()[1].title == "[2/4 gp] Measuring");
    CHECK(out.steps()[1].state == Step::Running);
    CHECK(out.percent() == 41.5);
    CHECK(out.doing().empty());
    out.add("progress: -3% less\n");
    CHECK(out.percent() == 0.0);
    out.add("progress: 250% more\n");
    CHECK(out.percent() == 100.0);
    CHECK(out.doing() == "more");
    out.add("warning: no sound\n  warning: no sound\nwarning: grey\nwarning:\n");
    CHECK(out.warnings() == std::vector<std::string>{"no sound", "grey"});
    out.add("==> Next\n");
    CHECK(out.percent() == -1.0);
    CHECK(out.doing().empty());
    out.add("Traceback (most recent call last)\nValueError: too short\n  at x\n");
    CHECK(out.reason() == "too short");
    out.add("refused: it is encrypted\n");
    CHECK(out.reason() == "it is encrypted");
    out.add("failed: refused: the author locked it");
    out.end(Step::Failed);
    CHECK(out.reason() == "the author locked it");
    CHECK(out.steps().back().state == Step::Failed);
    CHECK(out.percent() == -1.0);
    CHECK(out.log().back() == "failed: refused: the author locked it");

    lcd::ConverterOutput flood;
    for (int i = 0; i < 1000; i++)
        flood.add("line " + std::to_string(i) + "\nwarning: w" + std::to_string(i) + "\n");
    flood.add(std::string(100'000, 'x') + "\n");
    CHECK(flood.log().size() == 400);
    CHECK(flood.warnings().size() == 40);
    CHECK(flood.log().back().size() == 2000);
}
