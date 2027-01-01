#include "input/devices.hpp"
#include "input/direction_test.hpp"
#include "input/force_feedback.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>
#include <optional>

#ifdef __linux__
#include "fake_wheel.hpp"
#endif
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#include <sanitizer/lsan_interface.h>
#define LCD_LEAK_CHECK
#endif
#endif

using namespace std::chrono_literals;

TEST_CASE("no force gets past the limits") {
    lcd::ForceLimiter limiter({0.3, 10.0});
    CHECK(limiter.step(1.0, 0.0, 0.01) == doctest::Approx(0.1));
    CHECK(limiter.step(1.0, 0.0, 0.01) == doctest::Approx(0.2));
    CHECK(limiter.step(1.0, 0.0, 5.0) == 0.3);
    CHECK(limiter.step(-9.0, 0.0, 0.01) == doctest::Approx(0.2));
    CHECK(limiter.step(-9.0, 0.0, 5.0) == -0.3);
}

TEST_CASE("the force fades out when it is nonsense or nobody asks for it any more") {
    lcd::ForceLimiter limiter({0.3, 10.0});
    limiter.step(0.3, 0.0, 1.0);
    CHECK(limiter.step(0.3, 0.2, 0.01) == doctest::Approx(0.2));
    CHECK(limiter.step(0.3, 0.2, 1.0) == 0.0);
    limiter.step(0.3, 0.0, 1.0);
    CHECK(limiter.step(std::numeric_limits<double>::quiet_NaN(), 0.0, 1.0) == 0.0);
    limiter.step(0.3, 0.0, 1.0);
    CHECK(limiter.step(std::numeric_limits<double>::infinity(), 0.0, 1.0) == 0.0);
}

TEST_CASE("the direction test pulls right, then left, and starts and ends with nothing") {
    CHECK(lcd::directionTestForce(-0.1) == 0.0);
    CHECK(lcd::directionTestForce(0.0) == 0.0);
    CHECK(lcd::directionTestForce(0.5) == lcd::kTestForce);
    CHECK(lcd::directionTestForce(1.15) == 0.0);
    CHECK(lcd::directionTestForce(1.8) == -lcd::kTestForce);
    CHECK(lcd::directionTestForce(lcd::kDirectionTestSeconds) == 0.0);
}

TEST_CASE("a driven car's vibrations") {
    lcd::ForceBuzz buzz;
    // None asked for, none given
    for (double t = 0.0; t < 1.0; t += 0.002)
        CHECK(buzz.at(t, {}) == 0.0);
    double most = 0.0;
    double least = 0.0;
    double biggestJump = 0.0;
    double before = 0.0;
    for (double t = 1.0; t < 2.0; t += 0.002) {
        // The kerb's rate changes halfway: its buzz goes on from where it was
        const double now = buzz.at(t, {.kerb = 1.0, .kerbHz = t < 1.5 ? 20.0 : 60.0});
        most = std::max(most, now);
        least = std::min(least, now);
        biggestJump = std::max(biggestJump, std::abs(now - before));
        before = now;
    }
    CHECK(most == doctest::Approx(lcd::ForceBuzz::kKerbAmplitude).epsilon(0.02));
    CHECK(least == doctest::Approx(-lcd::ForceBuzz::kKerbAmplitude).epsilon(0.02));
    // At 60 Hz the buzz moves about 0.225 in 2 ms at most
    CHECK(biggestJump < 0.25);
    // The ABS pulses: all on, then all off the other way
    lcd::ForceBuzz abs;
    for (double t = 0.001; t < 0.5; t += 0.002)
        CHECK(std::abs(abs.at(t, {.abs = 1.0})) == doctest::Approx(lcd::ForceBuzz::kAbsAmplitude));
    // Grass rumbles within its share, with some noise
    lcd::ForceBuzz grass;
    for (double t = 0.0; t < 2.0; t += 0.002)
        CHECK(std::abs(grass.at(t, {.rough = 1.0})) <= lcd::ForceBuzz::kRoughAmplitude);
}

