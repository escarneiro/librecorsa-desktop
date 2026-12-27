// The frame rate's cap: the frames drawn are the web version's (tools/frame-pacer-reference.ts), and coming
// round at frameTicks' rate meets the cap evenly
#include "fingerprint.hpp"

#include "core/frame_pacer.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <functional>
#include <string>
#include <vector>

namespace {

#include "frame_pacer_reference.inc"

using namespace lcd;

const std::vector<double> kCaps{0.0, 30.0, 60.0, 90.0, 120.0};
const std::vector<double> kRates{30.0, 59.94, 60.0, 75.0, 90.0, 120.0, 144.0, 165.0, 240.0};

/// The tool's made-up runs, drawn in its order
struct Runs {
    Inputs in;
    std::vector<FramePacer> capped{kCaps.begin(), kCaps.end()};

    bool chance(double share) { return in.within(0.0, 1.0) < share; }
    double pick(const std::vector<double>& list) {
        return list[static_cast<std::size_t>(in.within(0.0, static_cast<double>(list.size())))];
    }

    std::vector<double> run() {
        const auto cap = [this] { return chance(0.1) ? in.around(-10.0, 200.0) : pick(kCaps); };
        FramePacer pacer(cap());
        const double intervalMs = 1000.0 / pick(kRates);
        const double jitterMs = in.within(0.0, 2.5);
        std::vector<double> out;
        double nowMs = in.within(0.0, 1e6);
        for (int k = 0; k < 300; k++) {
            nowMs += intervalMs;
            if (chance(0.02))
                nowMs += intervalMs;
            if (chance(0.005))
                nowMs += in.within(-50.0, 500.0);
            if (chance(0.01))
                pacer.setCap(cap());
            out.push_back(pacer.shouldDraw(nowMs + in.within(-jitterMs, jitterMs)) ? 1.0 : 0.0);
            out.push_back(pacer.cap());
        }
        return out;
    }
    std::vector<double> odd(int i) {
        const double t = in.at(static_cast<std::uint32_t>(i));
        std::vector<double> out;
        for (FramePacer& p : capped)
            out.push_back(p.shouldDraw(t) ? 1.0 : 0.0);
        return out;
    }
};

} // namespace

TEST_CASE("the frame rate's cap draws the web's frames") {
    int functions = 0;
    for (const Reference& reference : kReferences) {
        INFO(reference.name);
        Runs runs;
        Fingerprint print;
        for (int i = 0; i < kReferenceCount; i++)
            for (const double y : std::string(reference.name) == "frameRuns" ? runs.run() : runs.odd(i))
                print.add(y);
        CHECK(print.matches(reference));
        functions++;
    }
    CHECK(functions == 2);
}

TEST_CASE("a cap below the screen's rate is met evenly") {
    for (const double rate : kRates)
        for (const double cap : kCaps) {
            CAPTURE(rate);
            CAPTURE(cap);
            const double ticks = frameTicks(rate * 1.03, cap);
            CHECK(ticks >= std::min(rate * 1.03, 120.0));
            CHECK(ticks < rate * 1.03 + std::max(cap, 1.0));
            // No cap below it: the screen's own rate
            if (cap == 0.0 || cap >= rate * 1.03)
                CHECK(ticks == rate * 1.03);
            // Timers wait in whole milliseconds, up
            FramePacer pacer(cap);
            std::vector<double> drawn;
            for (int k = 0; k < 2000; k++)
                if (const double now = std::ceil(1000.0 * k / ticks); pacer.shouldDraw(now))
                    drawn.push_back(now);
            const double expected = cap > 0.0 && cap < rate * 1.03 ? cap : ticks;
            const double span = drawn.back() - drawn.front();
            CHECK(static_cast<double>(drawn.size() - 1) * 1000.0 / span ==
                  doctest::Approx(expected).epsilon(0.005));
            for (std::size_t i = 1; i < drawn.size(); i++)
                CHECK(std::abs(drawn[i] - drawn[i - 1] - 1000.0 / expected) <= 1.0);
        }
}
