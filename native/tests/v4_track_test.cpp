// Physics V4's ground against upstream's Rust (`lc-track`, revision 10), to the last bit: the circuit models'
// ground and both contact patches on it (tests/v4_ground_reference.json), the surfaces, the strips' loads,
// the rubber on the road and the asphalt's heat (tests/v4_track_reference.json). Both made by
// tools/v4-reference.
#include "content/circuit_ground.hpp"
#include "content/model.hpp"
#include "sim/contact_patch.hpp"
#include "sim/mesh_ground.hpp"
#include "sim/surface.hpp"
#include "sim/tyre_load.hpp"
#include "v4/asphalt.hpp"
#include "v4/road.hpp"
#include "v4/tread_patch.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

namespace {

using namespace lcd;
using Json = nlohmann::json;

const std::filesystem::path kRepository = LCD_REPOSITORY;

Json read(const char* name) {
    std::ifstream in(kRepository / "native/tests" / name);
    REQUIRE(in);
    return Json::parse(in);
}

const Json& groundReference() {
    static const Json all = read("v4_ground_reference.json");
    return all;
}
const Json& trackReference() {
    static const Json all = read("v4_track_reference.json");
    return all;
}
const Json& models() {
    static const Json all = read("circuit_ground_reference.json");
    return all;
}

/// A number of the reference, or what JSON has none for as a word
double num(const Json& v) {
    if (v.is_string()) {
        const std::string& s = v.get_ref<const std::string&>();
        if (s == "inf")
            return std::numeric_limits<double>::infinity();
        if (s == "-inf")
            return -std::numeric_limits<double>::infinity();
        REQUIRE(s == "nan");
        return std::numeric_limits<double>::quiet_NaN();
    }
    return v.get<double>();
}

/// The same to the bit; any NaN is any other
bool bits(double expected, double actual) {
    if (std::isnan(expected) && std::isnan(actual))
        return true;
    return std::bit_cast<std::uint64_t>(expected) == std::bit_cast<std::uint64_t>(actual);
}

/// Numbers, lists of numbers and names alike, to the bit
bool same(const Json& expected, const Json& actual) {
    if (expected.is_array() != actual.is_array())
        return false;
    if (expected.is_array()) {
        if (expected.size() != actual.size())
            return false;
        for (std::size_t i = 0; i < expected.size(); i++)
            if (!same(expected[i], actual[i]))
                return false;
        return true;
    }
    if (expected.is_string() && actual.is_string())
        return expected == actual;
    if (expected.is_string() && expected.get_ref<const std::string&>().size() > 4)
        return false;
    return bits(num(expected), num(actual));
}

Json word(double x) {
    if (std::isnan(x))
        return "nan";
    if (std::isinf(x))
        return x > 0.0 ? "inf" : "-inf";
    return x;
}

/// A hit as the reference lists it; `name` left out for a ground without layers
Json listed(bool found, const GroundHit& hit, const MeshGround* ground) {
    if (!found)
        return Json::array({0});
    const SurfaceTraits& t = hit.traits;
    Json out = Json::array({1, word(hit.height), word(hit.normal.x), word(hit.normal.y), word(hit.normal.z),
                            static_cast<int>(hit.surface), word(hit.grip), word(t.grip), word(t.wetGrip),
                            word(t.drag), word(t.bumpHeight), word(t.bumpLength), word(t.bumpRise),
                            word(t.rumble), t.onTrack ? 1 : 0, word(t.highest)});
    out.push_back(ground ? Json(ground->layerName(hit.layer)) : Json("flat"));
    return out;
}

Json enveloped(bool found, const v4::PatchGround& e, const MeshGround* ground) {
    if (!found)
        return Json::array({0});
    return Json::array({listed(true, e.hit, ground), word(e.slope), word(e.roll),
                        Json::array({word(e.strips[0]), word(e.strips[1]), word(e.strips[2])}), word(e.kerb),
                        e.places});
}

/// FNV-1a 64 of a text, as hex
std::string textHash(const std::string& text) {
    std::uint64_t h = 0xcbf29ce484222325ULL;
    for (const char c : text) {
        h ^= static_cast<unsigned char>(c);
        h *= 0x100000001b3ULL;
    }
    char out[17];
    std::snprintf(out, sizeof out, "%016llx", static_cast<unsigned long long>(h));
    return out;
}

/// FNV-1a 64 over numbers' bits, NaN as one: as the reference folds its rows
std::uint64_t fold(std::uint64_t h, const std::vector<double>& numbers) {
    for (const double x : numbers) {
        const std::uint64_t b = std::isnan(x) ? 0x7ff8000000000000ULL : std::bit_cast<std::uint64_t>(x);
        for (int k = 0; k < 64; k += 8) {
            h ^= (b >> k) & 0xFF;
            h *= 0x100000001b3ULL;
        }
    }
    return h;
}

std::string hex(std::uint64_t h) {
    char out[17];
    std::snprintf(out, sizeof out, "%016llx", static_cast<unsigned long long>(h));
    return out;
}

std::vector<std::byte> decoded(const std::string& base64) {
    static constexpr std::string_view kDigits =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::vector<std::byte> out;
    unsigned buffer = 0;
    int bitCount = 0;
    for (const char c : base64) {
        if (c == '=')
            break;
        buffer = buffer << 6 | static_cast<unsigned>(kDigits.find(c));
        bitCount += 6;
        if (bitCount >= 8) {
            bitCount -= 8;
            out.push_back(static_cast<std::byte>((buffer >> bitCount) & 0xFF));
        }
    }
    return out;
}

/// Both patches at a place the reference chose
void checkPatch(const Json& p, Ground& ground, const MeshGround* named) {
    const Json& at = p.at("at");
    const Json& tyre = p.at("tyre");
    const double x = num(at[0]), z = num(at[1]), from = num(at[2]);
    const GroundPoint ahead{num(at[3]), num(at[4])};
    const double radius = num(tyre[0]), tread = num(tyre[2]), steepest = num(tyre[3]);
    const v4::TreadPatch patch = v4::TreadPatch::forTyre(radius, num(tyre[1]), tread);
    CHECK(bits(num(p.at("halfLength")), patch.halfLength));
    v4::PatchGround e;
    const bool found = patch.under(ground, x, z, from, ahead, e);
    const Json mine = enveloped(found, e, named);
    CHECK_MESSAGE(same(p.at("envelope"), mine), p.at("envelope").dump() << "\n" << mine.dump());

    const ContactPatch five{.middle = {x, z},
                            .from = from,
                            .heading = ahead,
                            .halfLength = patch.halfLength,
                            .halfWidth = tread * 0.5,
                            .radius = radius,
                            .steepest = steepest};
    GroundHit hit;
    const bool touched = groundUnder(five, ground, hit);
    const Json contact = listed(touched, hit, named);
    CHECK_MESSAGE(same(p.at("contact"), contact), p.at("contact").dump() << "\n" << contact.dump());
}

SurfaceTraits traitsOf(const Json& which) {
    SurfaceTraits t = kUsualSurfaces[static_cast<Surface>(which[0].get<int>())];
    t.bumpHeight = num(which[1]);
    t.bumpLength = num(which[2]);
    t.bumpRise = num(which[3]);
    return t;
}

v4::AsphaltWeather weatherOf(const Json& e) {
    return {.air = num(e[0]),
            .sun = num(e[1]),
            .cloud = num(e[2]),
            .wind = num(e[3]),
            .humidity = num(e[4]),
            .water = num(e[5]),
            .deep = num(e[6])};
}

std::string roadHash(const v4::Road& road) {
    std::vector<double> all;
    for (const float x : road.laneRubber)
        all.push_back(x);
    for (const float x : road.laneMarbles)
        all.push_back(x);
    all.insert(all.end(), road.lineRubber.begin(), road.lineRubber.end());
    all.insert(all.end(), road.offLineMarbles.begin(), road.offLineMarbles.end());
    all.insert(all.end(), road.warmth.begin(), road.warmth.end());
    all.push_back(road.baseTemperature);
    all.push_back(road.pace);
    if (const auto& a = road.asphalt()) {
        for (const v4::AsphaltCell& c : a->cells) {
            all.push_back(c.skin);
            all.push_back(c.under);
        }
        all.insert(all.end(), a->pendingFriction.begin(), a->pendingFriction.end());
    }
    return hex(fold(0xcbf29ce484222325ULL, all));
}

Json sampleList(const v4::RoadSample& s) {
    Json wheels = Json::array(), marbles = Json::array();
    for (std::size_t w = 0; w < 4; w++) {
        wheels.push_back(word(s.wheelGrip[w]));
        marbles.push_back(word(s.wheelMarbles[w]));
    }
    return Json::array({word(s.grip), word(s.marbles), word(s.rubber), word(s.temperature),
                        word(s.grooveWetPenalty), wheels, marbles});
}

std::array<double, 4> four(const Json& v) {
    return {num(v[0]), num(v[1]), num(v[2]), num(v[3])};
}

} // namespace

