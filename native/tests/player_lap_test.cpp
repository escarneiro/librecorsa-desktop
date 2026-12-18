#include "content/car_file.hpp"
#include "content/track_file.hpp"
#include "input/driving.hpp"
#include "sim/drive_state.hpp"
#include "sim/driven_car.hpp"

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <limits>

namespace {

const std::filesystem::path kRepository = LCD_REPOSITORY;
constexpr double kFrame = 1.0 / 60.0;
// The scripted wheel driver's hands: how far the rim turns for each radian to the road ahead, and against
// the car's turning (rad/s)
constexpr double kRimGain = 1.5;
constexpr double kRimDamping = 0.2;

/// What a player sees of the road ahead: which way to it, how fast the car goes and may go
struct Seen {
    /// rad, positive to the right
    double angle = 0.0;
    double speed = 0.0;
    double safe = 0.0;
};

/// Looks at the centreline a little ahead, and at the bends coming, braking at `braking` m/s² for them
Seen look(const lcd::Track& track, const lcd::DriveState& car, double grip, double braking) {
    const double s = car.place.s;
    const double speed = car.place.forwards;
    const double length = track.length();
    const lcd::TrackSample ahead = track.sampleAt(std::fmod(s + std::max(8.0, speed * 0.6), length));
    const lcd::Vector3 forward = lcd::rotated({0.0, 0.0, 1.0}, car.pose.orientation);
    const lcd::Vector3 right = lcd::rotated({-1.0, 0.0, 0.0}, car.pose.orientation);
    const lcd::Vector3 to = ahead.position - car.pose.position;
    Seen out;
    out.angle = std::atan2(to.x * right.x + to.z * right.z, to.x * forward.x + to.z * forward.z);
    out.speed = speed;
    out.safe = std::numeric_limits<double>::infinity();
    for (double d = 0.0; d <= 200.0; d += 5.0) {
        const double bend = std::max(std::abs(track.sampleAt(std::fmod(s + d, length)).curvature), 1e-4);
        const double corner = std::sqrt(grip * 9.81 / bend);
        out.safe = std::min(out.safe, std::sqrt(corner * corner + 2.0 * braking * d));
    }
    return out;
}

struct Lap {
    double time = 0.0;
    double seconds = 0.0;
    int offTrack = 0;
};

/// Drives the Bonneville round the Test Pad with what a player has, through `DrivingControls`, until it has
/// a timed lap or `most` seconds have gone by
template <typename Player> std::optional<Lap> lap(Player&& player, double most) {
    static const lcd::CarData bonneville =
        lcd::carOfModel(kRepository / "test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/bonneville-58.glb")
            .value();
    const lcd::Track track(lcd::loadTrack(kRepository / "test-content/tracks/test_pad/track_data.json"));
    lcd::DrivenCar car(bonneville, track);
    car.toGrid();
    lcd::DrivingControls controls;
    controls.wheelLock = bonneville.wheelLock;
    car.steeringAssist().settings = lcd::assistSettings(controls.pad, controls.keys);
    Lap out;
    for (; out.seconds < most; out.seconds += kFrame) {
        const lcd::DriveState now = lcd::stateOf(car);
        if (now.times.last)
            return Lap{*now.times.last / 1000.0, out.seconds, out.offTrack};
        const Seen seen = look(track, now, 0.55, 4.0);
        const lcd::DrivingControls::Frame frame = player(controls, now, seen);
        car.drive(kFrame, frame.input);
        out.offTrack += car.place().offTrack ? 1 : 0;
        if (std::getenv("LCD_SHOW_LAP") != nullptr && static_cast<int>(out.seconds / kFrame) % 30 == 0)
            std::printf("%6.1f s  s %6.0f  lateral %5.1f  %5.1f km/h  safe %5.1f  steer %5.2f  %s\n", out.seconds,
                        car.place().s, car.place().lateral, seen.speed * 3.6, seen.safe * 3.6, car.steering(),
                        car.place().offTrack ? "off" : "");
    }
    return std::nullopt;
}

} // namespace

TEST_CASE("the Bonneville laps the Test Pad on the keys alone") {
    const auto done = lap(
        [](lcd::DrivingControls& controls, const lcd::DriveState& car, const Seen& seen) {
            lcd::HeldKeys keys;
            // A key steers with a lag, so a player lets go before the car points at the road ahead
            const double ahead = seen.angle - 0.4 * car.place.turning;
            keys.right = ahead > 0.02;
            keys.left = ahead < -0.02;
            keys.throttle = seen.speed < seen.safe - 1.0;
            keys.brake = seen.speed > seen.safe + 1.0;
            return controls.frame(keys, {}, std::nullopt, car, kFrame);
        },
        400.0);
    REQUIRE(done);
    std::printf("on the keys: a lap of %.1f s, %d frames off the track\n", done->time, done->offTrack);
    // A scripted driver: it could have been tuned otherwise, but not so far as to leave the road much
    CHECK(done->offTrack <= 60);
}

TEST_CASE("the Bonneville laps the Test Pad on a gamepad") {
    const auto done = lap(
        [](lcd::DrivingControls& controls, const lcd::DriveState& car, const Seen& seen) {
            lcd::PadReading pad;
            pad.stickX = std::clamp(seen.angle * 3.0, -1.0, 1.0);
            // Up is the throttle
            pad.rightY = std::clamp((seen.speed - seen.safe) / 4.0, -1.0, 1.0);
            return controls.frame({}, {}, pad, car, kFrame);
        },
        400.0);
    REQUIRE(done);
    std::printf("on a gamepad: a lap of %.1f s, %d frames off the track\n", done->time, done->offTrack);
    // A scripted driver: it could have been tuned otherwise, but not so far as to leave the road much
    CHECK(done->offTrack <= 60);
}

TEST_CASE("the Bonneville laps the Test Pad on a G29") {
    const auto done = lap(
        [](lcd::DrivingControls& controls, const lcd::DriveState& car, const Seen& seen) {
            lcd::WheelReading wheel;
            // The rim turned towards the road ahead, a 900 degree base on a 900 degree car
            wheel.steer = std::clamp(seen.angle * kRimGain - kRimDamping * car.place.turning, -1.0, 1.0);
            // The pedals rest at 1 and are fully down at -1
            const double gap = (seen.safe - seen.speed) / 4.0;
            wheel.throttle = 1.0 - 2.0 * std::clamp(gap, 0.0, 1.0);
            wheel.brake = 1.0 - 2.0 * std::clamp(-gap, 0.0, 1.0);
            wheel.clutch = 1.0;
            return controls.frame({}, {}, std::nullopt, wheel, car, kFrame);
        },
        400.0);
    REQUIRE(done);
    std::printf("on a G29: a lap of %.1f s, %d frames off the track\n", done->time, done->offTrack);
    // A scripted driver: it could have been tuned otherwise, but not so far as to leave the road much
    CHECK(done->offTrack <= 60);
}
