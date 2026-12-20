// Mod packages' manifests as the web version checks them (tests/mod_manifest_reference.json, from
// tools/mod-manifest-reference.ts): the same files taken, the same problems in the same words
#include "content/mod_manifest.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

const std::filesystem::path kRepository = LCD_REPOSITORY;

using Json = nlohmann::json;

Json reference() {
    std::ifstream in(kRepository / "native/tests/mod_manifest_reference.json");
    REQUIRE(in);
    return Json::parse(in);
}

std::vector<std::string> words(const Json& list) { return list.get<std::vector<std::string>>(); }

} // namespace

TEST_CASE("the game's known ids are the web's, in its order") {
    const Json known = reference()["known"];
    const lcd::ModKnownIds& mine = lcd::gameKnownIds();
    CHECK(mine.cars == words(known["cars"]));
    CHECK(mine.skinCars == words(known["skinCars"]));
    CHECK(mine.atlasCars == words(known["atlasCars"]));
    CHECK(mine.unfoldedCars == words(known["unfoldedCars"]));
    CHECK(mine.vehicles == words(known["vehicles"]));
    CHECK(mine.physicsBases == words(known["physicsBases"]));
}

TEST_CASE("manifests are taken or refused as the web's validateModManifest does") {
    const Json cases = reference()["cases"];
    REQUIRE(cases.size() > 1000);
    int taken = 0;
    for (std::size_t i = 0; i < cases.size(); i++) {
        const std::string text = cases[i]["text"].get<std::string>();
        const Json& answer = cases[i]["answer"];
        const lcd::ManifestResult result = lcd::checkModManifest(text);
        INFO("case " << i << ": " << text.substr(0, 400));
        if (answer.contains("manifest")) {
            CHECK_MESSAGE(result.manifest.has_value(), (result.errors.empty() ? "" : result.errors.front()));
            if (result.manifest)
                CHECK(Json::parse(lcd::manifestJson(*result.manifest)) == answer["manifest"]);
            taken++;
        } else {
            CHECK_FALSE(result.manifest.has_value());
            CHECK(result.errors == words(answer["errors"]));
        }
    }
    CHECK(taken > 100);
}

TEST_CASE("text that isn't JSON is one problem") {
    const lcd::ManifestResult result = lcd::checkModManifest("{ \"format\": 1,");
    CHECK_FALSE(result.manifest);
    REQUIRE(result.errors.size() == 1);
    CHECK(result.errors[0].starts_with("mod.json: "));
}

TEST_CASE("the repository's test car is taken") {
    std::ifstream in(kRepository / "test-content/cars/pontiac-bonneville-1958/mod.json");
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    const lcd::ManifestResult result = lcd::checkModManifest(text);
    REQUIRE(result.manifest);
    CHECK(result.manifest->id == "test.pontiac-1958");
    REQUIRE(result.manifest->cars);
    CHECK(result.manifest->cars->front().physicsModel == "vw-scirocco-gtx");
}
