// The HUD's mirror against the web version's (tests/mirrors_reference.json, from tools/mirrors-reference.ts)
#include "hud/hud_mirror.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <fstream>

namespace {

using namespace lcd;
using Json = nlohmann::json;

Json reference() {
    std::ifstream file(LCD_REPOSITORY "/native/tests/mirrors_reference.json");
    REQUIRE(file);
    return Json::parse(file);
}

TEST_CASE("each view has the mirrors that it has in the web version") {
    const Json views = reference().at("views");
    std::size_t compared = 0;
    for (std::size_t i = 0; i < kDrivingViews; i++) {
        const auto view = static_cast<DrivingView>(i);
        const ViewTraits& traits = traitsOf(view);
        CAPTURE(traits.name);
        // The view from the hood is ours, and so is the one that the player turns, the web's free camera but
        // for the HUD's mirror
        const bool own = view == DrivingView::Around;
        const Json& theirs = views.at(own ? "free" : view == DrivingView::Hood ? "nose" : traits.name);
        CHECK(traits.facesMirrors == theirs["mirrorsInShot"].get<bool>());
        // On High, and below
        CHECK(traits.seesMirrors == theirs["outside"][0].get<bool>());
        CHECK((traits.seesMirrors && !traits.chases) == theirs["outside"][1].get<bool>());
        if (own)
            continue;
        for (std::size_t n = 0; n < 24; n++) {
            const hud::MirrorScene scene{.view = traits.hudMirror,
                                         .choice = static_cast<hud::MirrorChoice>(n / 8),
                                         .carMirrorsCoverSides = (n & 4) != 0,
                                         .racing = (n & 2) != 0,
                                         .othersAbout = (n & 1) != 0};
            CAPTURE(n);
            CHECK(hud::mirrorWanted(scene) ==
                  theirs["wanted"][n / 8][(n >> 2) & 1][(n >> 1) & 1][n & 1].get<bool>());
            compared++;
        }
    }
    CHECK(compared == 264);
}

TEST_CASE("the HUD's mirror is where the web version has it") {
    const Json all = reference();
    REQUIRE(all.at("rects").size() == 60);
    for (const Json& expected : all["rects"]) {
        const auto place = hud::mirrorPlace(expected[0].get<double>());
        REQUIRE(place.has_value());
        CHECK(place->x == expected[1]["x"].get<double>());
        CHECK(place->y == expected[1]["y"].get<double>());
        CHECK(place->width == expected[1]["w"].get<double>());
        CHECK(place->height == expected[1]["h"].get<double>());
    }
    CHECK_FALSE(hud::mirrorPlace(639.0).has_value());
}

TEST_CASE("a glance past the car's mirrors doesn't make the HUD's flash") {
    hud::SeenMirrors mirrors;
    CHECK_FALSE(mirrors.update(false, 0.0));
    // The first change counts at once, and then none for a second
    CHECK(mirrors.update(true, 10.0));
    CHECK(mirrors.update(false, 20.0));
    CHECK(mirrors.update(true, 500.0));
    CHECK(mirrors.update(false, 1009.0));
    CHECK_FALSE(mirrors.update(false, 1010.0));
    CHECK_FALSE(mirrors.update(true, 2009.0));
    CHECK(mirrors.update(true, 2010.0));
}

} // namespace