TEST_CASE("physics V4: a circuit model's ground, and both contact patches on it, are upstream's") {
    const Json& cases = groundReference().at("cases");
    REQUIRE(cases.size() == models().at("cases").size());
    std::size_t grounds = 0, asked = 0;
    for (std::size_t c = 0; c < cases.size(); c++) {
        const Json& expected = cases[c];
        const Json& made = models().at("cases")[c];
        CAPTURE(c);
        REQUIRE(textHash(made.at("glb").get<std::string>()) == expected.at("model").get<std::string>());
        if (expected.at("ground").is_null()) {
            continue;
        }
        const Model model = parseModel(decoded(made.at("glb").get<std::string>()));
        const bool fitted = expected.at("fitted").get<bool>();
        const auto layers = modelGroundLayers(model, fitted, expected.at("scanRunoff").get<bool>());
        REQUIRE(layers.has_value());
        grounds++;
        const Json& web = expected.at("ground");
        REQUIRE(layers->size() == web.at("layers").size());
        for (std::size_t l = 0; l < layers->size(); l++) {
            CAPTURE(l);
            CHECK((*layers)[l].name == web.at("layers")[l].at("name").get<std::string>());
            CHECK((*layers)[l].corners.size() == 3 * web.at("layers")[l].at("triangles").get<std::size_t>());
        }
        MeshGround ground(*layers, kUsualSurfaces, fitted);
        ground.asV4();
        for (const Json& q : web.at("hits")) {
            GroundHit hit;
            const Json& at = q.at("at");
            const bool found = ground.at({num(at[0]), num(at[1])}, num(at[2]), hit);
            const Json mine = listed(found, hit, &ground);
            CHECK_MESSAGE(same(q.at("hit"), mine), at.dump() << "\n"
                                                             << q.at("hit").dump() << "\n"
                                                             << mine.dump());
            asked++;
        }
        for (const Json& q : web.at("many")) {
            std::vector<GroundPoint> places;
            for (std::size_t k = 0; k < q.at("xs").size(); k++)
                places.push_back({num(q.at("xs")[k]), num(q.at("zs")[k])});
            const auto full = q.at("full").get<std::size_t>();
            std::vector<GroundHit> hits(8);
            const unsigned found =
                ground.atEach(places, num(q.at("probe")), std::span(hits).first(places.size()), full);
            Json mine = Json::array({found});
            for (std::size_t k = 0; k < places.size(); k++)
                if ((found >> k) & 1U)
                    mine.push_back(k < full ? listed(true, hits[k], &ground) : word(hits[k].height));
            CHECK_MESSAGE(same(q.at("answers"), mine), q.at("answers").dump() << "\n" << mine.dump());
            asked++;
        }
        for (const Json& q : web.at("base")) {
            GroundHit hit;
            const Json& at = q.at("at");
            const bool found = ground.withoutKerbs({num(at[0]), num(at[1])}, num(at[2]), hit);
            CHECK_MESSAGE(same(q.at("hit"), listed(found, hit, &ground)), q.at("hit").dump());
            asked++;
        }
        for (const Json& p : web.at("patches")) {
            checkPatch(p, ground, &ground);
            asked++;
        }
    }
    MESSAGE(grounds << " models with ground, " << asked << " questions");
    CHECK(grounds > 50);
}

