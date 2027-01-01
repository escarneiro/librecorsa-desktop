// .7z and .rar archives: 7z ones written here by libarchive, RAR ones put together byte by byte (nothing but WinRAR
// may pack them). Real ones: LCD_ARCHIVE=FILE prints the checksum of each file in it.
#include "content/convertible.hpp"
#include "content/packed_archive.hpp"

#include <archive.h>
#include <archive_entry.h>
#include <doctest/doctest.h>
#include <nlohmann/json.hpp>
#include <zlib.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

#ifndef _WIN32
#include <locale.h>
#endif

namespace {

namespace fs = std::filesystem;
using Files = std::vector<std::pair<std::string, std::string>>;
using Json = nlohmann::json;

struct Folder {
    fs::path path = fs::temp_directory_path() / ("lcd-packed-" + std::to_string(std::random_device{}()));
    Folder() { fs::create_directories(path); }
    ~Folder() {
        std::error_code error;
        fs::remove_all(path, error);
    }
    Folder(const Folder&) = delete;
    Folder& operator=(const Folder&) = delete;
};

void write(const fs::path& file, const std::string& text) {
    std::ofstream(file, std::ios::binary) << text;
}
std::string text(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::stringstream out;
    out << in.rdbuf();
    return out.str();
}

std::string little(std::uint64_t value, int bytes) {
    std::string out;
    for (int i = 0; i < bytes; i++)
        out += static_cast<char>(value >> (8 * i) & 0xff);
    return out;
}
std::uint32_t crcOf(const std::string& bytes) {
    return static_cast<std::uint32_t>(
        crc32(0, reinterpret_cast<const Bytef*>(bytes.data()), static_cast<uInt>(bytes.size())));
}

std::string sevenZip(const Files& files) {
    std::string out(1 << 22, '\0');
    std::size_t used = 0;
#ifndef _WIN32
    const locale_t utf = newlocale(LC_CTYPE_MASK, "C.UTF-8", nullptr);
    const locale_t before = uselocale(utf);
#endif
    archive* a = archive_write_new();
    archive_write_set_format_7zip(a);
    REQUIRE(archive_write_open_memory(a, out.data(), out.size(), &used) == ARCHIVE_OK);
    for (const auto& [name, what] : files) {
        archive_entry* e = archive_entry_new();
#ifdef _WIN32
        // Its writer takes a UTF-8 name through the computer's character set, which may lack some of it
        archive_entry_copy_pathname_w(e, fs::path(std::u8string(name.begin(), name.end())).c_str());
#else
        archive_entry_set_pathname_utf8(e, name.c_str());
#endif
        const bool folder = name.ends_with('/');
        archive_entry_set_filetype(e, folder ? AE_IFDIR : AE_IFREG);
        archive_entry_set_perm(e, 0644);
        archive_entry_set_size(e, static_cast<la_int64_t>(what.size()));
        REQUIRE(archive_write_header(a, e) == ARCHIVE_OK);
        archive_write_data(a, what.data(), what.size());
        archive_entry_free(e);
    }
    REQUIRE(archive_write_close(a) == ARCHIVE_OK);
    archive_write_free(a);
#ifndef _WIN32
    uselocale(before);
    freelocale(utf);
#endif
    out.resize(used);
    return out;
}

/// A RAR 4 archive whose files are stored as they are. `flags`: the archive's own
std::string rar4(const Files& files, unsigned flags = 0) {
    const auto block = [](const std::string& body) { return little(crcOf(body) & 0xffff, 2) + body; };
    std::string out("Rar!\x1a\x07\x00", 7);
    out += block("\x73" + little(flags, 2) + little(13, 2) + little(0, 6));
    for (const auto& [name, what] : files)
        out += block("\x74" + little(0x8000, 2) + little(32 + name.size(), 2) + little(what.size(), 4) +
                     little(what.size(), 4) + "\x02" + little(crcOf(what), 4) + little(0x5c215c21, 4) + "\x14" +
                     "\x30" + little(name.size(), 2) + little(0x20, 4) + name) +
               what;
    return out + block("\x7b" + little(0x4000, 2) + little(7, 2));
}

std::string number(std::uint64_t value) {
    std::string out;
    for (; value > 0x7f; value >>= 7)
        out += static_cast<char>((value & 0x7f) | 0x80);
    return out + static_cast<char>(value);
}
/// A RAR 5 one
std::string rar5(const Files& files, std::uint64_t flags = 0, std::uint64_t firstBlock = 1) {
    const auto block = [](const std::string& body) {
        const std::string sized = number(body.size()) + body;
        return little(crcOf(sized), 4) + sized;
    };
    std::string out("Rar!\x1a\x07\x01\x00", 8);
    out += block(number(firstBlock) + number(0) + number(flags));
    for (const auto& [name, what] : files)
        out += block(number(2) + number(2) + number(what.size()) + number(4) + number(what.size()) +
                     number(0x20) + little(crcOf(what), 4) + number(0) + number(0) + number(name.size()) + name) +
               what;
    return out + block(number(5) + number(0) + number(0));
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

std::string readIn(lcd::PackageSource& source, const std::string& path) {
    std::string out;
    source.read(path, [&](std::span<const std::byte> piece) {
        out.append(reinterpret_cast<const char*>(piece.data()), piece.size());
    });
    return out;
}

/// Why it can't be read, or ""
std::string refusal(const fs::path& file) {
    try {
        const auto source = lcd::archiveSource(file);
        for (const std::string& path : source->paths())
            readIn(*source, path);
    } catch (const std::exception& why) {
        return why.what();
    }
    return "";
}

std::string noise(std::size_t size) {
    std::mt19937 random(7);
    std::string out(size, '\0');
    for (char& c : out)
        c = static_cast<char>(random());
    return out;
}

const std::vector<std::pair<std::string, std::string (*)(const Files&)>> kMakers{
    {"7z", [](const Files& f) { return sevenZip(f); }},
    {"rar 4", [](const Files& f) { return rar4(f); }},
    {"rar 5", [](const Files& f) { return rar5(f); }}};

} // namespace

TEST_CASE("packed archives: their files in any order, whatever the archive's name") {
    const Files files{{"car/ui/ui_car.json", R"({"name":"One"})"},
                      {"car/big.kn5", noise(700'000)},
                      {"car/empty.txt", ""},
                      {"car/.DS_Store", "x"},
                      {"car/skins/São Paulo/skin.txt", "red"},
                      {"car/data.acd", noise(100'000)}};
    for (const auto& [kind, make] : kMakers) {
        CAPTURE(kind);
        const Folder folder;
        // RAR 4 has such names in another way
        Files packed = files;
        if (kind == "rar 4")
            packed[4].first = "car/skins/Sao Paulo/skin.txt";
        const fs::path file = folder.path / "wrongly named.zip";
        write(file, make(packed));
        CHECK(lcd::packedKind(file) == (kind == "7z" ? "7z" : "rar"));
        const auto source = lcd::archiveSource(file);
        packed.erase(packed.begin() + 3);
        auto listed = source->files();
        std::ranges::sort(listed);
        std::vector<std::pair<std::string, std::uint64_t>> expected;
        for (const auto& [path, what] : packed)
            expected.emplace_back(path, what.size());
        std::ranges::sort(expected);
        CHECK(listed == expected);
        for (int round = 0; round < 2; round++)
            for (const auto& [path, what] : packed)
                CHECK(readIn(*source, path) == what);
        for (std::size_t i = packed.size(); i-- > 0;)
            CHECK(readIn(*source, packed[i].first) == packed[i].second);
        // One left half read
        CHECK_THROWS_AS(source->read("car/big.kn5", [](std::span<const std::byte>) { throw 1; }), int);
        CHECK(readIn(*source, "car/data.acd") == packed.back().second);
        CHECK(readIn(*source, "car/big.kn5") == packed[1].second);
    }
}

TEST_CASE("packed archives: a car is found in one and taken out") {
    for (const auto& [kind, make] : kMakers) {
        CAPTURE(kind);
        const Folder folder;
        write(folder.path / "cars.rar", make({{"readme.txt", "by me"},
                                              {"content/cars/one/body.kn5", "model"},
                                              {"content/cars/one/data.acd", "data"},
                                              {"content/cars/one/ui/ui_car.json", R"({"name":"The One"})"},
                                              {"../outside.txt", "no"}}));
        const auto source = lcd::archiveSource(folder.path / "cars.rar");
        const auto tree = lcd::archiveTree(*source);
        const std::vector<lcd::Convertible> found = lcd::convertiblesIn(*tree, "cars");
        REQUIRE(found.size() == 1);
        CHECK(found[0].kind == "ac-car");
        CHECK(lcd::ownNameOf(*tree, found[0]) == "The One");
        const fs::path out = lcd::unpackConvertible(*source, found[0], folder.path / "in");
        CHECK(text(out / "body.kn5") == "model");
        CHECK(text(out / "data.acd") == "data");
        CHECK(text(out / "readme.txt") == "by me");
        CHECK_FALSE(fs::exists(folder.path / "outside.txt"));
        CHECK_FALSE(fs::exists(folder.path / "in/outside.txt"));
    }
}

TEST_CASE("packed archives: a mod package is installed from one") {
    for (const auto& [kind, make] : kMakers) {
        CAPTURE(kind);
        const Folder folder;
        write(folder.path / "p.7z",
              make({{"pack/t/track_data.json", "{}"},
                    {"pack/mod.json", manifest("1.0")}}));
        const lcd::InstallResult result = lcd::installPackageFrom(folder.path / "p.7z", folder.path / "mods");
        REQUIRE_MESSAGE(result.manifest, (result.errors.empty() ? "" : result.errors.front()));
        CHECK(text(folder.path / "mods/test.pack/t/track_data.json") == "{}");
    }
}

TEST_CASE("packed archives: what can't be read is said") {
    const Folder folder;
    const fs::path file = folder.path / "a.rar";
    const std::string elsewhere = ": unpack it with another program, then choose its folder";
    const Files two{{"a.txt", noise(5000)}, {"b.txt", "second"}};
    SUBCASE("damaged") {
        for (const auto& [kind, make] : kMakers) {
            CAPTURE(kind);
            std::string bytes = make({{"a.txt", noise(200'000)}, {"b.txt", "second"}});
            CHECK((write(file, bytes), refusal(file)) == "");
            write(file, bytes.substr(0, bytes.size() / 2));
            CHECK(refusal(file) != "");
            bytes[bytes.size() / 2] ^= 1;
            write(file, bytes);
            CAPTURE(refusal(file));
            CHECK(refusal(file).starts_with(kind == "7z" ? "a.txt: the archive can't be read ("
                                                         : "a.txt: checksum mismatch (the archive is damaged)"));
            // The other file is still good
            const auto source = lcd::archiveSource(file);
            if (kind != "7z")
                CHECK(readIn(*source, "b.txt") == "second");
        }
        write(file, "Rar!\x1a\x07");
        CHECK(refusal(file) != "");
    }
    SUBCASE("a file twice") {
        write(file, rar5({{"a.txt", "1"}, {"a.txt", "2"}}));
        CHECK(refusal(file) == "a.txt is in the archive twice");
    }
    SUBCASE("in parts, or with a password") {
        write(file, rar5(two, 1));
        CHECK(refusal(file) == "it is one part of an archive in several" + elsewhere);
        write(file, rar4(two, 1));
        CHECK(refusal(file) == "it is one part of an archive in several" + elsewhere);
        write(file, rar4(two, 0x80));
        CHECK(refusal(file) == "archives with a password can't be read");
        write(file, rar5(two, 0, 4));
        CHECK(refusal(file) == "archives with a password can't be read");
    }
    SUBCASE("one file with a password, or only a reference") {
        // RAR 4's mark for it on the file's own header
        const std::string head = rar4({}).substr(0, 20);
        const std::string body = "\x74" + little(0x8004, 2) + little(37, 2) + little(1, 4) + little(1, 4) +
                                 "\x02" + little(crcOf("1"), 4) + little(0, 4) + "\x14" + "\x30" +
                                 little(5, 2) + little(0x20, 4) + "a.txt";
        write(file, head + little(crcOf(body) & 0xffff, 2) + body + "1");
        CHECK(refusal(file) == "a.txt is encrypted: archives with a password can't be read");
        // RAR 5's record of a hard link to a.txt
        const auto block = [](const std::string& header) {
            const std::string sized = number(header.size()) + header;
            return little(crcOf(sized), 4) + sized;
        };
        const std::string link = number(5) + number(4) + number(0) + number(5) + "a.txt";
        const std::string extra = number(link.size()) + link;
        const std::string one = rar5({{"a.txt", "1"}});
        const std::string end = block(number(5) + number(0) + number(0));
        write(file,
              one.substr(0, one.size() - end.size()) +
                  block(number(2) + number(3) + number(extra.size()) + number(0) + number(0) + number(0) +
                        number(0x20) + number(0) + number(0) + number(5) + "b.txt" + extra) +
                  end);
        CHECK(refusal(file) == "b.txt is only a reference to another file" + elsewhere);
    }
    SUBCASE("more files than any mod has") {
        Files many;
        for (int i = 0; i <= 200'000; i++)
            many.emplace_back(std::to_string(i), "");
        write(file, rar4(many));
        CHECK_THROWS_WITH(lcd::archiveSource(file), "the archive would unpack to more than any mod needs");
        many.pop_back();
        write(file, rar4(many));
        CHECK_NOTHROW(lcd::archiveSource(file));
    }
    SUBCASE("larger than it can be") {
        // Said to unpack to 3 GB
        std::string bytes = rar4({{"a.txt", "1"}});
        bytes = bytes.substr(0, 20);
        const std::string body = "\x74" + little(0x8000, 2) + little(37, 2) + little(1, 4) +
                                 little(3'000'000'000U, 4) + "\x02" + little(0, 4) + little(0, 4) + "\x14" + "\x33" +
                                 little(5, 2) + little(0x20, 4) + "a.txt";
        write(file, bytes + little(crcOf(body) & 0xffff, 2) + body + "1");
        CHECK(refusal(file) == "the archive would unpack to more than any mod needs");
    }
}

TEST_CASE("packed archive probe" * doctest::skip(std::getenv("LCD_ARCHIVE") == nullptr)) {
    const auto begin = std::chrono::steady_clock::now();
    const auto seconds = [&] {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
    };
    const auto source = lcd::archiveSource(std::getenv("LCD_ARCHIVE"));
    const auto tree = lcd::archiveTree(*source);
    for (const lcd::Convertible& item : lcd::convertiblesIn(*tree, "top"))
        std::printf("FOUND %s %s (%s)\n", item.kind.c_str(), item.path.c_str(), lcd::ownNameOf(*tree, item).c_str());
    std::printf("LOOKED %.1f s\n", seconds());
    for (const auto& [path, size] : source->files()) {
        uLong crc = crc32(0, nullptr, 0);
        source->read(path, [&](std::span<const std::byte> piece) {
            crc = crc32(crc, reinterpret_cast<const Bytef*>(piece.data()), static_cast<uInt>(piece.size()));
        });
        std::printf("CRC %08lX %llu %s\n", crc, static_cast<unsigned long long>(size), path.c_str());
    }
    std::printf("READ %.1f s\n", seconds());
}
