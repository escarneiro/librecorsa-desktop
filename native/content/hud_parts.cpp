#include "content/hud_parts.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace lcd {

namespace {

// The web's clamp: the upper end first
double clamped(double v, double lo, double hi) {
    return std::max(lo, std::min(hi, v));
}

double kept(double v, double lo, double hi, double usual) {
    return std::isfinite(v) ? js::round(clamped(v, lo, hi) * 100.0) / 100.0 : usual;
}

double overlap(const HudBox& a, const HudBox& b) {
    return std::max(0.0, std::min(a.left + a.width, b.left + b.width) - std::max(a.left, b.left)) *
           std::max(0.0, std::min(a.top + a.height, b.top + b.height) - std::max(a.top, b.top));
}

} // namespace

bool isHudPart(std::string_view id) {
    return std::ranges::find(kHudParts, id) != kHudParts.end();
}

std::optional<HudPart> keptHudPart(const HudPart& part) {
    const HudPart out{kept(part.x, -kHudPartFarthest, kHudPartFarthest, 0.0),
                      kept(part.y, -kHudPartFarthest, kHudPartFarthest, 0.0),
                      kept(part.scale, kHudPartSmallest, kHudPartBiggest, 1.0), part.hidden};
    return out == HudPart{} ? std::nullopt : std::optional(out);
}

HudHandle hudHandle(std::string_view part) {
    return {part.ends_with("right") ? -1 : 1, part.starts_with("bottom") ? -1 : 1};
}

HudBox hudHandleBox(const HudBox& panel, HudHandle handle) {
    constexpr double kSize = 28.0;
    return {handle.x > 0 ? panel.left + panel.width + 4.0 : panel.left - 4.0 - kSize,
            handle.y > 0 ? panel.top + panel.height - kSize : panel.top - 4.0, kSize, kSize};
}

HudPart draggedHudPart(const HudPart& part, const HudBox& box, double dx, double dy, double width,
                       double height) {
    const double x = clamped(dx, -box.left, width - box.left - box.width);
    const double y = clamped(dy, -box.top, height - box.top - box.height);
    HudPart out = part;
    out.x = clamped(part.x + x / width * 100.0, -kHudPartFarthest, kHudPartFarthest);
    out.y = clamped(part.y + y / height * 100.0, -kHudPartFarthest, kHudPartFarthest);
    return out;
}

HudPart pulledHudPart(const HudPart& part, const HudBox& box, HudHandle handle, double dx, double dy) {
    HudPart out = part;
    out.scale =
        clamped(part.scale * (1.0 + (handle.x * dx + handle.y * dy) / std::max(1.0, box.width + box.height)),
                kHudPartSmallest, kHudPartBiggest);
    return out;
}

HudPlace hudBarPlace(const std::vector<HudReach>& reach, double barWidth, double barHeight, double width,
                     double height) {
    const double wantX = (width - barWidth) / 2.0;
    const double wantY = (height <= 512.0 ? height / 2.0 : height * 0.34) - barHeight / 2.0;
    const auto places = [](double most, double want) {
        std::vector<double> out;
        for (double at = 8.0; at <= std::max(8.0, most); at += 8.0)
            out.push_back(at);
        out.push_back(clamped(want, 8.0, std::max(8.0, most)));
        return out;
    };
    const std::vector<double> xs = places(width - barWidth - 8.0, wantX);
    const std::vector<double> ys = places(height - barHeight - 8.0, wantY);
    HudPlace best{xs.back(), ys.back()};
    double bestCost = std::numeric_limits<double>::infinity();
    double bestAway = bestCost;
    for (const double x : xs) {
        for (const double y : ys) {
            double cost = 0.0;
            for (const HudReach& r : reach)
                cost += r.weight * overlap({x, y, barWidth, barHeight}, r.box);
            const double away = js::hypot(x - wantX, (y - wantY) * 2.0);
            if (cost < bestCost || (cost == bestCost && away < bestAway)) {
                best = {x, y};
                bestCost = cost;
                bestAway = away;
            }
        }
    }
    return {js::round(best.x), js::round(best.y)};
}

} // namespace lcd
