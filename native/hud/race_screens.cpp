#include "hud/race_screens.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "hud/hud_format.hpp"
#include "hud/race_feed.hpp"

#include <algorithm>
#include <cmath>

namespace lcd::hud {

namespace {

using Standing = RaceState::Standing;

const Standing* playerIn(const RaceState& race) {
    const auto me = std::ranges::find(race.order, true, &Standing::player);
    return me == race.order.end() ? nullptr : &*me;
}

} // namespace

std::string retroGap(const ListRow& row) {
    if (std::string pit = pitWord(row); !pit.empty())
        return pit;
    const double gap = row.gap.value_or(0.0);
    return row.player ? "0.0" : (gap > 0.0 ? "\u2212" : "+") + formatGap(std::abs(gap));
}

std::string blocksGap(const ListRow& row, GapsTo gaps, int leaderLap) {
    if (row.out)
        return "Out";
    if (row.finished)
        return "Finished";
    if (std::string pit = pitWord(row); !pit.empty())
        return pit;
    if (row.position == 1)
        return "Leader";
    const double gap = row.gap.value_or(0.0);
    const int down = leaderLap - row.lap;
    if (gaps == GapsTo::Leader && down >= 1 && gap > 60.0)
        return "+" + std::to_string(down) + (down == 1 ? " Lap" : " Laps");
    return "+" + js::toFixed(gap, 3);
}

Tone blocksSector(double ms, std::optional<double> best, std::optional<double> previous, bool alone) {
    // Half a millisecond is still the same time
    constexpr double kSame = 0.5;
    if (!best || *best == 0.0 || ms <= *best + kSame)
        return alone ? Tone::Best : Tone::Gain;
    if (!previous)
        return Tone::Caution;
    return ms > *previous + kSame ? Tone::Loss : Tone::Gain;
}

double blocksDelta(std::optional<double> seconds) {
    constexpr double kFull = 10.0;
    if (!seconds || !std::isfinite(*seconds))
        return 0.0;
    return js::pow(js::min(1.0, std::abs(*seconds) / kFull), 0.3);
}

std::optional<BlocksFlag> blocksFlag(const RaceState* race, const LimitsReading& limits, bool offTrack,
                                     bool lapInvalid, double lapTime,
                                     const std::function<std::string(std::size_t)>& code) {
    using Kind = BlocksFlag::Kind;
    // The notice over it says so already
    if (limits.pending && limits.pending->stage == LimitsReading::Pending::Stage::GiveBack)
        return {};
    if (race != nullptr) {
        if (race->phase == RaceState::Phase::Finished) {
            const Standing* me = playerIn(*race);
            if (me != nullptr && me->disqualified)
                return BlocksFlag{Kind::Wrong, "Disqualified"};
            if (me != nullptr && me->out)
                return BlocksFlag{Kind::Wrong, "Retired"};
            return BlocksFlag{Kind::Finished, "Race finished"};
        }
        if (race->safetyCar) {
            const double spare = race->safetyCar->spare;
            return BlocksFlag{spare < -0.5 ? Kind::Wrong : Kind::Yellow,
                              std::string(race->safetyCar->ending ? "VSC ending" : "VSC") + " \u00b7 " +
                                  (spare >= 0.0 ? "+" : "\u2212") + js::toFixed(std::abs(spare), 2) + "s"};
        }
        if (race->yellow != Yellow::None)
            return BlocksFlag{Kind::Yellow, race->yellow == Yellow::Double ? "Double yellow" : "Yellow flag"};
    }
    if (offTrack) {
        std::string text = "Off track";
        if (race != nullptr && limits.of > 0)
            text += " \u00b7 " + (limits.quarters ? js::toFixed(limits.points, 2) : js::text(limits.points)) +
                    "/" + std::to_string(limits.of);
        return BlocksFlag{Kind::Wrong, text};
    }
    constexpr double kTold = 6000.0;
    if ((limits.call && limits.call->kind == LimitsCall::Kind::LapDeleted) || (lapInvalid && lapTime < kTold))
        return BlocksFlag{Kind::Wrong, "Lap deleted"};
    if (race == nullptr)
        return {};
    if (race->blue)
        return BlocksFlag{Kind::Blue, race->blue->warned
                                          ? "Blue flag \u00b7 Yield now to " + code(race->blue->car)
                                          : "Blue flag \u00b7 Let " + code(race->blue->car) + " through"};
    if (finalLap(*race).player)
        return BlocksFlag{Kind::LastLap, "Last lap"};
    return {};
}

std::vector<std::size_t> grandPrixRows(std::size_t cars, std::optional<std::size_t> player) {
    constexpr std::size_t kRows = 6;
    std::vector<std::size_t> out;
    if (!player || *player < kRows) {
        for (std::size_t i = 0; i < std::min(cars, kRows); i++)
            out.push_back(i);
        return out;
    }
    const std::size_t first = *player + 1 < cars ? *player - 1 : *player - 2;
    return {0, 1, 2, first, first + 1, first + 2};
}

GrandPrixTyres grandPrixTyres(CompoundSlot slot) {
    switch (slot) {
    case CompoundSlot::Medium:
        return {'M', 0xeab308};
    case CompoundSlot::Hard:
        return {'H', 0xf8fafc};
    case CompoundSlot::Intermediate:
        return {'I', 0x22c55e};
    case CompoundSlot::Wet:
        return {'W', 0x38bdf8};
    case CompoundSlot::Soft:
        break;
    }
    return {'S', 0xef4444};
}

std::uint32_t grandPrixHeat(double celsius) {
    return celsius < 65.0 ? 0x38bdf8 : celsius <= 108.0 ? 0x22c55e : 0xef4444;
}

std::uint32_t grandPrixWear(double percent) {
    return percent < 35.0 ? 0x22c55e : percent < 65.0 ? 0xeab308 : 0xef4444;
}

std::string grandPrixGap(const RaceState& race, std::size_t at, GapsTo gaps) {
    const Standing& it = race.order[at];
    if (it.out)
        return "OUT";
    ListRow row{.finished = it.finished, .inPits = it.inPits};
    if (it.box)
        row.inBox = it.box->done;
    if (std::string pit = pitWord(row); !pit.empty())
        return pit;
    if (at == 0)
        return formatLapTime(it.best ? it.best : it.last);
    const double gap =
        gaps == GapsTo::Leader ? it.gap : it.interval.value_or(it.gap - race.order[at - 1].gap);
    return "+" + formatGap(gap, true);
}

} // namespace lcd::hud
