#include "render/windscreen_look.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace lcd {

namespace {

/// Drops are drawn larger than they are, by this
constexpr double kDrawnLarger = 1.9;
constexpr double kLargestDrop = 0.0068;
constexpr double kLargestOnVisor = 0.006;
constexpr double kMostDrawnOut = 2.5;

constexpr double kPerDegree = std::numbers::pi / 180.0;

std::array<float, 4> four(const Vector3& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z), 0.0F};
}

Vector3 vector(const Vec3& v) {
    return {v[0], v[1], v[2]};
}

/// To the right and up the screen, as long as 1
std::array<float, 2> onScreen(const Vector3& way, const Mat4& body, const Camera& camera) {
    const Vector3 inWorld = vector({body[0], body[1], body[2]}) * way.x +
                            vector({body[4], body[5], body[6]}) * way.y +
                            vector({body[8], body[9], body[10]}) * way.z;
    const double x = dot(inWorld, vector(camera.axes.right));
    const double y = dot(inWorld, vector(camera.axes.up));
    const double size = std::hypot(x, y);
    const double by = size == 0.0 ? 1.0 : size;
    return {static_cast<float>(x / by), static_cast<float>(y / by)};
}

/// The windscreen on the screen, as if it were flat to the eye: fitted at its middle
/// @returns whether it is before the camera and not seen edge-on
bool fitToScreen(const Windscreen& glass, GlassWaterLook& look) {
    struct Seen {
        double x = 0.0;
        double y = 0.0;
        double w = 0.0;
    };
    const auto seen = [&](double x, double y) {
        const Vector3 at = glass.origin + glass.across * (glass.left + x * glass.width()) +
                           glass.up * (glass.bottom + y * glass.height());
        const auto row = [&](std::size_t r) {
            const Mat4& m = look.toPicture;
            return m[r] * at.x + m[4 + r] * at.y + m[8 + r] * at.z + m[12 + r];
        };
        const double w = row(3);
        // Vulkan's picture has y downwards
        return Seen{row(0) / w, -row(1) / w, w};
    };
    const Seen middle = seen(0.5, 0.5);
    const Seen beside = seen(0.6, 0.5);
    const Seen above = seen(0.5, 0.6);
    // A tenth of the glass each, and the screen goes from -1 to 1. That would be 5 times: as in the web, half
    // of it, which keeps what a drop shows twice as far from the glass's edges.
    const double a = (beside.x - middle.x) * 2.5;
    const double b = (beside.y - middle.y) * 2.5;
    const double c = (above.x - middle.x) * 2.5;
    const double d = (above.y - middle.y) * 2.5;
    const double det = a * d - b * c;
    if (!(std::abs(det) > 1e-6) || !(middle.w > 0.0))
        return false;
    look.mapToScreen = {static_cast<float>(a), static_cast<float>(b), static_cast<float>(c),
                        static_cast<float>(d)};
    look.screenToMap = {static_cast<float>(d / det), static_cast<float>(-b / det),
                        static_cast<float>(-c / det), static_cast<float>(a / det)};
    return true;
}

/// Half a cabin's width, short of the mirrors outside (m)
constexpr double kDoors = 0.82;
/// Over the windscreen's plane, so that the glass itself, which is bent, doesn't look wet twice (m)
constexpr double kOverGlass = 0.02;

} // namespace

DryCabin dryCabin(const Windscreen& glass, const Matrix& body) {
    const Vector3 at = transformed(glass.origin, body);
    const Vector3 out = normalized(transformed(glass.origin + glass.out, body) - at);
    const Vector3 left = normalized(column(body, 0)) / kDoors;
    const auto plane = [](const Vector3& way, double more) {
        return std::array{static_cast<float>(way.x), static_cast<float>(way.y), static_cast<float>(way.z),
                          static_cast<float>(more)};
    };
    return {plane(out, -dot(out, at) - kOverGlass), plane(left, -dot(left, column(body, 3)))};
}

float largestDrawn(WindscreenWater::On on) {
    return static_cast<float>(on == WindscreenWater::On::Visor ? kLargestOnVisor
                                                               : kLargestDrop * kDrawnLarger);
}