TEST_CASE("physics V4: both contact patches on level ground are upstream's") {
    for (const Json& p : groundReference().at("flat")) {
        FlatGround ground(num(p.at("flat")[0]), static_cast<Surface>(p.at("flat")[1].get<int>()));
        checkPatch(p, ground, nullptr);
    }
}

TEST_CASE("physics V4: the surfaces, the patch's length and the strips' loads are upstream's") {
    const Json& t = trackReference();
    for (const Json& c : t.at("halfLength"))
        CHECK(bits(num(c[2]), v4::patchHalfLength(num(c[0]), num(c[1]))));
    const Json& s = t.at("surfaces");
    for (const Json& c : s.at("drag")) {
        SurfaceTraits traits;
        traits.drag = num(c[0]);
        CHECK_MESSAGE(bits(num(c[3]), ploughDrag(traits, num(c[1]), num(c[2]))), c.dump());
    }
    for (const Json& c : s.at("kerb"))
        CHECK(bits(num(c[1]), kerbHeight(num(c[0]))));
    for (const Json& c : s.at("ripple"))
        CHECK_MESSAGE(bits(num(c[3]), bumpAt(traitsOf(c[0]), num(c[1]), num(c[2]), true)), c.dump());
    for (const Json& c : t.at("strips").at("shares")) {
        const Json& i = c[0];
        const Strips out = stripLoads({.camber = num(i[0]),
                                       .pressure = num(i[1]),
                                       .bestPressure = num(i[2]),
                                       .crown = num(i[3]),
                                       .growth = num(i[4]),
                                       .camberShift = num(i[5]),
                                       .sideways = num(i[6])});
        CHECK_MESSAGE(same(c[1], Json::array({out[0], out[1], out[2]})), c.dump());
    }
    for (const Json& c : t.at("strips").at("moment")) {
        const Json& i = c[0];
        const double mx = tippingMoment({.load = num(i[0]),
                                         .sideForce = num(i[1]),
                                         .width = num(i[2]),
                                         .inward = num(i[3]),
                                         .strips = {num(i[4][0]), num(i[4][1]), num(i[4][2])},
                                         .corneringStiffness = num(i[5]),
                                         .relaxation = num(i[6])});
        CHECK_MESSAGE(bits(num(c[1]), mx), c.dump());
    }
}

