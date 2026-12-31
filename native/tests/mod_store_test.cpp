// Mod packages brought in: archives and lists of files read as the web version does
// (tests/mod_store_reference.json, from tools/mod-store-reference.ts), and what an import leaves on the disk
#include "content/game_content.hpp"
#include "content/mod_store.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>
#include <zlib.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;

const fs::path kRepository = LCD_REPOSITORY;

const Json& reference() {
    static const Json r = [] {
        std::ifstream in(kRepository / "native/tests/mod_store_reference.json");
        REQUIRE(in);
        return Json::parse(in);
    }();
    return r;
}

struct Folder {
    fs::path path;
    Folder() {
        // Its own, whatever runs beside
        path = fs::temp_directory_path() / ("lcd-mod-store-" + std::to_string(std::random_device{}()));
        fs::remove_all(path);
        fs::create_directories(path);
    }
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

std::string fromBase64(const std::string& in) {
    static const std::string kSigns = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    std::uint32_t bits = 0;
    int have = 0;
    for (const char c : in) {
        if (c == '=')
            break;
        bits = bits << 6 | static_cast<std::uint32_t>(kSigns.find(c));
        have += 6;
        if (have >= 8) {
            have -= 8;
            out.push_back(static_cast<char>(bits >> have & 0xff));
        }
    }
    return out;
}

std::string manifest(const std::string& version, const std::string& data = "t/track_data.json") {
    return Json{{"format", 1},
                {"id", "test.pack"},
                {"name", "Pack"},
                {"version", version},
                {"credit", {{"author", "Someone"}, {"license", "CC0 1.0"}}},
                {"tracks",
                 {{{"id", "full"},
                   {"name", "Ring"},
                   {"layout", "Full"},
                   {"country", "Italy"},
                   {"city", "Town"},
                   {"lengthM", 1800},
                   {"turns", 7},
                   {"direction", "clockwise"},
                   {"data", data}}}}}
        .dump();
}

/// A package's folder of this version, to import
fs::path package(const Folder& in, const std::string& version, const std::string& more = "") {
    const fs::path folder = in.path / ("pack-" + version);
    write(folder / "mod.json", manifest(version));
    write(folder / "t/track_data.json", "{\"v\":\"" + version + "\"}");
    if (!more.empty())
        write(folder / more, "more");
    return folder;
}

/// The files under a folder, hidden ones too
std::vector<std::string> filesIn(const fs::path& folder) {
    std::vector<std::string> out;
    for (const auto& entry : fs::recursive_directory_iterator(folder))
        if (!entry.is_directory())
            out.push_back(entry.path().lexically_relative(folder).generic_string());
    std::ranges::sort(out);
    return out;
}

using Files = std::vector<std::string>;

/// A zip of these, stored as they are
std::string zipOf(const std::vector<std::pair<std::string, std::string>>& files) {
    const auto number = [](std::uint32_t v, int bytes) {
        std::string out;
        for (int i = 0; i < bytes; i++)
            out.push_back(static_cast<char>(i < 4 ? v >> (8 * i) & 0xff : 0));
        return out;
    };
    const auto size = [](const std::string& s) { return static_cast<std::uint32_t>(s.size()); };
    std::string out;
    std::string list;
    for (const auto& [name, data] : files) {
        const auto crc =
            static_cast<std::uint32_t>(crc32(0, reinterpret_cast<const Bytef*>(data.data()), size(data)));
        const std::string sizes =
            number(crc, 4) + number(size(data), 4) + number(size(data), 4) + number(size(name), 2);
        list += number(0x02014b50, 4) + number(0, 12) + sizes + number(0, 12) + number(size(out), 4) + name;
        out += number(0x04034b50, 4) + number(0, 10) + sizes + number(0, 2) + name + data;
    }
    const auto count = static_cast<std::uint32_t>(files.size());
    return out + list + number(0x06054b50, 4) + number(0, 4) + number(count, 2) + number(count, 2) +
           number(size(list), 4) + number(size(out), 4) + number(0, 2);
}

} // namespace

TEST_CASE("archives are read or refused as the web's readZip does") {
    const Folder folder;
    int whole = 0;
    for (const Json& z : reference()["zips"]) {
        const std::string what = z["what"].get<std::string>();
        CAPTURE(what);
        const fs::path file = folder.path / "a.zip";
        write(file, fromBase64(z["bytes"].get<std::string>()));
        Json answer;
        try {
            lcd::ZipFile zip(file);
            Json entries = Json::array();
            for (const lcd::ZipEntry& e : zip.entries()) {
                uLong crc = crc32(0, nullptr, 0);
                std::string end;
                try {
                    zip.read(e, [&](std::span<const std::byte> piece) {
                        crc = crc32(crc, reinterpret_cast<const Bytef*>(piece.data()),
                                    static_cast<uInt>(piece.size()));
                    });
                    end = std::to_string(crc);
                    whole++;
                } catch (const lcd::ZipError& why) {
                    end = why.what();
                }
                entries.push_back({e.path, e.size, end});
            }
            answer = {{"entries", entries}};
        } catch (const lcd::ZipError& why) {
            answer = {{"error", why.what()}, {"format", why.format}};
        }
        CHECK(answer.dump(-1, ' ', false, Json::error_handler_t::replace) == z["answer"].dump());
    }
    CHECK(whole > 60);
}

