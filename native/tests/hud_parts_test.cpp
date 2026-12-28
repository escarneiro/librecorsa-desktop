// Moving, resizing and hiding the HUD's groups against the web version's editor
// (tests/hud_parts_reference.inc, from tools/hud-parts-reference.ts). How they are saved is in
// settings_test.cpp
#include "content/hud_parts.hpp"
#include "fingerprint.hpp"

#include <doctest/doctest.h>

#include <cmath>
#include <string>
#include <vector>

using namespace lcd;

namespace {

#include "hud_parts_reference.inc"

struct Made {
    Inputs in;

    bool chance(double share) { return in.within(0.0, 1.0) < share; }
    double whole(double lo, double hi) { return std::floor(in.within(lo, hi)); }
    HudPlace window() {
        const double width = whole(700.0, 3900.0);
        const bool low = chance(0.2);
        return {width, low ? whole(360.0, 560.0) : whole(560.0, 2200.0)};
    }
    HudBox box(double w, double h) {
        HudBox out;
        out.width = whole(20.0, w * 0.4);
        out.height = whole(16.0, h * 0.4);
        out.left = whole(0.0, w - out.width);
        out.top = whole(0.0, h - out.height);
        return out;
    }
    std::string part() { return kHudParts[static_cast<std::size_t>(whole(0.0, 9.0))]; }
};

} // namespace

TEST_CASE("a panel of the HUD is dragged and pulled as in the web version") {
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        const HudPlace window = made.window();
        const std::string id = made.part();
        const bool moves = made.chance(0.5);
        HudPart part;
        part.x = made.in.within(-60.0, 60.0);
        part.y = made.in.within(-60.0, 60.0);
        part.scale = made.in.within(0.5, 2.0);
        const HudBox box = made.box(window.x, window.y);
        const double dx = made.whole(-window.x, window.x);
        const double dy = made.whole(-window.y, window.y);
        const HudPart out = moves ? draggedHudPart(part, box, dx, dy, window.x, window.y)
                                  : pulledHudPart(part, box, hudHandle(id), dx, dy);
        const HudPart kept = keptHudPart(out).value_or(HudPart{});
        for (const double v : {out.x, out.y, out.scale, kept.x, kept.y, kept.scale})
            print.add(v);
    }
    CHECK(print.matches(kReferences[0]));
}

TEST_CASE("a panel's handle is where the web version draws it") {
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        const std::string id = made.part();
        const HudBox at = hudHandleBox(made.box(1920.0, 1080.0), hudHandle(id));
        for (const double v : {at.left, at.top, at.width, at.height})
            print.add(v);
    }
    CHECK(print.matches(kReferences[1]));
}

TEST_CASE("the editor's bar keeps off the panels as in the web version") {
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        const HudPlace window = made.window();
        std::vector<HudReach> reach(static_cast<std::size_t>(made.whole(0.0, 9.0)));
        for (HudReach& r : reach) {
            r.box = made.box(window.x, window.y);
            r.weight = made.chance(0.2) ? 4.0 : 1.0;
        }
        const double width = made.chance(0.1) ? window.x : 560.0;
        const double height = made.whole(80.0, 200.0);
        const HudPlace at = hudBarPlace(reach, width, height, window.x, window.y);
        print.add(at.x);
        print.add(at.y);
    }
    CHECK(print.matches(kReferences[2]));
}
