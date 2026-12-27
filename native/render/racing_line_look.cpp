#include "render/racing_line_look.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <optional>
#include <string>

namespace lcd {

namespace {

using Point = std::array<float, 3>;
using Corners = std::array<Point, 4>;
using Colour = std::array<double, 3>;

constexpr double kNever = std::numeric_limits<double>::infinity();

// Over the ground, and over the samples' road where there is no other (m)
constexpr double kLineLift = 0.035;
constexpr double kEdgeLift = 0.04;
constexpr double kUnseatedLift = 0.048;
/// The ground is looked for from here down (m)
constexpr double kLookFrom = 1.5;

// Half as wide as they are (m), and of the way from one sample to the next
constexpr double kDashHalf = 0.44;
constexpr double kDashShare = 0.72;
constexpr double kRibbonHalf = 0.3;
// Of a chevron: how far its arms spread, how far ahead its tip is, and how thick the arms are along the way
// (m)
constexpr double kChevronSpread = 0.62;
constexpr double kChevronTip = 1.5;
constexpr double kChevronThick = 0.55;

// Of the edges' lines (m)
constexpr double kEdgeInset = 0.32;
constexpr double kCoreHalf = 0.045;
constexpr double kGlowHalf = 0.24;
constexpr double kCoreAlpha = 0.95;
constexpr double kGlowAlpha = 0.2;
/// Broken where the pit lane comes this near, as far as this from where it leaves the lap or joins it (m)
constexpr double kPitGap = 5.5;
constexpr double kPitJoin = 150.0;

/// Before a braking zone, where only those are shown (m)
constexpr double kLeadIn = 30.0;

/// In three.js the ends come out exact this way
double lerp(double a, double b, double t) {
    return (1.0 - t) * a + t * b;
}

Point single(const Vector3& v) {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

/// @param point over the samples' road
Point seated(const Vector3& point, Ground* ground, double lift) {
    GroundHit hit;
    if (ground != nullptr && ground->at({point.x, point.z}, point.y + kLookFrom, hit))
        return single({point.x, hit.height + lift, point.z});
    return single(point);
}

/// Where a hill climb's lap has no road
bool withoutRoad(const Track& track, const TrackSample& sample) {
    const std::optional<PointToPoint>& climb = track.data().pointToPoint;
    return climb && climb->hasNoRoad(sample.s);
}

/// The samples drawn round the car
struct Window {
    std::size_t behind = 0;
    std::size_t ahead = 0;
    std::size_t start = 0;
    std::size_t count = 0;
};

double metresAhead(LineStyle::Length length) {
    switch (length) {
    case LineStyle::Length::Short:
        return 150.0;
    case LineStyle::Length::Medium:
        return 350.0;
    case LineStyle::Length::Long:
        return 700.0;
    case LineStyle::Length::Lap:
        break;
    }
    return kNever;
}

double stepOf(const Track& track) {
    return track.length() / static_cast<double>(track.samples().size());
}

Window windowAt(const Track& track, double s, double behind, double ahead) {
    const std::size_t n = track.samples().size();
    Window out;
    out.behind = static_cast<std::size_t>(behind);
    out.ahead = static_cast<std::size_t>(ahead);
    const std::size_t at = static_cast<std::size_t>(std::floor(wrap(s, track.length()) / stepOf(track))) % n;
    out.start = (at + n - out.behind) % n;
    out.count = std::min(n, out.behind + out.ahead + 1);
    return out;
}

/// The whole lap is painted live only around the car
Window lapWindow(const Track& track, double s) {
    const std::size_t n = track.samples().size();
    const double step = js::max(0.5, stepOf(track));
    return windowAt(track, s, js::max(6.0, std::ceil(65.0 / step)),
                    js::max(40.0, js::min(static_cast<double>(n / 2), std::ceil(350.0 / step))));
}

/// @param behind, ahead metres
Window shortWindow(const Track& track, double s, double behind, double ahead) {
    const auto n = static_cast<double>(track.samples().size());
    const double step = js::max(0.5, stepOf(track));
    const double back = js::max(1.0, std::ceil(behind / step));
    return windowAt(track, s, back, js::max(4.0, js::min(n - back - 1.0, std::ceil(ahead / step))));
}

/// The last quarter fades out
/// @param offset of a sample ahead of the car's, + ahead
double fade(double offset, double ahead) {
    const double from = ahead * 0.75;
    return offset <= from ? 1.0 : js::max(0.0, (ahead - offset) / js::max(1.0, ahead - from));
}

struct Warned {
    /// Before the last braking point (s)
    double lead;
    // From this urgency on
    double amber;
    double red;
};

Warned warnedBy(LineStyle::Warning warning) {
    switch (warning) {
    case LineStyle::Warning::Early:
        return {1.0, 0.2, 0.5};
    case LineStyle::Warning::Late:
        return {0.4, 0.3, 0.78};
    case LineStyle::Warning::Normal:
        break;
    }
    return {kBrakeWarning, 0.25, 0.62};
}

// Of the line in one colour, on the throttle and where to lift
constexpr double kDim = 0.55;
constexpr double kLift = 0.78;

Colour singleColour(double bright) {
    return {0.62 * bright, 0.88 * bright, 1.0 * bright};
}

Colour urgencyColour(double urgency, LineStyle::Colour colour, const Warned& at) {
    const bool red = urgency >= at.red;
    const bool amber = !red && urgency >= at.amber;
    const double braking = js::min(1.0, (urgency - at.red) / (1.0 - at.red));
    const double lifting = (urgency - at.amber) / (at.red - at.amber);
    if (colour == LineStyle::Colour::Single)
        return singleColour(red ? lerp(kLift, 1.0, braking) : amber ? lerp(kDim, kLift, lifting) : kDim);
    if (red)
        return {0.98, lerp(0.45, 0.08, braking), lerp(0.08, 0.16, braking)};
    if (amber)
        return {lerp(0.05, 0.98, lifting), lerp(0.92, 0.72, lifting), lerp(0.38, 0.06, lifting)};
    return {0.05, 0.92, 0.38};
}

/// Of a mark away from the car
/// @param zone of the guide's
Colour zoneColour(double zone, LineStyle::Colour colour) {
    const bool lift = zone >= 0.28;
    const bool brake = zone >= 0.62;
    if (colour == LineStyle::Colour::Single)
        return singleColour(brake ? 1.0 : lift ? kLift : kDim);
    return brake ? Colour{0.98, 0.12, 0.18} : lift ? Colour{0.98, 0.76, 0.08} : Colour{0.05, 0.92, 0.38};
}

/// Where only the braking zones are shown
/// @param metres to the next one
double leadIn(double metres, double step) {
    return metres == 0.0 ? 1.0 : metres <= kLeadIn ? 1.0 - metres / (kLeadIn + step) : 0.0;
}

std::array<float, 4> coloured(const Colour& colour, double alpha) {
    return {static_cast<float>(colour[0]), static_cast<float>(colour[1]), static_cast<float>(colour[2]),
            static_cast<float>(alpha)};
}

/// @param words the enum's, in its order
template <typename Of> Of named(const std::string& word, std::initializer_list<const char*> words) {
    const auto at = std::ranges::find(words, word);
    return static_cast<Of>(at == words.end() ? 0 : at - words.begin());
}

} // namespace

LineStyle lineStyle(const RacingLineSettings& chosen) {
    LineStyle out;
    out.shows = named<LineStyle::Shows>(chosen.shows, {"full", "zones"});
    out.followsGrip = chosen.followsGrip;
    out.length = named<LineStyle::Length>(chosen.length, {"short", "medium", "long", "lap"});
    out.opacity = chosen.opacity;
    out.colour = named<LineStyle::Colour>(chosen.colour, {"braking", "single"});
    out.shape = named<LineStyle::Shape>(chosen.shape, {"dashes", "chevrons", "ribbon"});
    out.warning = named<LineStyle::Warning>(chosen.warning, {"early", "normal", "late"});
    out.edges = chosen.edges;
    out.edgeColour = named<LineStyle::EdgeColour>(chosen.edgeColour, {"white", "braking"});
    return out;
}

LineMarks::LineMarks(const Track& track, RacingLine line, LineStyle::Shape shape, Ground* ground)
    : track_(track), line_(line), shape_(shape), pieces_(shape == LineStyle::Shape::Chevrons ? 2 : 1) {
    const std::vector<TrackSample>& samples = track.samples();
    for (std::size_t i = 0; i < samples.size(); i++) {
        const TrackSample& from = samples[i];
        const TrackSample& to = samples[(i + 1) % samples.size()];
        if (withoutRoad(track, from)) {
            corners_.resize(corners_.size() + pieces_);
            continue;
        }
        const Vector3 start = from.position + from.binormal * lineOffset(from, line);
        const Vector3 end = to.position + to.binormal * lineOffset(to, line);
        // A place `share` of the way on, and `across` to the right (m)
        const auto place = [&](double share, double across) {
            const auto between = [&](const Vector3& a, const Vector3& b) { return a + (b - a) * share; };
            const auto way = [&](const Vector3& a, const Vector3& b) {
                const Vector3 v = between(a, b);
                const double hypot = js::hypot(v.x, v.y, v.z);
                const double size = hypot == 0.0 ? 1.0 : hypot;
                // `v / size` would round otherwise
                return Vector3{v.x / size, v.y / size, v.z / size};
            };
            const Vector3 up = way(from.normal, to.normal);
            const Vector3 right = way(from.binormal, to.binormal);
            return seated(between(start, end) + up * kUnseatedLift + right * across, ground, kLineLift);
        };
        const auto band = [&](double half, double share) {
            corners_.push_back(
                {place(0.0, -half), place(0.0, half), place(share, -half), place(share, half)});
        };
        if (shape == LineStyle::Shape::Dashes) {
            band(kDashHalf, kDashShare);
        } else if (shape == LineStyle::Shape::Ribbon) {
            band(kRibbonHalf, 1.0);
        } else {
            const double step = js::max(0.5, distance(start, end));
            const double thick = js::min(0.45, kChevronThick / step);
            const double tip = js::min(0.5, kChevronTip / step);
            for (const double side : {-kChevronSpread, kChevronSpread})
                corners_.push_back(
                    {place(0.0, side), place(thick, side), place(tip, 0.0), place(tip + thick, 0.0)});
        }
    }
}

void LineMarks::add(std::vector<LinePiece>& out, const LineCar& car, const LineStyle& style) const {
    const std::vector<TrackSample>& samples = track_.samples();
    const std::size_t n = samples.size();
    const double step = stepOf(track_);
    const std::vector<double>& zones = car.guide.zones;
    const Warned warned = warnedBy(style.warning);
    const bool zonesOnly = style.shows == LineStyle::Shows::Zones;
    const bool lap = style.length == LineStyle::Length::Lap;
    const Window lapLong = lapWindow(track_, car.s);
    const Window window = lap ? lapLong : shortWindow(track_, car.s, 12.0, metresAhead(style.length));
    const std::size_t live = std::min(window.ahead, lapLong.ahead);

    // To the next braking zone; twice round, for those over the line
    std::vector<float> toZone(n);
    double metres = kNever;
    for (std::size_t back = 0; back < 2 * n; back++) {
        const std::size_t i = (2 * n - 1 - back) % n;
        metres = zones[i] >= 0.5 ? 0.0 : metres + step;
        toZone[i] = static_cast<float>(metres);
    }

    struct Mark {
        Colour colour;
        double alpha;
    };
    std::vector<Mark> seen(window.count);
    double toUrgent = static_cast<double>(toZone[(window.start + window.count) % n]) + step;
    for (std::size_t back = 0; back < window.count; back++) {
        const std::size_t k = window.count - 1 - back;
        const std::size_t i = (window.start + k) % n;
        const double offset = static_cast<double>(k) - static_cast<double>(window.behind);
        const bool near = offset <= static_cast<double>(live);
        const double urgency = near && offset >= -2.0 ? brakingUrgency(car.guide, track_.length(), car.s,
                                                                       car.speed, samples[i].s, warned.lead)
                                                      : zones[i];
        toUrgent = urgency >= warned.amber ? 0.0 : toUrgent + step;
        // The web keeps it in a float
        double alpha = zonesOnly ? static_cast<double>(static_cast<float>(leadIn(toUrgent, step))) : 1.0;
        if (!lap)
            alpha *= fade(offset, static_cast<double>(window.ahead));
        seen[k] = {near ? urgencyColour(urgency, style.colour, warned) : zoneColour(zones[i], style.colour),
                   alpha};
    }

    const auto put = [&](std::size_t i, const Mark& mark) {
        if (mark.alpha <= 0.0 || withoutRoad(track_, samples[i]))
            return;
        for (std::size_t p = 0; p < pieces_; p++)
            out.push_back({corners_[i * pieces_ + p], coloured(mark.colour, mark.alpha)});
    };
    if (!lap) {
        for (std::size_t k = 0; k < window.count; k++)
            put((window.start + k) % n, seen[k]);
        return;
    }
    for (std::size_t i = 0; i < n; i++) {
        const std::size_t k = (i + n - window.start) % n;
        put(i, k < window.count ? seen[k]
                                : Mark{zoneColour(zones[i], style.colour),
                                       zonesOnly ? leadIn(static_cast<double>(toZone[i]), step) : 1.0});
    }
}

EdgeMarks::EdgeMarks(const Track& track, const PitLane* pits, Ground* ground) : track_(track) {
    const std::vector<TrackSample>& samples = track.samples();
    const std::size_t n = samples.size();
    const auto edgeOf = [](const TrackSample& sample, double side) {
        return side * (sample.width / 2.0 - kEdgeInset);
    };
    const auto place = [&](const TrackSample& sample, double side, double across) {
        return seated(sample.position + sample.binormal * (edgeOf(sample, side) + across) +
                          sample.normal * kUnseatedLift,
                      ground, kEdgeLift);
    };
    for (std::size_t i = 0; i < n; i++) {
        const TrackSample& from = samples[i];
        const TrackSample& to = samples[(i + 1) % n];
        if (withoutRoad(track, from)) {
            corners_.resize(corners_.size() + kPieces);
            continue;
        }
        for (const double side : {-1.0, 1.0})
            for (const double half : {kCoreHalf, kGlowHalf})
                corners_.push_back({place(from, side, -half), place(from, side, half), place(to, side, -half),
                                    place(to, side, half)});
    }

    for (std::vector<bool>& side : drawn_)
        side.assign(n, true);
    if (pits == nullptr)
        return;
    std::vector<GroundPoint> joins;
    for (std::size_t k = 0; k < pits->px.size(); k++) {
        const double at = pits->cum[k];
        if ((at >= pits->leaveM && at <= pits->leaveM + kPitJoin) ||
            (at <= pits->rejoinM && at >= pits->rejoinM - kPitJoin))
            joins.push_back({pits->px[k], pits->pz[k]});
    }
    for (std::size_t i = 0; i < n; i++) {
        for (std::size_t side = 0; side < 2; side++) {
            const double off = edgeOf(samples[i], side == 0 ? -1.0 : 1.0);
            const double x = samples[i].position.x + samples[i].binormal.x * off;
            const double z = samples[i].position.z + samples[i].binormal.z * off;
            const bool meets = std::ranges::any_of(joins, [&](const GroundPoint& join) {
                const double dx = join.x - x;
                const double dz = join.z - z;
                return dx * dx + dz * dz < kPitGap * kPitGap;
            });
            if (meets)
                drawn_[side][i] = drawn_[side][(i + n - 1) % n] = false;
        }
    }
}

void EdgeMarks::add(std::vector<LinePiece>& out, const LineCar& car, const LineStyle& style) const {
    const std::vector<TrackSample>& samples = track_.samples();
    const Window window = shortWindow(track_, car.s, 6.0, js::min(180.0, metresAhead(style.length)));
    const Warned warned = warnedBy(style.warning);
    for (std::size_t k = 0; k < window.count; k++) {
        const std::size_t i = (window.start + k) % samples.size();
        const double offset = static_cast<double>(k) - static_cast<double>(window.behind);
        const double shown = fade(offset, static_cast<double>(window.ahead));
        if (shown <= 0.0 || withoutRoad(track_, samples[i]))
            continue;
        Colour colour{1.0, 1.0, 1.0};
        if (style.edgeColour == LineStyle::EdgeColour::Braking)
            colour = urgencyColour(offset >= -2.0 ? brakingUrgency(car.guide, track_.length(), car.s,
                                                                   car.speed, samples[i].s, warned.lead)
                                                  : car.guide.zones[i],
                                   LineStyle::Colour::Braking, warned);
        for (std::size_t p = 0; p < kPieces; p++) {
            if (!drawn_[p / 2][i])
                continue;
            // Its colour has its alpha already, and is multiplied by it again where it is added
            const double alpha = shown * (p % 2 == 0 ? kCoreAlpha : kGlowAlpha);
            out.push_back({corners_[i * kPieces + p],
                           coloured({colour[0] * alpha, colour[1] * alpha, colour[2] * alpha}, alpha)});
        }
    }
}

} // namespace lcd
