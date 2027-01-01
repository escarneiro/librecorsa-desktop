#include "hud/acc_like.hpp"

#include "core/js_text.hpp"
#include "core/jsmath.hpp"
#include "hud/field_rows.hpp"
#include "hud/hud_format.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <ranges>

namespace lcd::hud {

namespace {

using Phase = RaceState::Phase;
using Standing = RaceState::Standing;
using Kind = BannerItem::Kind;
using ItemTone = BannerItem::Tone;

constexpr double kUsualLap = 95000.0;
constexpr double kFeetPerMetre = 3.280839895;

// Its parts before their scale (px): the plate over the list, the tyres beside the instruments, the menu over
// the damage, the wheel's force, the session's bar and the banner under it, the radar
constexpr double kLeftWidth = 340.0;
constexpr double kLeftHeight = 386.0;
constexpr double kRowWidth = 708.0;
constexpr double kRowHeight = 230.0;
constexpr double kStackHeight = 120.0;
constexpr double kForceHeight = 94.0;
constexpr double kTopHeight = 72.0;
constexpr double kSessionHeight = 30.0;
constexpr double kBannerHeight = 34.0;
constexpr double kTopGap = 8.0;
constexpr double kBannerLeast = 240.0;
constexpr double kRadarWidth = 170.0;
constexpr double kRadarHeight = 234.0;
constexpr double kRadarGap = 14.0;
constexpr double kGap = 12.0;

AccRow rowOf(const RaceState& race, const Standing& it, double gap, int laps, bool inPits) {
    return {.used = true,
            .car = it.car,
            .player = it.player,
            .position = static_cast<int>(&it - race.order.data()) + 1,
            .gap = gap,
            .laps = laps,
            .inPits = it.inPits || (it.player && inPits)};
}

} // namespace

std::vector<AccRow> accRoad(const RaceState& race, double lapLength, std::optional<double> lap, bool inPits,
                            std::size_t each) {
    std::vector<AccRow> out(each * 2 + 1);
    const auto me = std::ranges::find(race.order, true, &Standing::player);
    if (me == race.order.end())
        return out;
    const double seconds = (lap && *lap > 0.0 ? *lap : kUsualLap) / 1000.0;
    std::vector<AccRow> ahead;
    std::vector<AccRow> behind;
    for (const Standing& it : race.order) {
        if (it.player || it.out || it.finished || it.disqualified)
            continue;
        double distance = std::fmod(it.s - me->s, lapLength);
        if (distance > lapLength / 2.0)
            distance -= lapLength;
        if (distance <= -lapLength / 2.0)
            distance += lapLength;
        const double gap = distance / lapLength * seconds;
        const double laps = js::round((it.distance - me->distance - distance) / lapLength);
        (gap > 0.0 ? ahead : behind).push_back(rowOf(race, it, gap, static_cast<int>(laps), false));
    }
    const auto away = [](const AccRow& row) { return std::abs(row.gap); };
    std::ranges::stable_sort(ahead, {}, away);
    std::ranges::stable_sort(behind, {}, away);
    out[each] = rowOf(race, *me, 0.0, 0, inPits);
    for (std::size_t i = 0; i < std::min(each, ahead.size()); i++)
        out[each - 1 - i] = ahead[i];
    for (std::size_t i = 0; i < std::min(each, behind.size()); i++)
        out[each + 1 + i] = behind[i];
    return out;
}

std::vector<AccRow> accOrder(const RaceState& race, GapsTo gaps, bool inPits, std::size_t rows) {
    std::vector<AccRow> out(rows);
    const auto me = std::ranges::find(race.order, true, &Standing::player);
    const std::size_t mine = me == race.order.end() ? 0 : static_cast<std::size_t>(me - race.order.begin());
    std::size_t line = 0;
    for (const std::size_t at : leadersAndPlayer(race.order.size(), mine, rows)) {
        const Standing& it = race.order[at];
        const double gap = it.player ? 0.0 : gaps == GapsTo::Leader ? it.gap : it.interval.value_or(0.0);
        out[line++] = rowOf(race, it, gap, 0, inPits);
    }
    return out;
}

std::string accGap(double gap, bool road) {
    const double tenths = js::round(gap * 10.0);
    const double value = std::abs(tenths) / 10.0;
    const std::string body = js::toFixed(value, value >= 100.0 ? 0 : 1);
    return road && tenths != 0.0 ? (tenths > 0.0 ? "+" : "\u2212") + body : body;
}

int GapRates::update(std::size_t car, double gap, int laps, double nowMs) {
    constexpr double kWindow = 1000.0;
    /// Seconds a second
    constexpr double kHolds = 0.02;
    const int side = gap > 0.0 ? 1 : gap < 0.0 ? -1 : 0;
    const double size = std::abs(gap);
    const auto [it, fresh] = cars_.try_emplace(car, Seen{size, nowMs, side, laps});
    Seen& seen = it->second;
    if (fresh)
        return 0;
    const double passed = nowMs - seen.at;
    if (seen.side != side || seen.laps != laps || passed > kWindow * 5.0 || passed < 0.0) {
        seen = {size, nowMs, side, laps};
        return 0;
    }
    if (passed >= kWindow) {
        const double rate = (size - seen.gap) / (passed / 1000.0);
        seen.grows = rate < -kHolds ? -1 : rate > kHolds ? 1 : 0;
        seen.gap = size;
        seen.at = nowMs;
    }
    // A car ahead that comes nearer is good, and one behind that falls back
    return -seen.grows * side;
}

AccFuel accFuel(double fuel, std::optional<double> perLap, const RaceState* race, double progress) {
    AccFuel out;
    if (!perLap || !(*perLap > 0.01) || !(fuel >= 0.0))
        return out;
    out.laps = fuel / *perLap;
    if (race != nullptr && race->phase == Phase::Racing && race->laps && *race->laps != 0) {
        const double done = race->lap - 1 + js::min(1.0, js::max(0.0, progress));
        out.margin = *out.laps - js::max(0.0, *race->laps - done);
    }
    out.low = out.margin ? *out.margin < 0.0 : *out.laps < 1.0;
    return out;
}

std::vector<BannerItem> bannerItems(const BannerNews& news) {
    using Stage = LimitsReading::Pending::Stage;
    using Call = LimitsCall::Kind;
    std::vector<BannerItem> out;
    const RaceState* race = news.race;
    if (race != nullptr && race->phase == Phase::Finished)
        return out;
    const auto lasts = [&out](Kind kind, ItemTone tone, int priority) {
        out.push_back({.kind = kind, .tone = tone, .lasts = true, .priority = priority});
    };
    const auto& pending = news.limits.pending;
    const Stage stage = pending ? pending->stage : Stage::Off;
    if (stage == Stage::GiveBack || (race != nullptr && race->owed))
        lasts(Kind::GiveBack, ItemTone::Caution, 100);
    if (const auto& call = news.limits.call) {
        const bool bad = call->kind == Call::Penalty || call->kind == Call::Disqualified;
        const ItemTone tone = bad || call->kind == Call::LapDeleted ? ItemTone::Loss
                              : call->kind == Call::Cleared         ? ItemTone::Gain
                              : call->kind == Call::NoAdvantage     ? ItemTone::Neutral
                                                                    : ItemTone::Caution;
        out.push_back({.kind = Kind::Limits,
                       .tone = tone,
                       .priority = bad ? 90 : 70,
                       .id = news.limitsId,
                       .limits = call});
    }
    if (stage != Stage::GiveBack && (news.offTrack || pending))
        lasts(Kind::Review, ItemTone::Caution, 65);
    if (race != nullptr) {
        if (race->safetyCar)
            lasts(Kind::SafetyCar, ItemTone::Caution, 80);
        if (race->blue)
            lasts(race->blue->warned ? Kind::BlueWarned : Kind::Blue,
                  race->blue->warned ? ItemTone::Loss : ItemTone::Info, race->blue->warned ? 85 : 48);
        if (race->yellow == Yellow::Double)
            lasts(Kind::DoubleYellow, ItemTone::Caution, 47);
        else if (race->yellow == Yellow::Single)
            lasts(Kind::Yellow, ItemTone::Caution, 46);
        for (const RaceCall& call : race->calls) {
            using Said = RaceCall::Kind;
            const bool bad = call.kind == Said::Penalty || call.kind == Said::Out ||
                             call.kind == Said::Disqualified || call.kind == Said::Removed ||
                             call.kind == Said::DriveThrough || call.kind == Said::StopGo;
            const bool urgent =
                call.kind == Said::Warning || call.kind == Said::Investigation || call.kind == Said::ToPits;
            const bool plain = call.kind == Said::NoAction || call.kind == Said::Served ||
                               call.kind == Said::Rescinded || call.kind == Said::Message ||
                               call.kind == Said::Ghosted;
            const ItemTone tone = bad                        ? ItemTone::Loss
                                  : call.kind == Said::Green ? ItemTone::Gain
                                  : plain                    ? ItemTone::Neutral
                                                             : ItemTone::Caution;
            out.push_back({.kind = Kind::Call,
                           .tone = tone,
                           .priority = bad      ? 90
                                       : urgent ? 70
                                                : 60,
                           .id = call.id,
                           .call = call});
        }
    }
    if (news.pit != nullptr) {
        if (news.pit->phase == PitPhase::Approach)
            lasts(Kind::Box, ItemTone::Caution, 40);
        const int stops = news.pit->required - news.pit->stops;
        if (stops > 0 && news.pit->phase == PitPhase::Track && race != nullptr &&
            race->phase == Phase::Racing) {
            const bool urgent = race->laps && *race->laps != 0 && *race->laps - race->lap <= 1;
            lasts(Kind::Stop, urgent ? ItemTone::Caution : ItemTone::Neutral, urgent ? 42 : 20);
            out.back().stops = stops;
            out.back().urgent = urgent;
        }
    }
    return out;
}

BannerQueue::View BannerQueue::update(double nowMs, std::span<const BannerItem> items) {
    /// So many are remembered as told
    constexpr std::size_t kKept = 64;
    for (const BannerItem& item : items) {
        const Key key{item.kind, item.id};
        if (item.lasts || !seen_.insert(key).second)
            continue;
        order_.push_back(key);
        if (order_.size() > kKept) {
            seen_.erase(order_.front());
            order_.pop_front();
        }
        auto at = queue_.end();
        while (at != queue_.begin() && !std::prev(at)->shownAt &&
               std::prev(at)->item.priority < item.priority)
            --at;
        queue_.insert(at, Queued{.item = item, .since = nowMs});
    }
    std::erase_if(queue_, [nowMs](const Queued& q) {
        return q.shownAt ? nowMs - *q.shownAt >= kHeld : nowMs - q.since >= kStale;
    });
    const BannerItem* lasting = nullptr;
    for (const BannerItem& item : items)
        if (item.lasts && (lasting == nullptr || item.priority > lasting->priority))
            lasting = &item;
    View out;
    if (lasting != nullptr)
        out.item = *lasting;
    out.waiting = queue_.size();
    if (!queue_.empty() && (lasting == nullptr || queue_.front().item.priority >= lasting->priority)) {
        if (!queue_.front().shownAt)
            queue_.front().shownAt = nowMs;
        out.item = queue_.front().item;
        out.waiting--;
    }
    return out;
}

BannerLine bannerLine(const BannerItem& item, const BannerNews& news, SpeedUnit unit,
                      const std::string& limiterKey, const std::function<std::string(std::size_t)>& nameOf) {
    BannerLine out;
    out.tone = item.tone;
    const RaceState* race = news.race;
    const bool miles = unit == SpeedUnit::Mph;
    const auto speed = [&](double kmh) { return js::toFixed(js::round(miles ? kmh / kKmhPerMph : kmh), 0); };
    switch (item.kind) {
    case Kind::GiveBack: {
        std::optional<PassOwed> owed;
        if (race != nullptr && race->owed)
            owed = {*race->owed, nameOf(race->owed->car)};
        const auto notice = limitsNotice(news.limits, false, race != nullptr, RaceMessages::All, owed);
        if (!notice || notice->kind != LimitsNotice::Kind::GiveBack)
            break;
        if (notice->passed == Yellow::None)
            out.icon = notice->place ? "overtake" : "trackLimits";
        else
            out.flag = notice->passed == Yellow::Double ? "doubleYellow" : "yellow";
        out.tag = notice->badge;
        out.text = notice->text;
        out.number = notice->left;
        out.numberTone = 0;
        out.bar = notice->progress;
        break;
    }
    case Kind::SafetyCar: {
        out.flag = "doubleYellow";
        if (race == nullptr || !race->safetyCar)
            break;
        const SafetyCarPlate plate = safetyCarPlate(*race->safetyCar);
        if (plate.danger)
            out.tone = ItemTone::Loss;
        out.tag = plate.word;
        out.text = plate.cue;
        out.number = plate.spare.substr(0, plate.spare.size() - 1);
        out.numberTone = plate.tooFast ? -1 : 1;
        break;
    }
    case Kind::BlueWarned:
    case Kind::Blue:
    case Kind::Yellow:
    case Kind::DoubleYellow: {
        const bool blue = item.kind == Kind::Blue || item.kind == Kind::BlueWarned;
        out.flag = blue ? "blue" : item.kind == Kind::DoubleYellow ? "doubleYellow" : "yellow";
        out.tag = blue ? "Blue" : item.kind == Kind::DoubleYellow ? "Double yellow" : "Yellow";
        if (race != nullptr)
            if (const auto chip = flagChip(blue ? Yellow::None : race->yellow,
                                           blue ? race->blue : std::nullopt, RaceMessages::All, nameOf))
                out.text = chip->text;
        break;
    }
    case Kind::Limits: {
        using Call = LimitsCall::Kind;
        const Call kind = item.limits->kind;
        if (kind == Call::FinalWarning || kind == Call::Disqualified)
            out.flag = kind == Call::Disqualified ? "black" : "blackWhite";
        else
            out.icon = kind == Call::Warning      ? "warning"
                       : kind == Call::Penalty    ? "penalty"
                       : kind == Call::LapDeleted ? "trackLimits"
                       : kind == Call::Cleared    ? "success"
                                                  : "info";
        out.tag = limitsWord(kind);
        out.text = item.limits->text;
        out.detail = item.limits->detail;
        if (kind == Call::Warning || kind == Call::FinalWarning || kind == Call::Penalty)
            out.meter = limitsMeter(news.limits, race != nullptr);
        break;
    }
    case Kind::Review:
        out.icon = "trackLimits";
        out.tag = "Track limits";
        out.text = news.offTrack ? "Off track" : "Under review";
        out.meter = limitsMeter(news.limits, race != nullptr);
        break;
    case Kind::Call: {
        using Said = RaceCall::Kind;
        const RaceCall& call = *item.call;
        const bool player = race != nullptr && std::ranges::any_of(race->order, [&](const Standing& it) {
                                return it.player && it.car == call.car;
                            });
        const RaceCallText words = raceCallText(call, player, nameOf);
        out.text = words.text;
        out.detail = words.detail;
        switch (call.kind) {
        case Said::Investigation:
            out.icon = "search";
            out.tag = "Investigation";
            break;
        case Said::Penalty:
            out.icon = "penalty";
            out.tag = "Penalty";
            break;
        case Said::Note:
            out.icon = "info";
            out.tag = "Race";
            break;
        case Said::Warning:
            out.icon = "warning";
            out.tag = "Warning";
            break;
        case Said::NoAction:
            out.icon = "info";
            out.tag = "No action";
            break;
        case Said::Disqualified:
        case Said::Removed:
            out.icon = "penalty";
            out.tag = "Out";
            break;
        case Said::ToPits:
        case Said::DriveThrough:
        case Said::StopGo:
            out.icon = "pitLane";
            out.tag = call.kind == Said::ToPits ? "Warning" : "Penalty";
            break;
        case Said::Served:
        case Said::Rescinded:
        case Said::Message:
        case Said::Ghosted:
            out.icon = "info";
            out.tag = "Race";
            break;
        case Said::Out:
            out.icon = "damage";
            out.tag = "Out";
            break;
        case Said::Flag:
            out.flag = flagNameOf(call.flag);
            out.tag = out.flag == "red" ? "Red" : out.flag == "chequered" ? "Finish" : "Yellow";
            break;
        case Said::Green:
            out.flag = "green";
            out.tag = "Green";
            break;
        }
        break;
    }
    case Kind::Box: {
        out.icon = "pitLane";
        out.tag = "Box";
        if (news.pit == nullptr)
            break;
        const PitReading& pit = *news.pit;
        const std::string limit = speed(pit.limitKmh) + " " + speedUnit(unit);
        if (pit.toEntry) {
            const double ahead =
                js::round((miles ? *pit.toEntry * kFeetPerMetre : *pit.toEntry) / 10.0) * 10.0;
            out.text = std::string("Pit entry on the ") + (pit.entryOnRight ? "right" : "left");
            if (ahead > 0.0)
                out.text += " · " + js::text(ahead) + (miles ? " ft" : " m");
            out.number = limit;
        } else {
            out.text = "Pit entry · limit " + limit;
        }
        if (!limiterKey.empty())
            out.detail = "Limiter: " + limiterKey;
        break;
    }
    case Kind::Stop:
        out.icon = "pitLane";
        if (news.pit != nullptr)
            out.tag = "Pit " + js::text(news.pit->stops) + "/" + js::text(news.pit->required);
        out.text =
            "Box · " + std::to_string(item.stops) + (item.stops == 1 ? " stop" : " stops") + " required";
        break;
    }
    return out;
}

HeatBand tyreBand(double celsius, const std::array<double, 2>& window) {
    if (!(celsius >= window[0]))
        return HeatBand::Cold;
    return celsius <= window[1]          ? HeatBand::Right
           : celsius <= window[1] + 10.0 ? HeatBand::Warm
                                         : HeatBand::Hot;
}

HeatBand brakeBand(double celsius) {
    if (!(celsius >= 300.0))
        return HeatBand::Cold;
    return celsius <= 850.0 ? HeatBand::Right : celsius <= 950.0 ? HeatBand::Warm : HeatBand::Hot;
}

HeatBand pressureBand(double psi, double best) {
    if (!std::isfinite(best))
        return HeatBand::Right;
    const double over = psi - best;
    if (over < -0.5)
        return HeatBand::Cold;
    return over <= 0.5 ? HeatBand::Right : over <= 1.5 ? HeatBand::Warm : HeatBand::Hot;
}

HeatBand wearBand(double worn) {
    return !(worn < 75.0) ? HeatBand::Hot : worn < 50.0 ? HeatBand::Right : HeatBand::Warm;
}

double accTopEnd(const AccShown& shown) {
    /// The notices begin so far down by themselves
    constexpr double kNotices = 16.0;
    const double group = (shown.session ? kSessionHeight : 0.0) +
                         (shown.session && shown.banner ? kTopGap : 0.0) +
                         (shown.banner ? kBannerHeight : 0.0);
    return group > 0.0 ? group + kNotices + kTopGap : 0.0;
}

double accEdge(double width) {
    return js::min(32.0, js::max(14.0, width * 0.0167));
}

std::optional<double> accRadarLift(double width, double rowScale, double radarScale) {
    if (width - accEdge(width) - kRowWidth * rowScale >=
        width / 2.0 + kRadarWidth * radarScale / 2.0 + kRadarGap)
        return std::nullopt;
    return js::round((kRowHeight + kRadarGap) * rowScale + kRadarHeight * radarScale / 2.0);
}

double accFit(double size, double width, double height, const AccShown& shown) {
    /// Smaller, its words couldn't be read
    constexpr double kLeast = 0.9;
    if (!(width > 0.0) || !(height > 0.0))
        return size;
    const double edge = accEdge(width);
    // The plate and the list, beside the tyres and the instruments or over them
    double fit = js::max((width - 2.0 * edge - kGap) / (kLeftWidth + kRowWidth),
                         (height - 2.0 * edge - kGap) / (kLeftHeight + kRowHeight));
    fit = js::min(fit, (height - 2.0 * edge - kGap) /
                           (kLeftHeight + kStackHeight + (shown.force ? kForceHeight : 0.0)));
    fit = js::min(fit, (width / 2.0 - edge - kGap) / (kLeftWidth + kBannerLeast / 2.0));
    if (shown.radar > 0.0) {
        const double wide = kRadarWidth * shown.radar;
        const double high = kRadarHeight * shown.radar;
        const double underTop = (height / 2.0 - edge - kRadarGap) / (kTopHeight + high / 2.0);
        const double besideRow = (width / 2.0 - edge - kRadarGap) / (kRowWidth + wide / 2.0);
        const double overRow = (height / 2.0 - edge) / (high / 2.0 + kRowHeight + kRadarGap);
        const double lifted =
            (height - 2.0 * edge - kRadarGap) / (kTopHeight + high + kRowHeight + kRadarGap);
        const double besideLeft = (width / 2.0 - edge - kGap) / (kLeftWidth + wide / 2.0);
        fit = js::min(fit,
                      js::min(underTop, js::min(js::max(besideRow, js::max(overRow, lifted)), besideLeft)));
    }
    return js::min(size, js::max(kLeast, fit));
}

} // namespace lcd::hud
