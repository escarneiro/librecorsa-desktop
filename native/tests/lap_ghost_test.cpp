// The ghost of a lap against the web version's (tests/lap_ghost_reference.inc, from
// tools/lap-ghost-reference.ts): where it is at every moment, a lap of another version of its circuit moved
// onto this one, and its fading

#include "content/track_file.hpp"
#include "core/jsmath.hpp"
#include "fingerprint.hpp"
#include "sim/lap_ghost.hpp"
#include "sim/track.hpp"

#include <doctest/doctest.h>

#include <array>
#include <cmath>
#include <filesystem>
#include <functional>
#include <string_view>
#include <vector>

namespace {

#include "lap_ghost_reference.inc"

using namespace lcd;
const std::filesystem::path kRepository = LCD_REPOSITORY;

const std::array<Track, 2>& circuits() {
    static const std::array<Track, 2> made{
        Track(loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json")),
        Track(loadTrack(kRepository / "native/tests/hilly_track.json"))};
    return made;
}

struct Made {
    bool chance(double share) { return in.within(0.0, 1.0) < share; }
    double pick(double n) { return std::floor(in.within(0.0, n)); }
    LapRecording lap(const Track& track);
    Inputs in;
};

LapRecording Made::lap(const Track& track) {
    const double n = chance(0.05) ? pick(4.0) : chance(0.1) ? 30.0 + pick(30.0) : 100.0 + pick(500.0);
    const double length = track.length();
    const bool own = chance(0.3);
    const double small = chance(0.3) ? 0.01 : 1.0;
    GroundTransform move;
    move.turn = own ? 0.0 : in.within(-3.0, 3.0) * small;
    move.scale = own ? 1.0 : 1.0 + in.within(-0.3, 0.3) * small;
    move.from.x = in.within(-50.0, 50.0);
    move.from.z = in.within(-50.0, 50.0);
    move.to.x = move.from.x + (own ? 0.0 : in.within(-300.0, 300.0) * small * small);
    move.to.z = move.from.z + (own ? 0.0 : in.within(-300.0, 300.0) * small * small);
    const double seconds = in.within(20.0, 60.0);
    const double wander = in.within(0.0, chance(0.2) ? 40.0 : 5.0);
    const double late = chance(0.5) ? 0.05 : 0.0;
    const double first = chance(0.1) ? in.within(0.2, 3.0) : 0.02;
    LapRecording out;
    out.time = seconds * 1000.0;
    out.sampleHz = js::max(1.0, n / seconds);
    for (double i = 0.0; i < n; i++) {
        const double t = first + (seconds - first) * i / js::max(1.0, n - 1.0);
        const double seen = t + in.within(0.0, late);
        const double s = js::min(length, seen / seconds * length);
        const TrackSample at = track.sampleAt(s);
        const double aside = wander * js::sin(i / 9.0);
        const FitPoint p =
            move({at.position.x + at.binormal.x * aside, at.position.z + at.binormal.z * aside});
        const double speed = chance(0.02) ? in.within(0.0, 400.0) : length / seconds * 3.6 * move.scale;
        out.data.insert(out.data.end(), {t, s * move.scale, p.x, at.position.y, p.z});
        for (int k = 0; k < 4; k++)
            out.data.push_back(in.within(-1.0, 1.0));
        out.data.push_back(speed);
        out.data.push_back(in.within(0.0, 1.0));
        out.data.push_back(in.within(0.0, 1.0));
        out.data.push_back(in.within(-1.0, 1.0));
        out.data.push_back(pick(8.0));
    }
    if (n > 9.0 && chance(0.2))
        for (std::size_t k = kLapQx; k <= kLapQw; k++)
            out.data[kLapStride * 8 + k] = out.data[kLapStride * 7 + k];
    if (n > 9.0 && chance(0.2))
        for (std::size_t k = kLapQx; k <= kLapQw; k++)
            out.data[kLapStride * 5 + k] = 0.0;
    const double version = pick(3.0);
    if (version == 1.0)
        out.geometry = trackGeometryKey(track);
    if (version == 2.0)
        out.geometry = "0123abcd";
    if (chance(0.5))
        out.trackLength = length * move.scale;
    return out;
}

const Reference& referenceOf(std::string_view name) {
    for (const Reference& r : kReferences)
        if (name == r.name)
            return r;
    throw std::runtime_error("no such reference");
}

} // namespace

TEST_CASE("ghost: a lap of another version of the circuit is moved onto it as in the web version") {
    Made made;
    Fingerprint print;
    int moved = 0;
    int offRoad = 0;
    for (std::size_t i = 0; i < kReferenceCount; i++) {
        const Track& track = circuits()[i % 2];
        const LapRecording lap = made.lap(track);
        const double off = offRoadShare(lap, track);
        const AlignedLap out = alignedTo(lap, track);
        print.add(out.moved ? 1.0 : 0.0);
        print.add(out.lap.trackLength.value_or(-1.0));
        for (const char c : out.lap.geometry)
            print.add(static_cast<unsigned char>(c));
        print.add(off);
        for (const double v : out.lap.data)
            print.add(v);
        moved += out.moved ? 1 : 0;
        offRoad += off > 0.0 ? 1 : 0;
    }
    CHECK(print.matches(referenceOf("moved")));
    CHECK(moved > 40);
    CHECK(offRoad > 40);
}

TEST_CASE("ghost: it is where the web version's is at every moment") {
    Made made;
    Fingerprint print;
    int before = 0;
    for (std::size_t i = 0; i < kReferenceCount; i++) {
        const GhostPlayer player(made.lap(circuits()[i % 2]));
        for (const double v : steadied(player.lap()))
            print.add(v);
        for (int k = 0; k < 40; k++) {
            const std::optional<GhostPlayer::Moment> at =
                player.at(k == 0 ? std::nan("") : made.in.around(-1.0, 70.0));
            if (!at) {
                print.add(-1e9);
                before += k > 0 ? 1 : 0;
                continue;
            }
            for (const double v : {at->time, at->s, at->position.x, at->position.y, at->position.z,
                                   at->orientation.x, at->orientation.y, at->orientation.z, at->orientation.w,
                                   at->kmh, at->throttle, at->brake, at->steering, at->gear})
                print.add(v);
        }
    }
    CHECK(print.matches(referenceOf("played")));
    CHECK(before > 5);
}

TEST_CASE("ghost: the fit and the fading are the web version's") {
    Made made;
    Fingerprint print;
    for (int i = 0; i < kReferenceCount; i++) {
        const auto n = static_cast<std::size_t>(1.0 + made.pick(9.0));
        const auto points = [&] {
            std::vector<FitPoint> out(n);
            for (FitPoint& p : out) {
                p.x = made.in.around(-500.0, 500.0);
                p.z = made.in.around(-500.0, 500.0);
            }
            return out;
        };
        const std::vector<FitPoint> a = points();
        const std::vector<FitPoint> b = points();
        const GroundTransform fit = fitGround(a, b);
        FitPoint p;
        p.x = made.in.within(-500.0, 500.0);
        p.z = made.in.within(-500.0, 500.0);
        p = fit(p);
        for (const double v : {fit.turn, fit.scale, fit.from.x, fit.from.z, fit.to.x, fit.to.z, p.x, p.z})
            print.add(v);
    }
    CHECK(print.matches(referenceOf("fitted")));
    Inputs in;
    Fingerprint fade;
    for (int i = 0; i < kReferenceCount; i++)
        fade.add(ghostFade(in.around(-2.0, 20.0)));
    CHECK(fade.matches(referenceOf("fade")));
    CHECK(ghostFade(4.0) == 0.0);
    CHECK(ghostFade(12.0) == 1.0);
}
