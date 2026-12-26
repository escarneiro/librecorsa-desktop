#include "render/rain_look.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

/// The clock never runs longer (s): single precision gets coarse. It starts again unseen after a minute
/// without rain.
constexpr double kLongestRain = 4.0 * 3600.0;
constexpr double kUnseen = 60.0;
/// A camera that is faster has been put elsewhere (m/s)
constexpr double kFastest = 110.0;
/// The sky's colour on the drops (0xb8c2cc), linear
constexpr std::array<double, 3> kGrey{0.47932018, 0.53948210, 0.60382734};
constexpr std::array<double, 3> kSunny{1.0, 0.95, 0.85};

// The cones: their lamps' distance from the beam's middle (m), half their angle, how high they are against
// their width, and their length (m)
constexpr double kToLamp = 0.62;
constexpr double kHalfAngle = 0.2;
constexpr double kFlat = 0.4;
constexpr double kLongestCone = 24.0;
constexpr double kConeGain = 0.012;
/// The road is this far under a beam's start (m)
constexpr double kOverRoad = 0.75;

std::array<float, 4> four(double x, double y, double z, double w) {
    return {static_cast<float>(x), static_cast<float>(y), static_cast<float>(z), static_cast<float>(w)};
}
std::array<float, 4> four(const Vector3& v, double w) {
    return four(v.x, v.y, v.z, w);
}

} // namespace

double RainScene::falls() const {
    return js::max(clamp(rain, 0.0, 1.0), clamp(spray, 0.0, 1.0) * 0.65);
}

std::uint32_t streaksIn(double rain, double most) {
    const double r = clamp(rain, 0.0, 1.0);
    if (r <= 0.001)
        return 0;
    return static_cast<std::uint32_t>(
        std::min(static_cast<double>(kMostStreaks), js::round(most * js::pow(r, 0.8))));
}

double sunOnRain(const SkyMoment& moment) {
    return clamp(moment.elevation / 10.0, 0.0, 1.0) * (1.0 - moment.cloud) * (1.0 - 0.7 * moment.rain);
}

RainFrame RainLook::frame(double seconds, const RainScene& scene, const Camera& camera, float aspect,
                          double height) {
    const std::array<double, 3> eye{camera.position[0], camera.position[1], camera.position[2]};
    if (seconds > 0.0) {
        if (eye_) {
            for (std::size_t i = 0; i < 3; i++)
                moved_[i] = (eye[i] - (*eye_)[i]) / seconds;
            if (const double speed = std::hypot(moved_[0], moved_[1], moved_[2]); speed > kFastest)
                for (double& v : moved_)
                    v *= kFastest / speed;
        }
        clock_ += seconds;
    }
    eye_ = eye;
    const double rain = scene.falls();
    const bool falls = rain > 0.001;
    if ((!falls && clock_ > kUnseen) || clock_ > kLongestRain)
        clock_ = 0.0;
    if (falls)
        for (std::size_t i = 0; i < 3; i++)
            velocity_[i] += (moved_[i] - velocity_[i]) * (1.0 - js::exp(-seconds * 8.0));

    const double day = clamp(scene.day, 0.0, 1.0);
    const double sky = 0.06 + 1.3 * day;
    const double sun = 0.8 * clamp(scene.sun, 0.0, 1.0);
    RainFrame out{};
    out.toPicture = camera.viewProjection(aspect);
    out.eye = four(eye[0], eye[1], eye[2], clock_);
    out.velocity =
        four(velocity_[0], velocity_[1], velocity_[2], 2.0 * std::tan(camera.fieldOfView / 2.0) / height);
    out.wind = four(scene.windX, scene.windZ, 0.35 + 0.25 * rain, 1.0 - 0.85 * clamp(day * 1.5, 0.0, 1.0));
    out.around = four(kGrey[0] * sky, kGrey[1] * sky, kGrey[2] * sky, scene.dry ? 1.0 : 0.0);
    out.toSun = scene.toSun;
    out.sun = four(kSunny[0] * sun, kSunny[1] * sun, kSunny[2] * sun, 0.0);
    if (scene.dry) {
        const CabinRoom& room = scene.dry->room;
        out.toCar = scene.dry->toCar;
        out.low = four(room.low, 0.0);
        out.high = four(room.high, 0.0);
        out.glass = four(room.glass, room.glassAt);
    }
    for (std::size_t i = 0; i < std::min(scene.beams.size(), kMostRainBeams); i++) {
        const RoadBeam& beam = scene.beams[i];
        out.beamAt[i] = four(beam.at, beam.range);
        out.beamAim[i] = four(beam.aim, clamp(beam.strength / 50.0, 0.0, 16.0));
    }
    return out;
}

std::vector<BeamCone> beamCones(std::span<const RoadBeam> beams, double rain, double day, std::size_t cars) {
    std::vector<BeamCone> out;
    const double shows = smoothStep(rain, 0.12, 0.7) * (1.0 - clamp(day * 2.5, 0.0, 1.0));
    if (shows < 0.01)
        return out;
    for (const RoadBeam& beam : beams.first(std::min(cars, beams.size()))) {
        if (!(beam.strength > 0.0))
            continue;
        const double way = std::min(kLongestCone, beam.range * 0.6);
        const double wide = way * std::tan(kHalfAngle);
        // Level across the car
        Vector3 side{beam.aim.z, 0.0, -beam.aim.x};
        if (dot(side, side) < 1e-6)
            side = {1.0, 0.0, 0.0};
        side = normalized(side);
        const Vector3 up = normalized(cross(beam.aim, side));
        for (const double lamp : {-1.0, 1.0}) {
            const Vector3 at = beam.at + side * (lamp * kToLamp);
            BeamCone& cone = out.emplace_back();
            const std::array columns{four(side * wide, 0.0), four(up * (wide * kFlat), 0.0),
                                     four(beam.aim * way, 0.0), four(at, 1.0)};
            for (std::size_t c = 0; c < 4; c++)
                std::ranges::copy(columns[c], cone.toWorld.begin() + static_cast<std::ptrdiff_t>(c * 4));
            cone.strength = static_cast<float>(kConeGain * shows * clamp(beam.strength / 300.0, 0.0, 3.0));
            cone.road = static_cast<float>(beam.at.y - kOverRoad);
        }
    }
    return out;
}

} // namespace lcd
