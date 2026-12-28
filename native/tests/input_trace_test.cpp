// The trace of the pedals and the steering against what the web version's own component draws of the same
// drives (tests/input_trace_reference.inc, from tools/input-trace-reference.ts)
#include "fingerprint.hpp"
#include "hud/frame_rate.hpp"
#include "hud/input_trace.hpp"
#include "hud/shift_beep.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <optional>

using namespace lcd::hud;

namespace {

#include "input_trace_reference.inc"

/// What the driver does next, drawn in the order of the reference tool
class Drive {
public:
    bool chance(double share) { return in.within(0.0, 1.0) < share; }
    double next(double last, double lo, double hi) {
        if (chance(0.5))
            return last;
        if (chance(0.3))
            return lo + std::floor(in.within(0.0, 3.0)) * (hi - lo) / 2.0;
        return in.within(lo - 0.1, hi + 0.1);
    }
    Inputs in;
};

} // namespace

TEST_CASE("the input trace draws what the web version's draws") {
    const Reference& reference = kReferences[0];
    Drive drive;
    Fingerprint print;
    InputTrace trace;
    double now = 0.0;
    double throttle = 0.0;
    double brake = 0.0;
    double steering = 0.0;
    bool quiet = false;
    std::size_t dashed = 0;
    std::size_t clips = 0;
    for (int i = 0; i < kReferenceCount; i++) {
        if (i % 200 == 0) {
            now = drive.in.within(0.0, 1e6);
            throttle = brake = steering = 0.0;
            trace.clear();
        }
        now += drive.chance(0.01) ? drive.in.within(0.0, 7000.0) : drive.in.within(1.0, 40.0);
        if (drive.chance(0.05))
            quiet = !quiet;
        if (!quiet) {
            throttle = drive.next(throttle, 0.0, 1.0);
            brake = drive.next(brake, 0.0, 1.0);
            steering = drive.next(steering, -1.0, 1.0);
        }
        const double cutThrottle = drive.chance(0.02) ? drive.in.within(0.0, 0.05) : 0.0;
        const double cutBrake = drive.chance(0.02) ? drive.in.within(0.0, 0.05) : 0.0;
        std::optional<double> input;
        if (!drive.chance(0.3))
            input = drive.chance(0.9) ? steering : steering + drive.in.within(-0.03, 0.03);
        const bool forceClips = drive.chance(0.1);
        trace.add({throttle, brake, steering, input, throttle - cutThrottle, brake - cutBrake, forceClips},
                  now);
        now += drive.in.within(0.0, 10.0);

        const TraceDrawing drawn = trace.draw(now, 216.0);
        for (const TraceLine& line : drawn.lines) {
            dashed += line.dashed ? 1 : 0;
            constexpr double kInks[] = {0.0, 1.0, 2.0, 3.0};
            print.add(kInks[static_cast<std::size_t>(line.ink)]);
            print.add(line.dashed ? 1.0 : 0.0);
            print.add(line.opacity);
            print.add(static_cast<double>(line.points.size()));
            for (const TracePoint& p : line.points) {
                print.add(p.x);
                print.add(p.y);
            }
        }
        for (const TraceClip& clip : drawn.clips) {
            print.add(clip.x);
            print.add(clip.width);
        }
        clips += drawn.clips.size();
    }
    CHECK(print.matches(reference));
    CHECK(dashed > 1000);
    CHECK(clips > 1000);
}

TEST_CASE("the input trace keeps the newest where more changed than it holds") {
    InputTrace trace;
    CHECK(trace.draw(0.0, 216.0).lines.empty());
    for (int i = 0; i < 2000; i++) {
        InputSample sample;
        sample.throttle = sample.throttleOut = i % 2 == 0 ? 0.0 : 1.0;
        trace.add(sample, i);
    }
    const TraceDrawing drawn = trace.draw(2000.0, 200.0);
    REQUIRE(drawn.lines.size() == 3);
    CHECK(drawn.lines[0].points.size() == 513);
    CHECK(drawn.lines[0].points.back().x == 200.0);
}

TEST_CASE("the shift beep sounds once in a gear, 150 under the limiter") {
    ShiftBeep beep;
    CHECK_FALSE(beep.update(2, 6849.0, 7000.0, true));
    CHECK(beep.update(2, 6850.0, 7000.0, true));
    CHECK_FALSE(beep.update(2, 6900.0, 7000.0, true));
    // A little lift isn't another run up to it; more than 600 under is
    CHECK_FALSE(beep.update(2, 6400.0, 7000.0, true));
    CHECK_FALSE(beep.update(2, 6900.0, 7000.0, true));
    CHECK_FALSE(beep.update(2, 6399.0, 7000.0, true));
    CHECK(beep.update(2, 6900.0, 7000.0, true));
    // So is another gear
    CHECK(beep.update(3, 6900.0, 7000.0, true));
    CHECK_FALSE(beep.update(0, 7000.0, 7000.0, true));
    CHECK_FALSE(beep.update(-1, 7000.0, 7000.0, true));
    // Off it says nothing, and stays ready
    CHECK_FALSE(beep.update(1, 6950.0, 7000.0, false));
    CHECK(beep.update(1, 6950.0, 7000.0, true));
}

TEST_CASE("the frame rate is counted over half a second") {
    FrameRate rate;
    CHECK_FALSE(rate.rate());
    bool said = false;
    for (int i = 0; i <= 50; i++)
        said = rate.add(1000.0 + i * 10.0);
    CHECK(said);
    CHECK(rate.rate() == std::optional(100.0));
    // 7 in 511 ms: 13.7
    for (int i = 1; i <= 7; i++)
        said = rate.add(1500.0 + i * 73.0);
    CHECK(said);
    CHECK(rate.rate() == std::optional(14.0));
    CHECK_FALSE(rate.add(2100.0));
    rate.reset();
    CHECK_FALSE(rate.rate());
    CHECK_FALSE(rate.add(9000.0));
}
