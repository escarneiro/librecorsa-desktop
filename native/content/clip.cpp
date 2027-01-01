#include "content/clip.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>

namespace lcd {

Quaternion slerped(const Quaternion& a, Quaternion b, double t) {
    if (a == b)
        return a;
    double dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (dot < 0.0) {
        b = {-b.x, -b.y, -b.z, -b.w};
        dot = -dot;
    }
    double s = 1.0 - t;
    constexpr double kClose = 0.9995;
    if (dot < kClose) {
        const double theta = js::acos(dot);
        const double sine = js::sin(theta);
        s = js::sin(s * theta) / sine;
        t = js::sin(t * theta) / sine;
        return {a.x * s + b.x * t, a.y * s + b.y * t, a.z * s + b.z * t, a.w * s + b.w * t};
    }
    return normalized(Quaternion{a.x * s + b.x * t, a.y * s + b.y * t, a.z * s + b.z * t, a.w * s + b.w * t});
}

void sample(const std::vector<AnimationChannel>& channels, double time, Placement& out) {
    for (const AnimationChannel& c : channels) {
        // The first key after it; at either end the nearest key stands
        const auto after =
            static_cast<std::size_t>(std::ranges::upper_bound(c.times, time) - c.times.begin());
        const std::size_t to = std::min(after, c.times.size() - 1);
        const std::size_t from = after == 0 ? 0 : after - 1;
        const double span = c.times[to] - c.times[from];
        const double t = c.steps || !(span > 0.0) ? 0.0 : (time - c.times[from]) / span;
        const auto at = [&](std::size_t key) { return c.values.data() + key * c.width(); };
        const float* a = at(from);
        const float* b = at(to);
        if (c.path == AnimationChannel::Path::Turn) {
            out.turn = t == 0.0 ? Quaternion{a[0], a[1], a[2], a[3]}
                                : slerped({a[0], a[1], a[2], a[3]}, {b[0], b[1], b[2], b[3]}, t);
            continue;
        }
        const auto mix = [&](std::size_t i) { return double{a[i]} * (1.0 - t) + double{b[i]} * t; };
        (c.path == AnimationChannel::Path::Position ? out.position : out.scale) =
            Vector3{mix(0), mix(1), mix(2)};
    }
}

Clip clipOf(const Model& model, const std::string& name, const std::vector<bool>& moved) {
    Clip clip;
    const auto found = std::ranges::find(model.animations, name, &Animation::name);
    if (name.empty() || found == model.animations.end())
        return clip;
    for (const AnimationChannel& c : found->channels) {
        // The whole clip's length, whatever it moves
        clip.duration = std::max(clip.duration, double{c.times.back()});
        if (!moved[c.node])
            continue;
        auto track = std::ranges::find(clip.tracks, c.node, &Clip::Track::node);
        if (track == clip.tracks.end())
            track = clip.tracks.insert(track, {c.node, {}});
        track->channels.push_back(c);
    }
    return clip;
}

} // namespace lcd