TEST_CASE("a driven car's vibrations are the web version's waves") {
    // Worked out apart from this code, from the web version's playback (wheel-ffb.ts, hidEmit)
    const auto exactly = [](double value) { return doctest::Approx(value).epsilon(1e-12); };
    lcd::ForceBuzz one;
    // The ABS's square wave is nothing where its sine is
    CHECK(one.at(0.0, {.abs = 1.0}) == 0.0);
    CHECK(one.at(0.013, {.abs = 0.7}) == exactly(0.06999999999999999));
    CHECK(one.at(0.031, {.abs = 0.7}) == exactly(-0.06999999999999999));
    CHECK(one.at(0.0123, {.slide = 0.5}) == exactly(0.03479495972812908));
    CHECK(one.at(0.0071, {.shift = 0.9}) == exactly(0.04035448944810291));
    CHECK(one.at(0.0123, {.abs = 0.7, .slide = 0.5, .shift = 0.9}) == exactly(0.015050658704673828));

    // The grass's noise follows its own random numbers, and starts again from nothing after a rest
    lcd::ForceBuzz grass;
    CHECK(grass.at(0.002, {.rough = 1.0}) == exactly(0.02323065174474307));
    CHECK(grass.at(0.004, {.rough = 1.0}) == exactly(0.03948512878806276));
    CHECK(grass.at(0.006, {.rough = 1.0}) == exactly(0.051778129676570736));
    CHECK(grass.at(0.008, {}) == 0.0);
    CHECK(grass.at(0.01, {.rough = 0.5}) == exactly(0.03151093985408255));

    // The kerb's phase: nothing on the first call, then on by the time between calls, but never more than
    // 0.05 s (here a whole turn at 20 Hz) and never back. It is 2.5 times the web's, which a geared wheel
    // swallows
    lcd::ForceBuzz kerb;
    CHECK(kerb.at(1.0, {.kerb = 0.8, .kerbHz = 20.0}) == 0.0);
    CHECK(kerb.at(1.01, {.kerb = 0.8, .kerbHz = 20.0}) == exactly(2.5 * 0.09130142556433474));
    CHECK(kerb.at(1.2, {.kerb = 0.8, .kerbHz = 20.0}) == exactly(2.5 * 0.09130142556433474));
    CHECK(kerb.at(1.1, {.kerb = 0.8, .kerbHz = 20.0}) == exactly(2.5 * 0.09130142556433474));
    CHECK(kerb.at(1.103, {.kerb = 0.8, .kerbHz = 33.0}) == exactly(2.5 * 0.09148601678565302));
}

#ifdef __linux__
namespace {

using Event = FakeWheel::Event;

std::optional<std::uint32_t> find(lcd::InputDevices& devices, const char* name) {
    // Linux takes a moment to make the device and let us open it
    for (int i = 0; i < 300; i++) {
        devices.poll();
        const auto found = std::ranges::find(devices.all(), name, &lcd::InputDevice::name);
        if (found != devices.all().end())
            return found->id;
        std::this_thread::sleep_for(10ms);
    }
    return std::nullopt;
}

/// SDL 3.4.20 never frees the copy of the name it makes in SDL_OpenHapticFromJoystick. Only what is allocated
/// here is kept from the leak check.
std::unique_ptr<lcd::ForceFeedback> open(std::uint32_t id, lcd::ForceLimits limits = {0.3, 10.0}) {
#ifdef LCD_LEAK_CHECK
    const __lsan::ScopedDisabler sdlsOwnLeak;
#endif
    return std::make_unique<lcd::ForceFeedback>(id, limits);
}

void hold(lcd::ForceFeedback& feedback, double force, std::chrono::milliseconds time) {
    for (const auto end = std::chrono::steady_clock::now() + time; std::chrono::steady_clock::now() < end;) {
        feedback.set(force);
        std::this_thread::sleep_for(5ms);
    }
}

int lastLevel(const FakeWheel& wheel) {
    int level = 0;
    for (const Event& e : wheel.events())
        if (e.kind == Event::Force)
            level = e.level;
    return level;
}

} // namespace

