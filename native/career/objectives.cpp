#include "career/objectives.hpp"

#include "core/jsmath.hpp"
#include "core/seeded_chance.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace lcd::career {

namespace {

using Kind = Objective::Kind;

double tenths(double x) {
    return js::round(x * 10.0) / 10.0;
}

double targetOf(Kind kind, int grid, int rounds, bool last, int laps) {
    switch (kind) {
    case Kind::PoleThreat:
        return grid >= 10 ? 3.0 : 2.0;
    case Kind::QualifyPro:
        return std::max(2.0, tenths(grid * 0.45));
    case Kind::PodiumThreat:
        return last ? 2.0 : 3.0;
    case Kind::Consistent:
        return std::max(2.0, tenths(grid * 0.4));
    case Kind::CleanRacer:
        return std::max(1.0, std::ceil(rounds * 0.6));
    case Kind::LeadTheCharge:
        return std::max(2.0, js::round(laps * 0.2));
    case Kind::PutInTheWork:
        return 90.0;
    case Kind::FastestLap:
        break;
    }
    return 1.0;
}

} // namespace

std::vector<Objective> drawObjectives(std::uint32_t seed, int grid, int rounds, bool last, bool qualifying,
                                      int laps) {
    SeededChance chance(seed);
    std::vector<std::array<Kind, 2>> skills;
    if (qualifying)
        skills.push_back({Kind::PoleThreat, Kind::QualifyPro});
    skills.push_back({Kind::PodiumThreat, Kind::Consistent});
    skills.push_back({Kind::FastestLap, Kind::LeadTheCharge});
    skills.push_back({Kind::CleanRacer, Kind::PutInTheWork});
    std::vector<Objective> out;
    while (out.size() < 3) {
        const auto at =
            skills.begin() + static_cast<std::ptrdiff_t>(chance() * static_cast<double>(skills.size()));
        const Kind kind = (*at)[chance() < 0.5 ? 0 : 1];
        skills.erase(at);
        out.push_back({kind, targetOf(kind, grid, rounds, last, laps)});
    }
    return out;
}

ObjectiveProgress progressOf(const Objective& objective, const Season& season) {
    std::vector<const RoundResult*> raced;
    for (const std::optional<RoundResult>& round : season.rounds)
        if (round)
            raced.push_back(&*round);
    const double n = static_cast<double>(raced.size());
    const double total = std::max(1.0, static_cast<double>(season.rounds.size()));
    const double left = static_cast<double>(season.rounds.size()) - n;
    const auto sum = [&](auto&& of) {
        return std::accumulate(raced.begin(), raced.end(), 0.0,
                               [&](double a, const RoundResult* r) { return a + of(*r); });
    };
    /// The best place, once
    const auto once = [&](auto&& of) {
        ObjectiveProgress out;
        for (const RoundResult* r : raced)
            out.value = std::min(out.value.value_or(1e9), static_cast<double>(of(*r)));
        out.done = out.value && *out.value <= objective.target;
        out.failed = left == 0.0 && !out.done;
        return out;
    };
    const auto mean = [&](auto&& of) {
        ObjectiveProgress out;
        if (raced.empty())
            return ObjectiveProgress{.failed = left == 0.0};
        const double places = sum(of);
        out.value = tenths(places / n);
        const bool within = *out.value <= objective.target;
        out.done = left == 0.0 && within;
        // Not even first places in all that is left would do
        out.failed = (left == 0.0 && !out.done) || tenths((places + left) / total) > objective.target;
        out.onPace = !out.done && !out.failed && within;
        return out;
    };
    const auto count = [&](double value) {
        ObjectiveProgress out;
        out.value = value;
        out.done = value >= objective.target;
        out.failed = left == 0.0 && !out.done;
        out.onPace = !out.done && n > 0.0 && (value / n) * total >= objective.target;
        return out;
    };
    switch (objective.kind) {
    case Kind::PoleThreat:
        return once([](const RoundResult& r) { return r.grid; });
    case Kind::PodiumThreat:
        return once([](const RoundResult& r) { return r.out ? 99 : r.place; });
    case Kind::QualifyPro:
        return mean([](const RoundResult& r) { return r.grid; });
    case Kind::Consistent:
        return mean([&](const RoundResult& r) { return r.out ? season.race.grid : r.place; });
    case Kind::CleanRacer: {
        ObjectiveProgress out =
            count(sum([](const RoundResult& r) { return !r.out && r.penalty <= 0.0 ? 1 : 0; }));
        out.failed = *out.value + left < objective.target;
        return out;
    }
    case Kind::LeadTheCharge:
        return count(sum([](const RoundResult& r) { return r.lapsLed; }));
    case Kind::PutInTheWork: {
        const double laps = sum([](const RoundResult& r) { return r.laps; });
        ObjectiveProgress out;
        if (laps != 0.0)
            out.value = js::round((sum([](const RoundResult& r) { return r.lapsDone; }) / laps) * 100.0);
        const bool enough = out.value && *out.value >= objective.target;
        out.done = left == 0.0 && enough;
        out.failed = left == 0.0 && !out.done;
        out.onPace = left > 0.0 && enough;
        return out;
    }
    case Kind::FastestLap:
        return count(sum([](const RoundResult& r) { return r.fastestLap ? 1 : 0; }));
    }
    return {};
}

int objectivesDone(const Season& season) {
    return static_cast<int>(std::ranges::count_if(
        season.objectives, [&](const Objective& o) { return progressOf(o, season).done; }));
}

} // namespace lcd::career