std::vector<DrawnDrop> drawnDrops(const WindscreenWater& water) {
    const bool visor = water.on() == WindscreenWater::On::Visor;
    const double ahead = water.ahead();
    const double larger = visor ? 1.0 : kDrawnLarger;
    const double most = visor ? kLargestOnVisor : kLargestDrop * kDrawnLarger;
    std::vector<DrawnDrop> out;
    out.reserve(water.drops().size());
    for (const GlassDrop& drop : water.drops()) {
        const double vx = drop.alongX;
        const double vy = drop.alongY;
        const double speed = std::sqrt(vx * vx + vy * vy);
        const double drawnOut = speed > 1e-4 ? std::min(kMostDrawnOut, speed * 5.0) / speed : 0.0;
        out.push_back({{static_cast<float>(drop.x + vx * ahead), static_cast<float>(drop.y + vy * ahead),
                        static_cast<float>(std::min(drop.radius * larger, most)), drop.pin},
                       {static_cast<float>(vx * drawnOut), static_cast<float>(vy * drawnOut)}});
    }
    return out;
}

GlassWaterLook glassWaterLook(const WindscreenWater& water, const Windscreen* glass, bool ownWipers,
                              const Mat4& body, const Camera& camera, float aspect,
                              const std::array<float, 2>& pixels, double light, GlassWaterDetail detail) {
    GlassWaterLook out{};
    const double sky = 0.05 + 0.3 * std::clamp(light, 0.0, 1.0);
    out.sky = {static_cast<float>(0.55 * sky), static_cast<float>(0.6 * sky), static_cast<float>(0.68 * sky),
               0.0F};
    out.extent = {static_cast<float>(water.width()), static_cast<float>(water.height()), pixels[0],
                  pixels[1]};
    out.mapToScreen = out.screenToMap = out.directions = {1.0F, 0.0F, 0.0F, 1.0F};
    if (glass == nullptr || water.on() != WindscreenWater::On::Windscreen)
        return out;
    out.toPicture = multiply(camera.viewProjection(aspect), body);
    out.origin = four(glass->origin);
    out.across = four(glass->across);
    out.up = four(glass->up);
    out.out = four(glass->out);
    out.rect = {static_cast<float>(glass->left), static_cast<float>(glass->bottom),
                static_cast<float>(1.0 / glass->width()), static_cast<float>(1.0 / glass->height())};
    const auto pair = [&](const Vector3& first, const Vector3& second) {
        const auto a = onScreen(first, body, camera);
        const auto b = onScreen(second, body, camera);
        return std::array{a[0], a[1], b[0], b[1]};
    };
    out.directions = pair(glass->across, glass->up);
    out.sideDirections = pair({0.0, 0.0, -1.0}, {0.0, 1.0, 0.0});
    out.sky[3] = fitToScreen(*glass, out) ? 1.0F : 0.0F;
    const WindscreenWater::Sides& sides = water.sides();
    out.sides = {static_cast<float>(sides.wet), static_cast<float>(sides.slid),
                 static_cast<float>(sides.stretch), detail == GlassWaterDetail::Low ? 0.0F : 1.0F};
    if (!water.glass())
        return out;
    const std::vector<WiperBlade>& blades = water.glass()->blades;
    const auto now = water.bladesNow();
    const std::size_t count = std::min({blades.size(), now.size(), kMostBlades});
    for (std::size_t i = 0; i < count; i++) {
        const WiperBlade& blade = blades[i];
        out.bladeAt[i] = {static_cast<float>(blade.pivot[0] * water.width()),
                          static_cast<float>(blade.pivot[1] * water.height()),
                          static_cast<float>(now[i].degrees * kPerDegree),
                          static_cast<float>(now[i].strokeFrom * kPerDegree)};
        out.bladeShape[i] = {static_cast<float>(blade.inner * water.height()),
                             static_cast<float>(blade.outer * water.height()),
                             static_cast<float>(blade.beside * water.height()),
                             static_cast<float>(now[i].pace)};
    }
    out.blades = {static_cast<float>(count), ownWipers ? 0.0F : 1.0F, 0.0F, 0.0F};
    return out;
}

} // namespace lcd