TEST_CASE("a wheel is sent limited forces that run out by themselves") {
    FakeWheel wheel("Fake force wheel", 0x1209, 0x0001);
    if (!wheel.made()) {
        MESSAGE("skipped: this computer doesn't let us make a fake wheel (/dev/uinput)");
        return;
    }
    lcd::InputDevices devices;
    const auto id = find(devices, "Fake force wheel");
    REQUIRE(id.has_value());
    constexpr int limit = 9830; // 0.3 of 32767
    {
        const auto opened = open(*id);
        lcd::ForceFeedback& feedback = *opened;
        std::this_thread::sleep_for(50ms);
        CHECK(lastLevel(wheel) == 0);
        hold(feedback, 1.0, 300ms);
        // To the right is negative
        CHECK(lastLevel(wheel) == -limit);
        hold(feedback, -0.1, 300ms);
        CHECK(lastLevel(wheel) == doctest::Approx(3277).epsilon(0.001));
        // Nobody asks any more
        std::this_thread::sleep_for(400ms);
        CHECK(lastLevel(wheel) == 0);
        CHECK_FALSE(feedback.failed());
        hold(feedback, 1.0, 200ms);
        feedback.stop();
        std::this_thread::sleep_for(50ms);
        CHECK(wheel.events().back().kind == Event::Stop);
        const std::size_t count = wheel.events().size();
        feedback.set(1.0);
        std::this_thread::sleep_for(50ms);
        CHECK(wheel.events().size() == count);
        CHECK(feedback.stats().sent > 100);
    }
    std::this_thread::sleep_for(50ms);
    CHECK(wheel.events().back().kind == Event::Erase);

    bool inLimits = true;
    std::optional<Event> played;
    double longestUnrenewed = 0.0;
    for (const Event& e : wheel.events()) {
        if (e.kind == Event::Force)
            inLimits = inLimits && std::abs(e.level) <= limit && e.direction == 0x4000 &&
                       e.milliseconds == lcd::ForceFeedback::kCommandMs;
        if (e.kind == Event::Play) {
            if (played)
                longestUnrenewed = std::max(
                    longestUnrenewed, std::chrono::duration<double, std::milli>(e.at - played->at).count());
            played = e;
        }
    }
    CHECK(inLimits);
    CHECK(longestUnrenewed > 0.0);
    CHECK(longestUnrenewed < lcd::ForceFeedback::kCommandMs);
}

TEST_CASE("a driven car's force reaches the wheel, with its vibrations, until it is released") {
    FakeWheel wheel("Fake driven wheel", 0x1209, 0x0003);
    if (!wheel.made()) {
        MESSAGE("skipped: this computer doesn't let us make a fake wheel (/dev/uinput)");
        return;
    }
    lcd::InputDevices devices;
    const auto id = find(devices, "Fake driven wheel");
    REQUIRE(id.has_value());
    // As for driving: the web's bridge lets the force change by 85 a second
    const auto opened = open(*id, {0.3, 85.0});
    lcd::ForceFeedback& feedback = *opened;
    const auto play = [&](const lcd::FfbShaped& force, std::chrono::milliseconds time) {
        for (const auto end = std::chrono::steady_clock::now() + time; std::chrono::steady_clock::now() < end;) {
            feedback.play(force);
            std::this_thread::sleep_for(2ms);
        }
    };
    lcd::FfbShaped force;
    force.force = 0.2;
    play(force, 200ms);
    CHECK(lastLevel(wheel) == doctest::Approx(-6553).epsilon(0.001));
    // The step's newest sample is what plays
    force.samples[0] = 0.05;
    force.samples[1] = 0.1;
    force.sampleCount = 2;
    play(force, 200ms);
    CHECK(lastLevel(wheel) == doctest::Approx(-3277).epsilon(0.001));
    // The kerb's buzz goes both ways around it
    force.kerb = 1.0;
    const std::size_t from = wheel.events().size();
    play(force, 300ms);
    int most = -32768;
    int least = 32767;
    const std::vector<Event> events = wheel.events();
    for (std::size_t i = from; i < events.size(); i++)
        if (events[i].kind == Event::Force) {
            most = std::max(most, events[i].level);
            least = std::min(least, events[i].level);
        }
    CHECK(least < -3277 - 3000);
    CHECK(most > -3277 + 3000);
    feedback.release();
    std::this_thread::sleep_for(100ms);
    CHECK(lastLevel(wheel) == 0);
}

TEST_CASE("unplugging the wheel ends it") {
    FakeWheel wheel("Fake loose wheel", 0x1209, 0x0002);
    if (!wheel.made())
        return;
    lcd::InputDevices devices;
    const auto id = find(devices, "Fake loose wheel");
    REQUIRE(id.has_value());
    const auto opened = open(*id);
    lcd::ForceFeedback& feedback = *opened;
    hold(feedback, 0.2, 50ms);
    wheel.unplug();
    hold(feedback, 0.2, 100ms);
    CHECK(feedback.failed());
    devices.poll();
    CHECK_THROWS_AS(open(*id), std::runtime_error);
}
#endif