TEST_CASE("lists of files are judged as the web does") {
    const Json& lists = reference()["lists"];
    REQUIRE(lists.size() > 1500);
    for (const Json& l : lists) {
        const Files paths = l["paths"].get<Files>();
        INFO(l["paths"].dump());
        const std::optional<std::string> root = lcd::packageRoot(paths);
        CHECK((root ? Json(*root) : Json()) == l["root"]);
        CHECK(lcd::foreignContent(paths) == l["foreign"].get<std::string>());
        CHECK(lcd::packageFileProblems(paths) == l["problems"].get<Files>());
    }
    for (const Json& j : reference()["junk"])
        CHECK_MESSAGE(lcd::isArchiveJunk(j[0].get<std::string>()) == j[1].get<bool>(), j[0].dump());
    REQUIRE(reference()["manifests"].size() == 3);
    for (const Json& m : reference()["manifests"]) {
        const lcd::ManifestResult read = lcd::checkModManifest(m["text"].get<std::string>());
        REQUIRE(read.manifest);
        CHECK(lcd::manifestFiles(*read.manifest) == m["files"].get<Files>());
    }
}

TEST_CASE("a package is installed, updated and found again") {
    const Folder from;
    const Folder own;
    const fs::path mods = own.path / "not/there/yet";
    const lcd::InstallResult first = lcd::installPackageFrom(package(from, "1.0", "old.txt"), mods);
    REQUIRE_MESSAGE(first.manifest, (first.errors.empty() ? "" : first.errors.front()));
    CHECK_FALSE(first.replaced);
    CHECK(filesIn(mods) == Files{"test.pack/mod.json", "test.pack/old.txt", "test.pack/t/track_data.json"});

    const lcd::InstallResult second = lcd::installPackageFrom(package(from, "2.0", "new.txt"), mods);
    REQUIRE(second.manifest);
    CHECK(second.replaced);
    // Nothing of the old one stays, nor anything beside it
    CHECK(filesIn(mods) == Files{"test.pack/mod.json", "test.pack/new.txt", "test.pack/t/track_data.json"});
    CHECK(text(mods / "test.pack/t/track_data.json") == "{\"v\":\"2.0\"}");
    CHECK(std::distance(fs::directory_iterator(mods), {}) == 1);

    SUBCASE("in the place it had, under whatever name") {
        fs::rename(mods / "test.pack", mods / "mine");
        CHECK(lcd::installPackageFrom(package(from, "3.0"), mods).replaced);
        CHECK(filesIn(mods) == Files{"mine/mod.json", "mine/t/track_data.json"});
    }
    SUBCASE("listed from there, whatever a list there says, and not when switched off") {
        write(mods / "_index.json", R"({"packages":[]})");
        lcd::ContentPlaces places;
        places.own = mods;
        lcd::GameContent content = lcd::readGameContent(places);
        REQUIRE(content.packages.size() == 1);
        CHECK(content.packages[0].source == lcd::ContentPackage::Source::Own);
        CHECK(content.packages[0].enabled);
        CHECK(content.tracks.size() == 1);
        places.off = {"test.pack"};
        content = lcd::readGameContent(places);
        REQUIRE(content.packages.size() == 1);
        CHECK_FALSE(content.packages[0].enabled);
        CHECK(content.tracks.empty());
        // The first folder with it wins
        places.modFolders = {from.path};
        content = lcd::readGameContent(places);
        REQUIRE(content.packages.size() == 1);
        CHECK(content.packages[0].source == lcd::ContentPackage::Source::Folder);
        places.modFolders.clear();
        places.laterFolders = {from.path};
        CHECK(lcd::readGameContent(places).packages[0].source == lcd::ContentPackage::Source::Own);
    }
}

