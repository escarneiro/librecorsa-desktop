#include "content/content_catalogue.hpp"
#include "content/mod_store.hpp"
#include "tests/made_up_signer.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <vector>

namespace fs = std::filesystem;
using lcd::Catalogue;
using lcd::PublicKey;
using lcd::test::Signer;

namespace {

const std::string kSha = "0123456789abcdef" + std::string(48, 'a');

std::string catalogueText(int published = 3,
                          const std::string& file = "packages/acme.ring/0123456789abcdef.zip",
                          int format = 1) {
    return R"({"format":)" + std::to_string(format) + R"(,"published":)" + std::to_string(published) +
           R"(,"packages":[)"
           R"({"id":"acme.ring","kind":"tracks","name":"The Ring","version":"1.0","description":"",)"
           R"("credit":{"author":"Acme","license":"CC BY 4.0","url":"https://example.org"},)"
           R"("file":")" +
           file + R"(","bytes":1234,"sha256":")" + kSha +
           R"(",)"
           R"("tracks":[{"id":"gp","name":"The Ring","layout":"GP","country":"Nowhere","lengthM":4200.5,"turns":12,)"
           R"("outline":[[0,0],[10.5,-3]]}]},)"
           R"({"id":"acme.cars","kind":"cars","name":"Acme cars","file":"packages/acme.cars/aaaaaaaaaaaaaaaa.zip",)"
           R"("bytes":99,"sha256":")" +
           std::string(64, 'a') +
           R"(","credit":{"author":"Acme","license":"Own"},)"
           R"("cars":[{"id":"rocket","title":"Rocket","sub":"1999","classId":"gt3","year":1999,)"
           R"("preview":"previews/bbbbbbbbbbbbbbbb.webp"}]}]})";
}

} // namespace

TEST_CASE("content catalogue: a signed one reads whole") {
    const Signer signer;
    const std::string text = catalogueText();
    const lcd::CatalogueRead read = lcd::readCatalogue(text, signer.sign(text), signer.publicKey);
    REQUIRE_MESSAGE(read.catalogue, read.error);
    const Catalogue& c = *read.catalogue;
    CHECK(c.published == 3);
    REQUIRE(c.packages.size() == 2);
    const lcd::CataloguePackage* ring = c.package("acme.ring");
    REQUIRE(ring != nullptr);
    CHECK(ring->name == "The Ring");
    CHECK(ring->bytes == 1234);
    CHECK(ring->credit.author == "Acme");
    CHECK(ring->credit.url == "https://example.org");
    REQUIRE(ring->tracks.size() == 1);
    CHECK(ring->tracks[0].lengthM == doctest::Approx(4200.5));
    CHECK(ring->tracks[0].turns == 12);
    REQUIRE(ring->tracks[0].outline.size() == 2);
    CHECK(ring->tracks[0].outline[1][1] == doctest::Approx(-3));
    CHECK(ring->cars.empty());
    CHECK(c.packageOfTrack("mod:acme.ring/gp") == ring);
    CHECK(c.packageOfTrack("mod:acme.ring/short") == nullptr);
    CHECK(c.packageOfTrack("acme.ring/gp") == nullptr);
    const lcd::CataloguePackage* cars = c.packageOfCar("mod:acme.cars/rocket");
    REQUIRE(cars != nullptr);
    CHECK(cars->cars[0].year == 1999);
    CHECK(cars->cars[0].preview == "previews/bbbbbbbbbbbbbbbb.webp");
    CHECK(c.packageOfCar("mod:acme.ring/gp") == nullptr);
}

TEST_CASE("content catalogue: what isn't the maintainer's is refused") {
    const Signer signer;
    const Signer other;
    std::string text = catalogueText();
    const std::vector<std::byte> signature = signer.sign(text);

    SUBCASE("one byte changed") {
        std::string changed = text;
        changed[changed.find("1234")] = '9';
        const lcd::CatalogueRead read = lcd::readCatalogue(changed, signature, signer.publicKey);
        CHECK_FALSE(read.catalogue);
        CHECK(read.error.find("isn't signed") != std::string::npos);
    }
    SUBCASE("another key's signature") {
        CHECK_FALSE(lcd::readCatalogue(text, other.sign(text), signer.publicKey).catalogue);
        CHECK_FALSE(lcd::readCatalogue(text, signature, other.publicKey).catalogue);
    }
    SUBCASE("no signature, or a short one") {
        CHECK_FALSE(lcd::readCatalogue(text, {}, signer.publicKey).catalogue);
        CHECK_FALSE(lcd::readCatalogue(text, std::span(signature).first(63), signer.publicKey).catalogue);
        std::vector<std::byte> longer = signature;
        longer.push_back(std::byte{0});
        CHECK_FALSE(lcd::readCatalogue(text, longer, signer.publicKey).catalogue);
    }
    SUBCASE("a signature with one bit turned") {
        std::vector<std::byte> turned = signature;
        turned[17] ^= std::byte{4};
        CHECK_FALSE(lcd::readCatalogue(text, turned, signer.publicKey).catalogue);
    }
}

