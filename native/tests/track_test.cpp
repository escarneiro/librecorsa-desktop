#include "content/track_file.hpp"
#include "sim/track.hpp"

#include <doctest/doctest.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

namespace {

struct FieldReference {
    const char* name;
    std::uint64_t hash;
};
struct TrackReference {
    std::size_t samples;
    std::uint64_t places, curvatures, heights;
    /// segment, t, s, lateral
    std::uint64_t located[4];
    /// s, lateral, distanceSquared
    std::uint64_t projected[3];
};
#include "track_reference.inc"

const std::filesystem::path kTestPadFile = LCD_REPOSITORY "/test-content/tracks/test_pad/track_data.json";
const std::filesystem::path kHillyFile = LCD_REPOSITORY "/native/tests/hilly_track.json";

/// As `Fnv` in tools/track-reference.ts
class Fnv {
public:
    void add(double value) {
        const auto bits = std::bit_cast<std::uint64_t>(value);
        for (int i = 0; i < 64; i += 8)
            byte(static_cast<unsigned char>(bits >> i));
    }
    void add(const std::string& text) {
        for (const char c : text)
            byte(static_cast<unsigned char>(c));
        byte(0);
    }
    std::uint64_t hash = 0xcbf29ce484222325ULL;

private:
    void byte(unsigned char b) { hash = (hash ^ b) * 0x100000001b3ULL; }
};

/// As `randomFrom` in tools/track-reference.ts
class Random {
public:
    double operator()() {
        state_ += 0x6d2b79f5U;
        std::uint32_t t = (state_ ^ (state_ >> 15)) * (1U | state_);
        t = (t + (t ^ (t >> 7)) * (61U | t)) ^ t;
        return static_cast<double>(t ^ (t >> 14)) / 4294967296.0;
    }

private:
    std::uint32_t state_ = 2026;
};

using Values = std::vector<double>;

Values values(const lcd::Vector3& v) {
    return {v.x, v.y, v.z};
}
template <typename T> Values values(const lcd::Sides<T>& v) {
    return {static_cast<double>(v.left), static_cast<double>(v.right)};
}

Values field(const lcd::TrackSample& p, const std::string& name) {
    if (name == "index")
        return {static_cast<double>(p.index)};
    if (name == "s")
        return {p.s};
    if (name == "t")
        return {p.t};
    if (name == "position")
        return values(p.position);
    if (name == "racingLinePosition")
        return values(p.racingLinePosition);
    if (name == "tangent")
        return values(p.tangent);
    if (name == "normal")
        return values(p.normal);
    if (name == "binormal")
        return values(p.binormal);
    if (name == "heights")
        return {p.heights.begin(), p.heights.end()};
    if (name == "banking")
        return {p.banking};
    if (name == "width")
        return {p.width};
    if (name == "curvature")
        return {p.curvature};
    if (name == "verticalCurvature")
        return {p.verticalCurvature};
    if (name == "slopeSin")
        return {p.slopeSin};
    if (name == "sector")
        return {static_cast<double>(p.sector)};
    if (name == "turn")
        return {static_cast<double>(p.turn)};
    if (name == "kerb")
        return values(p.kerb);
    if (name == "runoff")
        return values(p.runoff);
    if (name == "gravel")
        return values(p.gravel);
    if (name == "wall")
        return values(p.wall);
    if (name == "drsZone")
        return {p.drsZone ? 1.0 : 0.0};
    if (name == "racingLine")
        return {p.racingLine};
    if (name == "racingLineGt3")
        return {p.racingLineGt3};
    if (name == "racingLineRoad")
        return {p.racingLineRoad.value_or(-999.0)};
    if (name == "plannedSpeed")
        return {p.plannedSpeed};
    if (name == "brakingLimit")
        return {p.brakingLimit};
    if (name == "brakingZone")
        return {p.brakingZone};
    if (name == "grip")
        return {p.grip};
    FAIL("no field called " << name);
    return {};
}

template <std::size_t N>
void checkFields(const std::vector<lcd::TrackSample>& points, const FieldReference (&expected)[N]) {
    for (const FieldReference& reference : expected) {
        const std::string name = reference.name;
        CAPTURE(name);
        Fnv hash;
        for (const lcd::TrackSample& p : points)
            for (const double v : field(p, name))
                hash.add(v);
        CHECK(hash.hash == reference.hash);
    }
}

/// The same lookups in the same order as `reference` in tools/track-reference.ts
template <std::size_t N>
void checkTrack(const std::filesystem::path& file, const TrackReference& expected,
                const FieldReference (&samples)[N], const FieldReference (&between)[N],
                const FieldReference (&projected)[N]) {
    const lcd::Track track(lcd::loadTrack(file));
    const double length = track.length();
    Random random;

    REQUIRE(track.samples().size() == expected.samples);
    checkFields(track.samples(), samples);
    Fnv places;
    for (const lcd::TrackSample& p : track.samples()) {
        places.add(track.placeName(p));
        places.add(track.zone(p));
    }
    CHECK(places.hash == expected.places);

    std::vector<lcd::TrackSample> found;
    Fnv curvatures;
    Fnv heights;
    for (int i = 0; i < 5000; i++) {
        const double s = (random() - 0.5) * 4.0 * length;
        found.push_back(track.sampleAt(s));
        curvatures.add(track.curvatureAt(s));
        heights.add(lcd::roadHeight(found.back(), (random() - 0.5) * 40.0));
    }
    checkFields(found, between);
    CHECK(curvatures.hash == expected.curvatures);
    CHECK(heights.hash == expected.heights);

    found.clear();
    Fnv located[4];
    Fnv projections[3];
    for (int i = 0; i < 6000; i++) {
        const lcd::TrackSample p = track.sampleAt(random() * length);
        const double spread = i % 3 == 0 ? 14.0 : i % 3 == 1 ? 120.0 : 3000.0;
        const double x = p.position.x + (random() - 0.5) * spread;
        const double z = p.position.z + (random() - 0.5) * spread;
        const double guess = random();
        std::optional<double> hint;
        if (i / 3 % 3 == 1)
            hint = p.s + (guess - 0.5) * 40.0;
        else if (i / 3 % 3 == 2)
            hint = guess * length;
        const lcd::Track::Location at = track.locate(x, z, hint);
        located[0].add(static_cast<double>(at.segment));
        located[1].add(at.t);
        located[2].add(at.s);
        located[3].add(at.lateral);
        const lcd::Track::Projection on = track.project(x, z, hint);
        projections[0].add(on.s);
        projections[1].add(on.lateral);
        projections[2].add(on.distanceSquared);
        found.push_back(on.sample);
    }
    checkFields(found, projected);
    for (std::size_t i = 0; i < 4; i++)
        CHECK(located[i].hash == expected.located[i]);
    for (std::size_t i = 0; i < 3; i++)
        CHECK(projections[i].hash == expected.projected[i]);
}

std::string textOf(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

/// The hilly circuit's file with the first `from` replaced
std::string hillyWith(const std::string& from, const std::string& to) {
    std::string text = textOf(kHillyFile);
    const std::size_t at = text.find(from);
    REQUIRE(at != std::string::npos);
    return text.replace(at, from.size(), to);
}

std::string errorFor(const std::string& json) {
    try {
        lcd::parseTrack(json, "broken");
    } catch (const std::runtime_error& error) {
        return error.what();
    }
    return "";
}

} // namespace

TEST_CASE("the Test Pad has the web version's shape, to the last bit") {
    checkTrack(kTestPadFile, kTestPad, kTestPadSamples, kTestPadBetween, kTestPadProjected);
}

TEST_CASE("so does a circuit with hills and banking") {
    checkTrack(kHillyFile, kHilly, kHillySamples, kHillyBetween, kHillyProjected);
}

TEST_CASE("a circuit's file gives its lists too") {
    const lcd::TrackData pad = lcd::loadTrack(kTestPadFile);
    CHECK(pad.id == "test_pad");
    CHECK(pad.name == "Test Pad");
    CHECK(pad.length == 1800.0);
    CHECK(pad.samples.size() == 360);
    CHECK_FALSE(pad.pointToPoint);
    REQUIRE(pad.drsZones.size() == 1);
    CHECK(pad.drsZones[0].end == 0.15);
    REQUIRE(pad.cameras.size() == 6);
    CHECK(pad.cameras[0].forward.x == -0.85544);
    CHECK(pad.cameras[0].maxFov == 46.0);
    REQUIRE(pad.turns.size() == 7);
    CHECK(pad.turns[2].name == "Turn 3 - Chicane Entry");
    CHECK(pad.turns[2].left);
    CHECK_FALSE(pad.turns[3].left);
    REQUIRE(pad.grid.size() == 20);
    CHECK(pad.grid[0].s == 1794.0);
    CHECK(pad.grid[0].lateral == 2.8);
}

TEST_CASE("a place and the point there lead to each other") {
    const lcd::Track track(lcd::loadTrack(kHillyFile));
    for (double s = 3.3; s < track.length(); s += 17.0) {
        const lcd::TrackSample p = track.sampleAt(s);
        // 3 m to the right on the level: `binormal` is tilted, which also turns it a little where the road
        // climbs
        const double level = std::hypot(p.tangent.x, p.tangent.z);
        const lcd::Track::Location at = track.locate(p.position.x - p.tangent.z / level * 3.0,
                                                     p.position.z + p.tangent.x / level * 3.0, s);
        CAPTURE(s);
        CHECK(std::abs(at.s - s) < 0.05);
        CHECK(at.lateral == doctest::Approx(3.0).epsilon(0.001));
    }
}

TEST_CASE("places that aren't numbers count as the start line") {
    const lcd::Track track(lcd::loadTrack(kTestPadFile));
    const double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK(track.sampleAt(nan).s == 0.0);
    CHECK(track.curvatureAt(std::numeric_limits<double>::infinity()) == track.curvatureAt(0.0));
    CHECK(std::isfinite(track.locate(nan, 0.0).s));
    CHECK(track.locate(10.0, 0.0, nan).s == track.locate(10.0, 0.0).s);
}

TEST_CASE("wrong DRS zones are corrected, on the lap they were measured on") {
    const auto zoneOf = [](const char* id, double length, const char* zone) {
        lcd::TrackData track;
        track.id = id;
        track.length = length;
        track.drsZones = {{zone, 0.9, 0.95, 0.04}};
        lcd::correctDrsZones(track);
        return track.drsZones[0];
    };
    const auto same = [](const lcd::DrsZone& zone, const double (&expected)[2]) {
        return zone.start == expected[0] && zone.end == expected[1];
    };
    CHECK(same(zoneOf("spielberg", 4314.25, "ZONE_2"), kSpielbergZone));
    CHECK(same(zoneOf("norisring", 2157.33, "ZONE_0"), kNorisringZone));
    CHECK(same(zoneOf("norisring", 2300.0, "ZONE_0"), kOtherNorisringZone));
    CHECK(same(zoneOf("test_pad", 2157.33, "ZONE_0"), kOtherNorisringZone));
}

TEST_CASE("a broken circuit's file says what is wrong") {
    CHECK(errorFor(textOf(kHillyFile)).empty());
    CHECK(errorFor("").find("Not a circuit we can read") == 0);
    CHECK(errorFor("{}").find("metadata") != std::string::npos);
    CHECK(errorFor(hillyWith("\"lengthMeters\":", "\"lengthMeters\":1e300,\"x\":")).find("200 km") !=
          std::string::npos);
    CHECK(errorFor(hillyWith("\"lengthMeters\":", "\"lengthMeters\":100,\"x\":")).find("250 m") !=
          std::string::npos);
    CHECK(errorFor(hillyWith("\"s\":0,", "\"s\":9000,")).find("order") != std::string::npos);
    CHECK(errorFor(hillyWith("\"p\":[", "\"p\":[\"a\",")).find("number") != std::string::npos);
    CHECK(errorFor(hillyWith("\"w\":", "\"w\":0,\"x\":")).find("width") != std::string::npos);
    CHECK_THROWS_WITH(lcd::loadTrack("/nowhere/track_data.json"), "Can't open /nowhere/track_data.json");

    const std::string whole = textOf(kTestPadFile);
    for (std::size_t size = 0; size < whole.size(); size += 4999)
        CHECK_FALSE(errorFor(whole.substr(0, size)).empty());
}

TEST_CASE("a free-roam map's closed streets are read") {
    const std::string head = R"({"metadata":{"name":"Hilly test track",)";
    const auto streets = [&](const std::string& closed) {
        return lcd::parseTrack(hillyWith(head, R"({"streets":)" + closed + "," + head.substr(1)), "hilly").closedStreets;
    };
    CHECK(lcd::parseTrack(textOf(kTestPadFile), "pad").closedStreets.empty());
    const std::vector<lcd::ClosedStreet> made =
        streets(R"({"version":1,"closed":[[-785.5,3.9,188.6,-1,0,6.8],[1,2,3],[1,2,3,"a",5,6],[4,5,6,0,1,13.6]]})");
    REQUIRE(made.size() == 2);
    CHECK(made[0].middle.x == -785.5);
    CHECK(made[0].middle.y == 3.9);
    CHECK(made[0].middle.z == 188.6);
    CHECK(made[0].outX == -1.0);
    CHECK(made[0].outZ == 0.0);
    CHECK(made[0].width == 6.8);
    CHECK(made[1].outZ == 1.0);
    CHECK(streets("{}").empty());
    CHECK(streets("[]").empty());
}

// `metadata.mesh.scanRunoff`: only a true says the bands lie on the mod's own heights; absent, false or not a boolean,
// the fitting moves them, as the web reads it (`mesh?.scanRunoff === true`)
TEST_CASE("a circuit's file says whether its bands are fitted") {
    const std::string head = R"({"metadata":{"name":"Hilly test track",)";
    const auto mesh = [&](const std::string& inner) {
        return lcd::parseTrack(hillyWith(R"({"metadata":{"name":"Hilly test track",)",
                                         head + R"("mesh":{"url":"x.glb","conformSurfaces":true)" + inner + "},"),
                               "hilly")
            .mesh;
    };
    REQUIRE(mesh("").has_value());
    CHECK(mesh("")->conformSurfaces);
    CHECK_FALSE(mesh("")->scanRunoff);
    CHECK(mesh(R"(,"scanRunoff":true)")->scanRunoff);
    CHECK_FALSE(mesh(R"(,"scanRunoff":false)")->scanRunoff);
    CHECK_FALSE(mesh(R"(,"scanRunoff":1)")->scanRunoff);
    CHECK_FALSE(mesh(R"(,"scanRunoff":"yes")")->scanRunoff);
    // `ownGround` alike, and neither says the other
    CHECK_FALSE(mesh(R"(,"scanRunoff":true)")->ownGround);
    CHECK(mesh(R"(,"ownGround":true)")->ownGround);
    CHECK_FALSE(mesh(R"(,"ownGround":true)")->scanRunoff);
    CHECK_FALSE(mesh(R"(,"ownGround":1)")->ownGround);
}
