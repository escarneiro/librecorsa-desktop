#include "render/crowd_look.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

namespace {

struct Reach {
    /// How far off they are drawn (m)
    double radius;
    /// The share of the seats that are taken
    double density;
};

Reach reachOf(CrowdDetail detail) {
    return detail == CrowdDetail::High ? Reach{230.0, 0.75} : Reach{140.0, 0.4};
}

enum Tone { kSkin, kShirt, kTrousers, kHair, kNone };

/// Its middle, its size, which part of the body it is, and what that wears
struct Box {
    std::array<double, 3> middle;
    std::array<double, 3> size;
    int part;
    Tone tone;
};
constexpr std::array<Box, 12> kBoxes{{
    {{0.0, 1.19, 0.0}, {0.36, 0.56, 0.21}, 0, kShirt},      // torso
    {{0.0, 0.86, 0.0}, {0.32, 0.14, 0.2}, 0, kTrousers},    // hips
    {{0.0, 1.62, 0.01}, {0.17, 0.22, 0.19}, 1, kSkin},      // head
    {{0.0, 1.745, -0.005}, {0.18, 0.05, 0.2}, 1, kHair},    //
    {{-0.245, 1.27, 0.0}, {0.09, 0.3, 0.1}, 2, kShirt},     // left upper arm
    {{-0.245, 0.98, 0.0}, {0.08, 0.3, 0.09}, 3, kSkin},     // and forearm
    {{0.245, 1.27, 0.0}, {0.09, 0.3, 0.1}, 4, kShirt},      // the right ones
    {{0.245, 0.98, 0.0}, {0.08, 0.3, 0.09}, 5, kSkin},      //
    {{-0.09, 0.69, 0.0}, {0.14, 0.46, 0.16}, 6, kTrousers}, // left thigh
    {{-0.09, 0.25, 0.0}, {0.12, 0.5, 0.13}, 7, kTrousers},  // and shin
    {{0.09, 0.69, 0.0}, {0.14, 0.46, 0.16}, 8, kTrousers},  // the right ones
    {{0.09, 0.25, 0.0}, {0.12, 0.5, 0.13}, 9, kTrousers},   //
}};
constexpr int kFlashPart = 10;

std::array<float, 3> narrowed(const Vector3& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

/// Four corners in the order of a picture's, from the bottom left on
void addQuad(Figure& to, const std::array<Vector3, 4>& corners, const Vector3& normal, int part, Tone tone) {
    const auto first = static_cast<std::uint16_t>(to.corners.size());
    for (const Vector3& corner : corners)
        to.corners.push_back(
            {narrowed(corner), narrowed(normal), {static_cast<float>(part), static_cast<float>(tone)}});
    for (const int i : {0, 1, 2, 0, 2, 3})
        to.indices.push_back(static_cast<std::uint16_t>(first + i));
}

} // namespace

Figure crowdFigure() {
    Figure out;
    for (const Box& box : kBoxes) {
        const Vector3 middle{box.middle[0], box.middle[1], box.middle[2]};
        const double x = box.size[0] / 2.0;
        const double y = box.size[1] / 2.0;
        const double z = box.size[2] / 2.0;
        /// Seen from outside, `across` runs to the right and `up` upwards
        const auto side = [&](const Vector3& outwards, const Vector3& normal, const Vector3& across,
                              const Vector3& up) {
            const Vector3 at = middle + outwards;
            addQuad(out,
                    {at + across * -1.0 + up * -1.0, at + across + up * -1.0, at + across + up,
                     at + across * -1.0 + up},
                    normal, box.part, box.tone);
        };
        side({0.0, 0.0, z}, {0.0, 0.0, 1.0}, {x, 0.0, 0.0}, {0.0, y, 0.0});
        side({0.0, 0.0, -z}, {0.0, 0.0, -1.0}, {-x, 0.0, 0.0}, {0.0, y, 0.0});
        side({x, 0.0, 0.0}, {1.0, 0.0, 0.0}, {0.0, 0.0, -z}, {0.0, y, 0.0});
        side({-x, 0.0, 0.0}, {-1.0, 0.0, 0.0}, {0.0, 0.0, z}, {0.0, y, 0.0});
        side({0.0, y, 0.0}, {0.0, 1.0, 0.0}, {x, 0.0, 0.0}, {0.0, 0.0, -z});
    }
    addQuad(out, {{{0.0, 1.0, 0.0}, {-1.0, 0.0, 0.0}, {0.0, -1.0, 0.0}, {1.0, 0.0, 0.0}}}, {0.0, 0.0, 1.0},
            kFlashPart, kNone);
    return out;
}

CrowdPick::CrowdPick(const Crowd& crowd) {
    // Seats last, so that they leave room for the others
    for (const bool seats : {false, true})
        for (const Spectator& one : crowd.people) {
            if ((one.kind == Spectator::Kind::Seated) != seats)
                continue;
            const auto number = [](double v) { return static_cast<float>(v); };
            people_.push_back(
                {{number(one.place.x), number(one.place.y), number(one.place.z), number(one.yaw)},
                 {number(one.seed), static_cast<float>(one.kind), number(one.size), number(one.flashes)},
                 {number(one.shirt[0]), number(one.shirt[1]), number(one.shirt[2]), number(one.trousers)}});
            keep_.push_back(number(one.keep));
        }
}

bool CrowdPick::update(double milliseconds, const Vector3& eye, const Vector3& forward, CrowdDetail detail,
                       bool flashes) {
    const Last now{milliseconds, eye, forward, detail, flashes};
    if (last_ && last_->detail == detail && last_->flashes == flashes && milliseconds - last_->at <= 250.0 &&
        lengthSquared(eye - last_->eye) <= 100.0 && dot(forward, last_->forward) >= 0.9)
        return false;
    pick(now);
    last_ = now;
    return true;
}

void CrowdPick::pick(const Last& now) {
    seen_.clear();
    if (now.detail == CrowdDetail::None)
        return;
    const auto [radius, density] = reachOf(now.detail);
    const double near = radius * 0.35;
    for (std::size_t i = 0; i < people_.size() && seen_.size() < kMost; i++) {
        const SeenSpectator& one = people_[i];
        const auto kind = static_cast<Spectator::Kind>(one.look[1]);
        if (kind == Spectator::Kind::Flash && !now.flashes)
            continue;
        const Vector3 to =
            Vector3{double{one.stands[0]}, double{one.stands[1]}, double{one.stands[2]}} - now.eye;
        const double squared = lengthSquared(to);
        if (squared > radius * radius)
            continue;
        const double away = std::sqrt(squared);
        // Not behind the camera, but for a few metres
        if (away > 25.0 && dot(to, now.forward) / away < -0.35)
            continue;
        // Fewer the farther off
        if (kind == Spectator::Kind::Seated) {
            const double there = away < near ? 1.0 : 1.0 - 0.6 * ((away - near) / (radius - near));
            if (double{keep_[i]} >= density * there)
                continue;
        }
        seen_.push_back(one);
    }
}

} // namespace lcd
