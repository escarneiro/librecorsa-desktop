#include "render/flag_panels_look.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace lcd {

namespace {

// Of a panel's face, its middle over the ground, and of the box and the pole behind it (m)
constexpr double kWide = 1.0;
constexpr double kTall = 0.7;
constexpr double kHigh = 2.6;
constexpr double kRim = 0.05;
constexpr double kBoxFront = -0.005;
constexpr double kBoxBack = -0.085;
constexpr double kPole = -0.09;
constexpr double kPoleRadius = 0.035;
constexpr int kPoleSides = 6;

using Colour = std::array<float, 4>;
constexpr Colour kDark{0.012F, 0.012F, 0.014F, 1.0F};
/// 0x1b1d20
constexpr Colour kFrame{0.0110F, 0.0123F, 0.0144F, 1.0F};

Colour colourOf(PostFlag flag) {
    switch (flag) {
    case PostFlag::Green:
        return {0.15F, 2.4F, 0.35F, 1.0F};
    case PostFlag::Yellow:
    case PostFlag::DoubleYellow:
        return {2.4F, 1.45F, 0.02F, 1.0F};
    case PostFlag::Blue:
        return {0.1F, 0.55F, 3.2F, 1.0F};
    case PostFlag::None:
        break;
    }
    return kDark;
}

std::array<float, 3> single(const Vector3& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

/// A panel from where it is looked at
class Drawn {
public:
    Drawn(const FlagPost& post, const Vector3& eye, std::vector<LinePiece>& out)
        : foot_(post.foot), front_{js::sin(post.yaw), 0.0, js::cos(post.yaw)}, side_{front_.z, 0.0, -front_.x},
          eye_(eye), out_(out) {}

    void add(const Colour& face) const {
        const bool before = dot(eye_ - at(0.0, kHigh, 0.0), front_) > 0.0;
        if (before) {
            pole();
            box();
            constexpr double w = kWide / 2.0;
            constexpr double h = kTall / 2.0;
            piece({at(-w, kHigh - h, 0.0), at(w, kHigh - h, 0.0), at(-w, kHigh + h, 0.0),
                   at(w, kHigh + h, 0.0)},
                  face);
        } else {
            box();
            pole();
        }
    }

private:
    Vector3 at(double across, double up, double forward) const {
        return foot_ + side_ * across + Vector3{0.0, up, 0.0} + front_ * forward;
    }
    void piece(const std::array<Vector3, 4>& corners, const Colour& colour) const {
        LinePiece& one = out_.emplace_back();
        std::ranges::transform(corners, one.corners.begin(), single);
        one.colour = colour;
    }
    /// Only the sides that the eye sees, so that none covers another
    void box() const {
        constexpr double w = kWide / 2.0 + kRim;
        constexpr double h = kTall / 2.0 + kRim;
        const auto corner = [&](int x, int y, int z) {
            return at(x * w, kHigh + y * h, z > 0 ? kBoxFront : kBoxBack);
        };
        for (const int to : {-1, 1}) {
            if (dot(eye_ - corner(0, 0, to), front_) * to > 0.0)
                piece({corner(-1, -1, to), corner(1, -1, to), corner(-1, 1, to), corner(1, 1, to)}, kFrame);
            if (dot(eye_ - corner(to, 0, 1), side_) * to > 0.0)
                piece({corner(to, -1, -1), corner(to, -1, 1), corner(to, 1, -1), corner(to, 1, 1)}, kFrame);
            if ((eye_.y - corner(0, to, 1).y) * to > 0.0)
                piece({corner(-1, to, -1), corner(1, to, -1), corner(-1, to, 1), corner(1, to, 1)}, kFrame);
        }
    }
    void pole() const {
        const auto edge = [&](int i, double up) {
            const double angle = i * 2.0 * std::numbers::pi / kPoleSides;
            return at(kPoleRadius * std::sin(angle), up, kPole + kPoleRadius * std::cos(angle));
        };
        for (int i = 0; i < kPoleSides; i++) {
            const Vector3 a = edge(i, 0.0);
            const Vector3 b = edge(i + 1, 0.0);
            const Vector3 middle = (a + b) * 0.5;
            if (dot(eye_ - middle, middle - at(0.0, 0.0, kPole)) > 0.0)
                piece({a, b, edge(i, kHigh), edge(i + 1, kHigh)}, kFrame);
        }
    }

    Vector3 foot_;
    Vector3 front_;
    Vector3 side_;
    Vector3 eye_;
    std::vector<LinePiece>& out_;
};

} // namespace

void FlagPanels::add(std::vector<LinePiece>& out, const PostFlags& shown, double now,
                     const Vector3& eye) const {
    std::vector<std::size_t> order(posts_.size());
    for (std::size_t i = 0; i < order.size(); i++)
        order[i] = i;
    const auto away = [&](std::size_t i) { return length(posts_[i].foot - eye); };
    std::ranges::sort(order, std::ranges::greater{}, away);
    for (const std::size_t i : order) {
        PostFlag flag = shown.count() == posts_.size() ? shown.at(i) : PostFlag::None;
        if ((flag == PostFlag::DoubleYellow || flag == PostFlag::Blue) && PostFlags::between(now))
            flag = PostFlag::None;
        const FlagPost& post = posts_[i];
        if (post.light.empty())
            Drawn(post, eye, out).add(colourOf(flag));
        else if (flag != PostFlag::None)
            for (const Triangle& t : post.light)
                out.push_back(
                    {.corners = {single(t[0]), single(t[1]), single(t[2]), single(t[2])}, .colour = colourOf(flag)});
    }
}

} // namespace lcd
