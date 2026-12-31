#include "net/race_grid.hpp"

#include "core/jsmath.hpp"
#include "net/checks.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

// Ported from the web version's src/lib/net/wire.ts (sortQualifyingTimes, buildRaceGrid,
// VEHICLE_CLASS_BY_MODEL, startTypeForClass, isVehicleAllowed)

namespace lcd::net {

namespace {

constexpr std::array<std::pair<std::string_view, std::string_view>, 30> kClasses{
    {{"lc26", "f1"},
     {"lc25", "f1"},
     {"f12026-car", "f1"},
     {"amg-gt3", "gt3"},
     {"lc-gt3", "gt3"},
     {"bmw-m6-gt3", "gt3"},
     {"mx5-gt4", "gt3"},
     {"aston-vantage-gte", "gt3"},
     {"porsche-911-rsr", "gt3"},
     {"ferrari-488-gte", "gt3"},
     {"nissan-gtr-gt1", "gt3"},
     {"liana", "road"},
     {"mtr-496r", "proto"},
     {"zonda-c12r", "proto"},
     {"ligier-jsp4", "proto"},
     {"audi-r8-hit", "hypercar"},
     {"oreca-07", "proto"},
     {"vanwall-680", "hypercar"},
     {"lc-lmdh", "hypercar"},
     {"nissan-r33-jgtc", "classic"},
     {"nissan-r32-jtcc", "classic"},
     {"bmw-m1-procar", "classic"},
     {"vw-scirocco-gtx", "road"},
     {"chaparral-2d", "classic"},
     {"chaparral-2d-67", "classic"},
     {"porsche-934-rsr", "classic"},
     {"copa-montana", "stock"},
     {"f1-2007", "f1"},
     {"cat04", "fs"},
     {"ka100", "road"}}};

std::vector<std::string> peersOf(const std::vector<QualifyingTime>& times) {
    std::vector<std::string> out;
    for (const QualifyingTime& time : times)
        out.push_back(time.peer);
    return out;
}

} // namespace

std::vector<QualifyingTime> classified(const std::vector<std::string>& peers, const BestLaps& laps) {
    std::vector<QualifyingTime> out;
    for (const std::string& peer : peers) {
        const auto found = laps.find(peer);
        const std::optional<double> lap = found != laps.end() ? found->second : std::nullopt;
        out.push_back(
            {peer, lap && std::isfinite(*lap) && *lap > 0.0 ? std::optional(js::round(*lap)) : std::nullopt});
    }
    std::ranges::stable_sort(out, [](const QualifyingTime& a, const QualifyingTime& b) {
        return a.lap && (!b.lap || *a.lap < *b.lap);
    });
    return out;
}

std::vector<std::string> raceGrid(const std::vector<std::string>& peers, GridOrder order,
                                  const std::optional<BestLaps>& laps, bool afterQualifying,
                                  const std::function<double()>& chance) {
    std::vector<std::string> out;
    for (const std::string& peer : peers)
        if (!holds(out, peer))
            out.push_back(peer);
    if (afterQualifying)
        return peersOf(classified(out, laps.value_or(BestLaps())));
    if (order == GridOrder::Random) {
        for (std::size_t i = out.size(); i-- > 1;) {
            const double at = js::max(0.0, js::min(0.999999999999, chance())) * static_cast<double>(i + 1);
            std::swap(out[i], out[static_cast<std::size_t>(at)]);
        }
        return out;
    }
    if (!laps) {
        if (order == GridOrder::Reverse)
            std::ranges::reverse(out);
        return out;
    }
    std::vector<QualifyingTime> times = classified(out, *laps);
    // Those without a lap stay at the back
    if (order == GridOrder::Reverse)
        std::reverse(times.begin(),
                     std::ranges::find_if(times, [](const QualifyingTime& t) { return !t.lap; }));
    return peersOf(times);
}

StartKind startOfClass(std::string_view carClass) {
    return holds(std::array<std::string_view, 4>{"gt3", "hypercar", "proto", "stock"}, carClass)
               ? StartKind::Rolling
               : StartKind::Standing;
}

std::string_view classOfVehicle(std::string_view vehicle) {
    const auto found =
        std::ranges::find(kClasses, vehicle, &std::pair<std::string_view, std::string_view>::first);
    return found != kClasses.end() ? found->second : std::string_view();
}

bool CarRule::allows(const std::optional<std::string>& car, bool unsaid) const {
    if (!restricts())
        return true;
    if (!car)
        return unsaid;
    return vehicle ? *car == *vehicle : classOfVehicle(*car) == carClass;
}

} // namespace lcd::net
