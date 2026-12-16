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
std::unique_ptr<lcd::ForceFeedback> open(std::uint32_t id) {
#ifdef LCD_LEAK_CHECK
    const __lsan::ScopedDisabler sdlsOwnLeak;
#endif
    return std::make_unique<lcd::ForceFeedback>(id, lcd::ForceLimits{0.3, 10.0});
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
