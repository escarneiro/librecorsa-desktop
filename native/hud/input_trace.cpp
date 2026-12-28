#include "hud/input_trace.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>

namespace lcd::hud {

namespace {

/// Less isn't worth a line of its own
constexpr double kGap = 0.01;

double pedalY(double value) {
    constexpr double kBand = InputTrace::kPedalHeight;
    return kBand - 2.0 - js::max(0.0, js::min(1.0, value)) * (kBand - 4.0);
}

double steeringY(double value) {
    constexpr double kTop = InputTrace::kPedalHeight + 2.0;
    constexpr double kBottom = InputTrace::kHeight - 2.0;
    constexpr double kHalf = (kBottom - kTop) / 2.0 - 1.0;
    return InputTrace::kSteeringMiddle - js::max(-1.0, js::min(1.0, value)) * kHalf;
}

} // namespace

void InputTrace::add(const InputSample& sample, double now) {
    if (count_ > 0 && point(count_ - 1).sample == sample)
        return;
    points_[head_] = {now, sample};
    head_ = (head_ + 1) % kMost;
    count_ = std::min(kMost, count_ + 1);
}

TraceDrawing InputTrace::draw(double now, double width) const {
    constexpr double kWindow = kSeconds * 1000.0;
    const double from = now - kWindow;
    // What is in the window, the last value from before it, and the newest carried on to now
    std::vector<Point> shown;
    std::size_t first = 0;
    while (first < count_ && point(first).at < from)
        first++;
    for (std::size_t i = first > 0 ? first - 1 : 0; i < count_; i++)
        shown.push_back(point(i));
    if (count_ > 0)
        shown.push_back({now, point(count_ - 1).sample});

    const auto x = [&](double at) { return js::max(0.0, ((at - from) / kWindow) * width); };
    TraceDrawing out;
    const auto line = [&](TraceInk ink, bool dashed, double opacity, auto&& y) {
        if (shown.empty())
            return;
        TraceLine& added = out.lines.emplace_back(TraceLine{ink, dashed, opacity, {}});
        for (const Point& p : shown)
            added.points.push_back({x(p.at), y(p.sample)});
    };
    const auto any = [&](auto&& of) {
        return std::ranges::any_of(shown, [&](const Point& p) { return of(p.sample); });
    };
    if (any([](const InputSample& s) { return s.throttle - s.throttleOut > kGap; }))
        line(TraceInk::Cut, true, 0.55, [](const InputSample& s) { return pedalY(s.throttle); });
    if (any([](const InputSample& s) { return s.brake - s.brakeOut > kGap; }))
        line(TraceInk::Cut, true, 0.55, [](const InputSample& s) { return pedalY(s.brake); });
    if (any([](const InputSample& s) { return s.steerInput && std::abs(*s.steerInput - s.steering) > kGap; }))
        line(TraceInk::Steering, true, 0.5,
             [](const InputSample& s) { return steeringY(s.steerInput.value_or(s.steering)); });
    line(TraceInk::Throttle, false, 1.0, [](const InputSample& s) { return pedalY(s.throttleOut); });
    line(TraceInk::Brake, false, 1.0, [](const InputSample& s) { return pedalY(s.brakeOut); });
    line(TraceInk::Steering, false, 1.0, [](const InputSample& s) { return steeringY(s.steering); });

    for (std::size_t i = 0; i < shown.size(); i++) {
        if (!shown[i].sample.forceClips)
            continue;
        const double start = x(shown[i].at);
        const double end = i + 1 < shown.size() ? x(shown[i + 1].at) : width;
        out.clips.push_back({start, js::max(1.5, end - start)});
    }
    return out;
}

} // namespace lcd::hud
