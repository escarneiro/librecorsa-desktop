#include "sim/driver_tuning.hpp"

#include "core/jsmath.hpp"
#include "sim/lap_ring.hpp"
#include "sim/own_line.hpp"
#include "sim/vehicle_parts.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace lcd {

namespace {

struct Anchor {
    double skill;
    SkillLevel level;
};
constexpr std::array kAnchors{
    Anchor{0.0, {0.94, 0.14, 0.965, 0.05, 0.5, 0.3, 1.0, 0.35, 0.3}},
    Anchor{35.0, {0.97, 0.06, 0.985, 0.03, 0.3, 0.1, 1.0, 0.15, 0.7}},
    Anchor{70.0, {1.0, 0.0, 1.0, 0.012, 0.1, 0.0, 1.0, 0.0, 1.0}},
    Anchor{100.0, {1.022, 0.0, 1.02, 0.0025, 0.015, 0.0, 0.65, -0.15, 1.4}},
};

/// Corners closer than this are one (m)
constexpr double kOneCorner = 40.0;
constexpr double kPiece = 400.0;

/// Nothing brakes worse than this (m/s²)
constexpr double kLeastBraking = 8.0;
/// How much of its speed a car that would fly over a crest gives up, at most: 8% for a driver of all caution
constexpr double kCrests = 0.08;
/// The road bends (1/m)
constexpr double kBend = 0.004;
/// Nobody is slower (m/s)
constexpr double kSlowest = 6.0;

} // namespace

SkillLevel skillLevel(double skill) {
    const double s = clamp(std::isfinite(skill) ? skill : kUsualSkill, 0.0, 100.0);
    std::size_t i = 0;
    while (i < kAnchors.size() - 2 && s > kAnchors[i + 1].skill)
        i++;
    const auto& [from, a] = kAnchors[i];
    const auto& [to, b] = kAnchors[i + 1];
    const double u = clamp((s - from) / (to - from), 0.0, 1.0);
    SkillLevel out;
    for (const auto of :
         {&SkillLevel::pace, &SkillLevel::brakeReserve, &SkillLevel::corners, &SkillLevel::lapSpread,
          &SkillLevel::brakeSpread, &SkillLevel::mistakes, &SkillLevel::field, &SkillLevel::caution, &SkillLevel::covering})
        out.*of = a.*of + (b.*of - a.*of) * u;
    return out;
}

bool LapSection::has(double s, double length) const {
    const double x = wrap(s, length);
    const double a = wrap(from, length);
    const double b = wrap(to, length);
    return a <= b ? x >= a && x < b : x >= a || x < b;
}

const RaceClass& raceClassOf(const CarData& car) {
    return drivenLine(car) == RacingLine::F1 ? kFormulaClass : kGtClass;
}

std::vector<LapSection> lapSections(const Track& track) {
    const double length = track.length();
    const std::size_t n = track.samples().size();
    const double step = length / static_cast<double>(n);
    std::map<int, LapSection> turns;
    for (std::size_t i = 0; i < n; i++) {
        const int turn = track.samples()[i].turn;
        if (turn == 0)
            continue;
        const double s = static_cast<double>(i) * step;
        turns.try_emplace(turn, LapSection{s, s + step}).first->second.to = s + step;
    }
    std::vector<LapSection> out;
    if (turns.size() < 2) {
        const double pieces = js::max(1.0, js::round(length / kPiece));
        for (double i = 0.0; i < pieces; i++)
            out.push_back({(i * length) / pieces, ((i + 1.0) * length) / pieces});
        return out;
    }
    std::vector<LapSection> sorted;
    for (const auto& [turn, range] : turns)
        sorted.push_back(range);
    std::ranges::stable_sort(sorted, {}, &LapSection::from);
    for (const LapSection& turn : sorted) {
        if (!out.empty() && turn.from - out.back().to < kOneCorner)
            out.back().to = turn.to;
        else
            out.push_back(turn);
    }
    // Each from the end of the one before
    double before = out.back().to - length;
    for (LapSection& section : out) {
        section.from = wrap(before, length);
        before = section.to;
    }
    return out;
}

BrakingBySpeed brakingOf(std::span<const float> speeds, double length) {
    BrakingBySpeed out{};
    const std::size_t n = speeds.size();
    const double step = length / static_cast<double>(n);
    for (std::size_t i = 0; i < n; i++) {
        const auto now = static_cast<double>(speeds[i]);
        const auto then = static_cast<double>(speeds[(i + 1) % n]);
        if (then >= now)
            continue;
        const double braking = (now * now - then * then) / (2.0 * step);
        float& most = out[std::min(out.size() - 1, static_cast<std::size_t>(js::max(0.0, std::floor(then))))];
        if (braking > static_cast<double>(most))
            most = static_cast<float>(braking);
    }
    // Never less at a higher speed: the air helps
    double most = kLeastBraking;
    for (float& braking : out) {
        most = js::max(most, static_cast<double>(braking));
        braking = static_cast<float>(most);
    }
    return out;
}

std::vector<double> targetSpeeds(std::span<const float> own, const Track& track,
                                 const std::function<SpeedChange(double)>& change,
                                 const BrakingBySpeed& braking, double crests) {
    const double overCrests = kCrests * crests;
    const std::size_t n = own.size();
    const double step = track.length() / static_cast<double>(n);
    std::vector<double> out(n);
    std::vector<float> reserve(n);
    for (std::size_t i = 0; i < n; i++) {
        const double s = static_cast<double>(i) * step;
        const SpeedChange here = change(s);
        const auto speed = static_cast<double>(own[i]);
        const TrackSample road = track.sampleAt(s);
        // Out of a corner it accelerates as it can
        const bool held =
            static_cast<double>(own[(i + 1) % n]) <= speed + 0.05 || std::abs(road.curvature) > kBend;
        double wanted = held ? speed * here.corners : speed;
        if (road.verticalCurvature < 0.0)
            wanted *= 1.0 - overCrests *
                                clamp((-road.verticalCurvature * speed * speed) / (2.0 * kGravity), 0.0, 1.0);
        out[i] = js::max(kSlowest, wanted);
        reserve[i] = static_cast<float>(clamp(here.brakeReserve, 0.0, 0.9));
    }
    // Twice round, so that it also brakes over the start line
    for (std::size_t k = 2 * n; k-- > 0;) {
        const std::size_t i = k % n;
        const double then = out[(i + 1) % n];
        const double used = 1.0 - js::max(0.0, static_cast<double>(reserve[i]));
        const auto at =
            std::min(braking.size() - 1, static_cast<std::size_t>(js::max(0.0, std::floor(then))));
        const double slowing = used * static_cast<double>(braking[at]);
        const double most = std::sqrt(then * then + 2.0 * slowing * step);
        if (most < out[i])
            out[i] = most;
    }
    return out;
}

} // namespace lcd