TEST_CASE("physics V4: the asphalt's heat is upstream's") {
    const Json& a = trackReference().at("asphalt");
    const v4::AsphaltMaterial material;
    for (const Json& c : a.at("cells")) {
        v4::AsphaltCell cell{num(c[0][0]), num(c[0][1])};
        const v4::AsphaltFlows q = v4::stepCell(cell, material, weatherOf(c[1]), num(c[2]), num(c[3]));
        CHECK_MESSAGE(same(c[4], Json::array({word(cell.skin), word(cell.under)})), c.dump());
        const Json flows = Json::array(
            {word(q.sun), word(q.sky), word(q.air), word(q.evaporation), word(q.friction), word(q.toUnder)});
        CHECK_MESSAGE(same(c[5], flows), c.dump() << "\n" << flows.dump());
    }
    for (const Json& c : a.at("extra")) {
        CHECK(bits(num(c[2]), v4::saturationVapour(num(c[0]))));
        CHECK(bits(num(c[3]), v4::skyTemperature(num(c[0]), num(c[1]))));
    }
}

TEST_CASE("physics V4: the rubber on the road through a session is upstream's") {
    const Json& r = trackReference().at("road");
    for (const Json& c : r.at("helpers")) {
        const Json& i = c[0];
        CHECK(bits(num(c[1]), v4::wetnessOfWater(num(i[0]))));
        CHECK(bits(num(c[2]), v4::wetGrooveGrip(num(i[1]), num(i[2]), num(i[3]), num(i[4]))));
        CHECK_MESSAGE(bits(num(c[3]), v4::bestGrip(num(i[2]))), c.dump());
    }
    for (const Json& c : r.at("wheels")) {
        const Json& i = c[0];
        std::array<std::optional<std::array<double, 2>>, 4> wheels;
        for (std::size_t w = 0; w < 4; w++)
            if (!i[6][w].is_null())
                wheels[w] = std::array{num(i[6][w][0]), num(i[6][w][1])};
        std::array<double, 4> s{}, aside{};
        v4::wheelsOnTheLap(num(i[0]), num(i[1]), num(i[2]), {num(i[3][0]), num(i[3][1])},
                           {num(i[4][0]), num(i[4][1])}, {num(i[5][0]), num(i[5][1])}, wheels, num(i[7]),
                           num(i[8]), s, aside);
        CHECK_MESSAGE(same(c[1], Json::array({s[0], s[1], s[2], s[3]})), c.dump());
        CHECK_MESSAGE(same(c[2], Json::array({aside[0], aside[1], aside[2], aside[3]})), c.dump());
    }
    std::size_t script = 0;
    for (const Json& sc : r.at("scripts")) {
        CAPTURE(script++);
        v4::Road road(num(sc.at("length")), num(sc.at("base")));
        std::size_t step = 0;
        for (const Json& op : sc.at("ops")) {
            CAPTURE(step++);
            const Json& o = op[0];
            const std::string what = o[0].get<std::string>();
            Json got;
            if (what == "car")
                road.carPass(num(o[1]), num(o[2]), num(o[3]), num(o[4]), num(o[5]));
            else if (what == "wheel")
                road.wheelPass(num(o[1]), num(o[2]), num(o[3]), num(o[4]), num(o[5]));
            else if (what == "wash")
                road.weatherWash(num(o[1]), num(o[2]));
            else if (what == "rain")
                road.rainOn(num(o[1]), num(o[2]));
            else if (what == "asphalt")
                road.stepAsphalt(num(o[1]), weatherOf(o[2]));
            else if (what == "scale")
                road.pace = num(o[1]);
            else if (what == "hold")
                road.holdFullGrip(o[1].get<bool>());
            else if (what == "reset")
                road.reset(num(o[1]));
            else if (what == "sample")
                got = sampleList(road.sample(num(o[1]), num(o[2]), num(o[3]), num(o[4]), num(o[5])));
            else if (what == "wheels") {
                v4::RoadSample out;
                road.sampleWheels(four(o[1]), four(o[2]), num(o[3]), four(o[4]), num(o[5]), num(o[6]), out);
                got = sampleList(out);
            } else if (what == "flux") {
                std::vector<double> folded;
                for (const v4::RoadFlux& f : road.flux(static_cast<float>(num(o[1]))))
                    for (const float x : {f.rubberLine, f.wetLine, f.wetOffLine, f.marblesOffLine,
                                          f.temperature, f.standingWater, f.rippleEnergy})
                        folded.push_back(x);
                got = hex(fold(0xcbf29ce484222325ULL, folded));
            } else if (what == "mean")
                got = word(road.meanLineRubber());
            else if (what == "hash")
                got = roadHash(road);
            else
                FAIL("an unknown step: " << what);
            if (!op[1].is_null())
                REQUIRE_MESSAGE(same(op[1], got), o.dump() << "\n" << op[1].dump() << "\n" << got.dump());
        }
        CHECK(roadHash(road) == sc.at("end").get<std::string>());
    }
}