TEST_CASE("a package is taken from a zip, without what an archiver adds") {
    const Folder own;
    write(own.path / "p.zip", zipOf({{"pack/mod.json", manifest("1.0")},
                                     {"__MACOSX/pack/._mod.json", "x"},
                                     {"pack/.DS_Store", "x"},
                                     {"pack/t/track_data.json", "{\"v\":1}"}}));
    const lcd::InstallResult result = lcd::installPackageFrom(own.path / "p.zip", own.path / "mods");
    REQUIRE_MESSAGE(result.manifest, (result.errors.empty() ? "" : result.errors.front()));
    CHECK(filesIn(own.path / "mods") == Files{"test.pack/mod.json", "test.pack/t/track_data.json"});
    CHECK(text(own.path / "mods/test.pack/t/track_data.json") == "{\"v\":1}");
    CHECK(text(own.path / "mods/test.pack/mod.json") == manifest("1.0"));
}

TEST_CASE("an import that fails leaves the installed version, and nothing of its own") {
    const Folder from;
    const Folder own;
    REQUIRE(lcd::installPackageFrom(package(from, "1.0"), own.path).manifest);
    const Files before = filesIn(own.path);
    const auto refused = [&](const fs::path& what, const std::string& why, const std::string& foreign = "") {
        const lcd::InstallResult result = lcd::installPackageFrom(what, own.path);
        CHECK_FALSE(result.manifest);
        REQUIRE_FALSE(result.errors.empty());
        CHECK(result.errors.front() == why);
        CHECK(result.foreign == foreign);
        CHECK(filesIn(own.path) == before);
        CHECK(std::distance(fs::directory_iterator(own.path), {}) == 1);
        CHECK(text(own.path / "test.pack/t/track_data.json") == "{\"v\":\"1.0\"}");
    };
    const fs::path next = package(from, "2.0");
    SUBCASE("a file missing") {
        fs::remove(next / "t/track_data.json");
        refused(next, "t/track_data.json: named in mod.json but not in the package");
    }
    SUBCASE("a file of another kind") {
        write(next / "run.sh", "x");
        refused(next, "run.sh: not a file type a package may carry (glb, gltf, bin, json, webp, png, jpg, "
                      "jpeg, ktx2, ogg, "
                      "wav, mp3, txt, md)");
    }
    SUBCASE("no package") {
        fs::remove(next / "mod.json");
        refused(next, "No mod.json at the top of the package (or in its one folder)");
    }
    SUBCASE("a broken manifest") {
        write(next / "mod.json", "{");
        refused(next, lcd::checkModManifest("{").errors.front());
    }
    SUBCASE("another game's car") {
        fs::remove(next / "mod.json");
        write(next / "data.acd", "x");
        write(next / "body.kn5", "x");
        refused(next, "Not a mod package: it holds another game's circuit or car, or an archive of them",
                "ac-car");
    }
    SUBCASE("an archive of another kind") {
        write(from.path / "a.zip", "Rar!\x1a\x07 and so on, longer than a zip's end");
        refused(from.path / "a.zip", "this is a RAR archive named .zip, not a zip archive", "rar");
    }
    SUBCASE("not there") {
        refused(from.path / "none.zip", "the file can't be read");
    }
    SUBCASE("a file that fails while it is written") {
        class Failing : public lcd::PackageSource {
        public:
            Failing() { files_ = {{"mod.json", 1}, {"t/track_data.json", 1}}; }
            void read(const std::string& path, const lcd::ByteSink& to) override {
                const std::string words = manifest("2.0");
                to(std::as_bytes(std::span(words)));
                if (path != "mod.json")
                    throw lcd::ZipError(path + ": damaged");
            }
        } source;
        const lcd::InstallResult result = lcd::installPackage(source, own.path);
        CHECK(result.errors == Files{"t/track_data.json: damaged"});
        CHECK(filesIn(own.path) == before);
        CHECK(std::distance(fs::directory_iterator(own.path), {}) == 1);
    }
}

TEST_CASE("nothing outside the mods folder is replaced or removed") {
    const Folder from;
    const Folder own;
    const fs::path mine = package(from, "1.0");
    std::error_code error;
    fs::create_directory_symlink(mine, own.path / "linked", error);
    if (error)
        return; // Windows lets only some users make links
    CHECK_FALSE(lcd::isInFolder(own.path / "linked", own.path));
    const Files before = filesIn(mine);
    const lcd::InstallResult result = lcd::installPackageFrom(package(from, "2.0"), own.path);
    CHECK_FALSE(result.manifest);
    CHECK(filesIn(mine) == before);
    CHECK(text(mine / "t/track_data.json") == "{\"v\":\"1.0\"}");
    CHECK_FALSE(lcd::isInFolder(own.path, own.path));
    CHECK_FALSE(lcd::isInFolder(own.path / "../other", own.path));
    CHECK(lcd::isInFolder(own.path / "a/b", own.path));
    // A folder of that name that is no package stays too
    const Folder other;
    write(other.path / "test.pack/notes.txt", "mine");
    CHECK_FALSE(lcd::installPackageFrom(mine, other.path).manifest);
    CHECK(filesIn(other.path) == Files{"test.pack/notes.txt"});
}
