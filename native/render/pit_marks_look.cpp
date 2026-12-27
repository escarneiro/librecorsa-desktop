#include "render/pit_marks_look.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <optional>

namespace lcd {

namespace {

using Colour = std::array<float, 3>;

// Of the guide (m), and how much of the way from one dash to the next is drawn
constexpr double kHalfWidth = 0.3;
constexpr std::size_t kDashSteps = 2;
constexpr double kDashShare = 0.68;
constexpr double kChevronSpacing = 3.0;
constexpr int kChevrons = 4;
constexpr double kChevronArm = 0.95;
constexpr double kChevronSpread = 0.7;
constexpr double kChevronHalfWidth = 0.12;
// Over the ground, and over the lane where there is none
constexpr double kGuideLift = 0.045;
constexpr double kGuideUnseatedLift = 0.06;
constexpr double kGuideLookFrom = 1.5;
constexpr Colour kDash{0.16F, 0.56F, 1.0F};
constexpr Colour kChevron{0.4F, 0.82F, 1.0F};
constexpr float kGuideAlpha = 0.78F;

// Of the box (m)
constexpr double kHalfLength = 3.0;
constexpr double kHalfBay = 1.5;
constexpr double kStrip = 0.12;
constexpr double kStopLine = 0.3;
/// Over the highest of the ground under it
constexpr double kBoxClear = 0.03;
constexpr double kBoxLookFrom = 4.0;
constexpr double kPole = 1.6;
constexpr double kPoleRadius = 0.03;
constexpr double kSignRadius = 0.28;
constexpr double kSignHalf = 0.02;
constexpr int kSignSides = 20;
constexpr float kPaintAlpha = 0.85F;
constexpr float kFillAlpha = 0.08F;

double linear(int channel) {
    const double c = channel / 255.0;
    return c < 0.04045 ? c * 0.0773993808 : js::pow(c * 0.9478672986 + 0.0521327014, 2.4);
}
Colour linear(int red, int green, int blue) {
    return {static_cast<float>(linear(red)), static_cast<float>(linear(green)),
            static_cast<float>(linear(blue))};
}
const Colour kAmber = linear(0xf5, 0xa5, 0x24);
const Colour kGreen = linear(0x22, 0xc5, 0x5e);
const Colour kRed = linear(0xef, 0x44, 0x44);
const Colour kPoleColour = linear(0x1b, 0x1f, 0x29);

double orOne(double value) {
    return value != 0.0 ? value : 1.0;
}

Vector3 between(const Vector3& a, const Vector3& b, double t) {
    return a + (b - a) * t;
}

LinePiece piece(const std::array<std::array<float, 3>, 4>& corners, const Colour& colour, float alpha) {
    return {corners, {colour[0], colour[1], colour[2], alpha}};
}

} // namespace

std::vector<LinePiece> pitGuidePieces(const PitGuide& way, Ground* ground) {
    std::vector<LinePiece> out;
    const std::vector<Vector3>& points = way.points;
    const std::size_t n = points.size();
    if (n < 2)
        return out;
    const auto quad = [&](const std::array<Vector3, 4>& corners, const Colour& colour) {
        LinePiece laid;
        for (std::size_t i = 0; i < 4; i++) {
            const Vector3& at = corners[i];
            GroundHit hit;
            const double y = ground != nullptr && ground->at({at.x, at.z}, at.y + kGuideLookFrom, hit)
                                 ? hit.height + kGuideLift
                                 : at.y + kGuideUnseatedLift;
            laid.corners[i] = {static_cast<float>(at.x), static_cast<float>(y), static_cast<float>(at.z)};
        }
        laid.colour = {colour[0], colour[1], colour[2], kGuideAlpha};
        out.push_back(laid);
    };
    // How far it is from each point to the box, and which way
    std::vector<double> left(n, 0.0);
    for (std::size_t i = n - 1; i-- > 0;)
        left[i] = left[i + 1] + js::hypot(points[i + 1].x - points[i].x, points[i + 1].z - points[i].z);
    const auto direction = [&](std::size_t i) {
        const Vector3& a = points[i > 0 ? i - 1 : 0];
        const Vector3& b = points[std::min(n - 1, i + 1)];
        const double x = b.x - a.x;
        const double z = b.z - a.z;
        const double size = orOne(js::hypot(x, z));
        return GroundPoint{x / size, z / size};
    };

    const double chevronsFrom = kHalfLength + kChevronSpacing * (kChevrons - 0.5);
    for (std::size_t i = 0; i + kDashSteps < n && left[i] >= chevronsFrom; i += kDashSteps) {
        const Vector3& a = points[i];
        const Vector3 end = between(a, points[i + kDashSteps], kDashShare);
        const GroundPoint from = direction(i);
        const GroundPoint to = direction(i + kDashSteps - 1);
        quad({Vector3{a.x + from.z * kHalfWidth, a.y, a.z - from.x * kHalfWidth},
              Vector3{a.x - from.z * kHalfWidth, a.y, a.z + from.x * kHalfWidth},
              Vector3{end.x + to.z * kHalfWidth, end.y, end.z - to.x * kHalfWidth},
              Vector3{end.x - to.z * kHalfWidth, end.y, end.z + to.x * kHalfWidth}},
             kDash);
    }
    for (int c = 0; c < kChevrons; c++) {
        const double wanted = kHalfLength + kChevronSpacing * c + kChevronArm * 0.5;
        std::size_t i = n - 2;
        while (i > 0 && left[i] < wanted)
            i--;
        const double span = orOne(left[i] - left[i + 1]);
        const Vector3 at =
            between(points[i], points[i + 1], js::max(0.0, js::min(1.0, (left[i] - wanted) / span)));
        const auto [tx, tz] = direction(i);
        const Vector3 tip{at.x + tx * kChevronArm * 0.5, at.y, at.z + tz * kChevronArm * 0.5};
        for (const double side : {-1.0, 1.0}) {
            const Vector3 back{at.x - tx * kChevronArm * 0.5 + -tz * kChevronSpread * side, at.y,
                               at.z - tz * kChevronArm * 0.5 + tx * kChevronSpread * side};
            const double x = tip.x - back.x;
            const double z = tip.z - back.z;
            const double size = orOne(js::hypot(x, z));
            const double nx = (-z / size) * kChevronHalfWidth;
            const double nz = (x / size) * kChevronHalfWidth;
            quad({Vector3{back.x - nx, at.y, back.z - nz}, Vector3{back.x + nx, at.y, back.z + nz},
                  Vector3{tip.x - nx, at.y, tip.z - nz}, Vector3{tip.x + nx, at.y, tip.z + nz}},
                 kChevron);
        }
    }
    return out;
}

PitBoxMarks::PitBoxMarks(const PitBox& box, Ground* ground) {
    const double sin = std::sin(box.yaw);
    const double cos = std::cos(box.yaw);
    // The plane through the ground under it and its sign (least squares), and over the highest of it
    double height = box.y + kBoxClear;
    double pitch = 0.0;
    double roll = 0.0;
    struct Point {
        double across, along, y;
    };
    std::vector<Point> points;
    if (ground != nullptr)
        for (double along = -kHalfLength; along <= kHalfLength + 0.6 + 1e-6; along += kHalfLength / 2)
            for (double across = -kHalfBay; across <= kHalfBay + 1e-6; across += kHalfBay) {
                GroundHit hit;
                if (ground->at({box.x + across * cos + along * sin, box.z - across * sin + along * cos},
                               box.y + kBoxLookFrom, hit))
                    points.push_back({across, along, hit.height});
            }
    if (points.size() >= 3) {
        const auto mean = [&](auto&& of) {
            double sum = 0.0;
            for (const Point& p : points)
                sum += of(p);
            return sum / static_cast<double>(points.size());
        };
        const double ma = mean([](const Point& p) { return p.across; });
        const double ml = mean([](const Point& p) { return p.along; });
        const double my = mean([](const Point& p) { return p.y; });
        const double aa = mean([](const Point& p) { return p.across * p.across; }) - ma * ma;
        const double ll = mean([](const Point& p) { return p.along * p.along; }) - ml * ml;
        const double al = mean([](const Point& p) { return p.across * p.along; }) - ma * ml;
        const double ay = mean([](const Point& p) { return p.across * p.y; }) - ma * my;
        const double ly = mean([](const Point& p) { return p.along * p.y; }) - ml * my;
        const double det = aa * ll - al * al;
        const bool flat = !(std::abs(det) > 1e-9);
        const double byAcross = flat ? 0.0 : (ay * ll - ly * al) / det;
        const double byAlong = flat ? 0.0 : (ly * aa - ay * al) / det;
        const double middle = my - byAcross * ma - byAlong * ml;
        double lift = 0.0;
        for (const Point& p : points)
            lift = js::max(lift, p.y - (middle + byAcross * p.across + byAlong * p.along));
        height = middle + lift + kBoxClear;
        pitch = -std::atan(byAlong);
        roll = std::atan(byAcross);
    }

    // Turned about the upright, then along its grade, then to its crossfall
    const auto place = [&](double x, double y, double z) -> std::array<float, 3> {
        const double rx = x * std::cos(roll) - y * std::sin(roll);
        const double ry = x * std::sin(roll) + y * std::cos(roll);
        const double py = ry * std::cos(pitch) - z * std::sin(pitch);
        const double pz = ry * std::sin(pitch) + z * std::cos(pitch);
        return {static_cast<float>(box.x + rx * cos + pz * sin), static_cast<float>(height + py),
                static_cast<float>(box.z - rx * sin + pz * cos)};
    };
    const auto strip = [&](double width, double length, double x, double y, double z) -> Corners {
        const double w = width / 2.0;
        const double l = length / 2.0;
        return {place(x - w, y, z - l), place(x + w, y, z - l), place(x - w, y, z + l), place(x + w, y, z + l)};
    };
    fill_ = strip(2.0 * kHalfBay, 2.0 * kHalfLength, 0.0, 0.01, 0.0);
    paint_ = {strip(kStrip, 2.0 * kHalfLength, -kHalfBay, 0.02, 0.0),
              strip(kStrip, 2.0 * kHalfLength, kHalfBay, 0.02, 0.0),
              strip(2.0 * kHalfBay, kStrip, 0.0, 0.02, -kHalfLength),
              strip(2.0 * kHalfBay * 0.8, kStopLine, 0.0, 0.02, kHalfLength - 0.8)};
    // The sign on its pole, before the bay
    const double front = kHalfLength + 0.6;
    for (const auto& [x, z] : {std::pair{kPoleRadius, 0.0}, std::pair{0.0, kPoleRadius}})
        pole_.push_back({place(-x, 0.0, front - z), place(x, 0.0, front + z), place(-x, kPole, front - z),
                         place(x, kPole, front + z)});
    const auto rim = [&](int i, double z) {
        const double angle = i * 2.0 * std::numbers::pi / kSignSides;
        return place(kSignRadius * std::sin(angle), kPole + kSignRadius * std::cos(angle), front + z);
    };
    for (int i = 0; i < kSignSides; i++)
        sign_.push_back({rim(i, -kSignHalf), rim(i, kSignHalf), rim(i + 1, -kSignHalf), rim(i + 1, kSignHalf)});
    for (const double z : {-kSignHalf, kSignHalf})
        // Slices from side to side
        for (int i = 0; i < kSignSides / 2; i++)
            sign_.push_back({rim(i, z), rim(kSignSides - i, z), rim(i + 1, z), rim(kSignSides - i - 1, z)});
}

void PitBoxMarks::add(std::vector<LinePiece>& out, const PitReading& pit, double seconds) const {
    if (!pitBoxShown(pit))
        return;
    const double pulse = 0.5 + 0.5 * std::sin(seconds * 6.0);
    const bool go = pit.phase == PitPhase::Box || pit.phase == PitPhase::Released;
    const bool works = pit.phase == PitPhase::Servicing;
    const Colour& colour = works ? kRed : go ? kGreen : kAmber;
    const auto glow = static_cast<float>(works ? 1.2 : go ? 1.2 + pulse * 0.6 : 0.8 + pulse * 0.4);
    const float fill = pit.phase == PitPhase::Box ? static_cast<float>(0.16 + pulse * 0.08) : kFillAlpha;
    out.push_back(piece(fill_, colour, fill));
    for (const Corners& corners : paint_)
        out.push_back(piece(corners, colour, kPaintAlpha));
    for (const Corners& corners : pole_)
        out.push_back(piece(corners, kPoleColour, 1.0F));
    for (const Corners& corners : sign_)
        out.push_back(piece(corners, {colour[0] * glow, colour[1] * glow, colour[2] * glow}, 1.0F));
}

} // namespace lcd