TEST_CASE("content catalogue: an older one than kept is refused") {
    const Signer signer;
    const std::string text = catalogueText(3);
    CHECK(lcd::readCatalogue(text, signer.sign(text), signer.publicKey, 3).catalogue);
    CHECK(lcd::readCatalogue(text, signer.sign(text), signer.publicKey, 2).catalogue);
    const lcd::CatalogueRead old = lcd::readCatalogue(text, signer.sign(text), signer.publicKey, 4);
    CHECK_FALSE(old.catalogue);
    CHECK(old.error.find("older catalogue (3) than the one kept (4)") != std::string::npos);
}

TEST_CASE("content catalogue: signed but wrong is refused whole") {
    const Signer signer;
    const auto refused = [&](const std::string& text) {
        const lcd::CatalogueRead read = lcd::readCatalogue(text, signer.sign(text), signer.publicKey);
        CAPTURE(read.error);
        return !read.catalogue && !read.error.empty();
    };
    // Its file isn't named by its hash, or leads elsewhere
    CHECK(refused(catalogueText(3, "packages/acme.ring/ffffffffffffffff.zip")));
    CHECK(refused(catalogueText(3, "packages/acme.cars/0123456789abcdef.zip")));
    CHECK(refused(catalogueText(3, "../packages/acme.ring/0123456789abcdef.zip")));
    CHECK(refused("not json"));
    CHECK(refused("[]"));
    CHECK(refused(R"({"format":1,"published":1})"));
    const lcd::CatalogueRead newer = [&] {
        const std::string text = catalogueText(3, "packages/acme.ring/0123456789abcdef.zip", 2);
        return lcd::readCatalogue(text, signer.sign(text), signer.publicKey);
    }();
    CHECK(newer.error.find("newer kind") != std::string::npos);
    // The same package twice
    std::string twice = catalogueText();
    twice.replace(twice.find("\"acme.cars\""), 11, "\"acme.ring\"");
    twice.replace(twice.find("packages/acme.cars/"), 19, "packages/acme.ring/");
    CHECK(refused(twice));
}

TEST_CASE("content catalogue: public keys are 64 hex digits") {
    CHECK(lcd::publicKeyOf(std::string(64, 'a')));
    CHECK(lcd::publicKeyOf("d97ec1973debde333c9ca5f526b921cb6301e58004c0d875c0825cb8a990aed4")->at(0) ==
          0xd9);
    CHECK_FALSE(lcd::publicKeyOf(std::string(63, 'a')));
    CHECK_FALSE(lcd::publicKeyOf(std::string(64, 'A')));
    CHECK_FALSE(lcd::publicKeyOf(std::string(62, 'a') + "g0"));
}

// The bucket as downloads.py writes it, read with the key the game carries: LCD_CONTENT_BUCKET=FOLDER.
// Installs its smallest package as the game will
TEST_CASE("content server probe" * doctest::skip(std::getenv("LCD_CONTENT_BUCKET") == nullptr)) {
    const fs::path bucket = std::getenv("LCD_CONTENT_BUCKET");
    const auto whole = [](const fs::path& file) {
        std::ifstream in(file, std::ios::binary);
        std::stringstream s;
        s << in.rdbuf();
        return s.str();
    };
    const std::string text = whole(bucket / "catalogue.json");
    const std::string sig = whole(bucket / "catalogue.json.sig");
    const lcd::CatalogueRead read =
        lcd::readCatalogue(text, std::as_bytes(std::span(sig)), *lcd::publicKeyOf(LCD_CATALOGUE_KEY));
    REQUIRE_MESSAGE(read.catalogue, read.error);
    MESSAGE(read.catalogue->packages.size() << " packages, published " << read.catalogue->published);
    const auto smallest =
        std::ranges::min_element(read.catalogue->packages, {}, &lcd::CataloguePackage::bytes);
    const fs::path into = fs::temp_directory_path() / ("lcd-probe-" + std::to_string(std::random_device{}()));
    const lcd::InstallResult installed = lcd::installPackageFrom(bucket / smallest->file, into);
    std::string errors;
    for (const std::string& e : installed.errors)
        errors += e + "; ";
    CHECK_MESSAGE(installed.manifest, errors);
    if (installed.manifest)
        CHECK(installed.manifest->id == smallest->id);
    fs::remove_all(into);
}
