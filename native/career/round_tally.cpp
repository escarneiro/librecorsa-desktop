#include "career/round_tally.hpp"

#include <algorithm>
#include <array>
#include <limits>
#include <numeric>

namespace lcd::career {

namespace {

/// Of its own median: a lap over it is a spin or traffic
constexpr double kSlow = 1.07;

/// Not the driver's doing on the road, or counted by the strikes
constexpr std::array<std::string_view, 3> kNoIncidents{"pit_stop_missed", "compound_rule_missed",
                                                       "track_limits"};
constexpr std::array<std::string_view, 3> kUnclean{"collision", "contact_warning", "pit_speeding"};

std::set<int> uncleanLaps(std::span<const RaceView::Call> calls, const LapMarks& marks) {
    std::set<int> out(marks.strikes.begin(), marks.strikes.end());
    out.insert(marks.off.begin(), marks.off.end());
    out.insert(marks.autopilot.begin(), marks.autopilot.end());
    for (const RaceView::Call& call : calls)
        if (std::ranges::find(kUnclean, call.reason) != kUnclean.end())
            out.insert(call.lap);
    return out;
}

int cleanOf(int laps, const std::set<int>& unclean) {
    int out = 0;
    for (int lap = 1; lap <= laps; lap++)
        out += unclean.contains(lap) ? 0 : 1;
    return out;
}

int incidentsOf(std::span<const RaceView::Call> calls, const LapMarks& marks) {
    return static_cast<int>(marks.strikes.size()) +
           static_cast<int>(std::ranges::count_if(calls, [](const RaceView::Call& call) {
               return std::ranges::find(kNoIncidents, call.reason) == kNoIncidents.end();
           }));
}

} // namespace

void RoundTally::restart() {
    const std::optional<int> realism = realism_;
    *this = {};
    realism_ = realism;
}

void RoundTally::seeRealism(int realism) {
    if (!flag_)
        realism_ = std::min(realism, realism_.value_or(realism));
}

void RoundTally::see(const RaceView& race, int realism, int laps) {
    seeRealism(realism);
    if (race.phase == RaceView::Phase::Lights) {
        restart();
        return;
    }
    const auto fill = [&](int upTo) {
        if (std::ssize(places_) < upTo)
            places_.resize(static_cast<std::size_t>(upTo), race.place);
    };
    // A lap is led by who is in front as it ends
    if (race.phase == RaceView::Phase::Racing && race.lap > lap_) {
        if (lap_ > 0) {
            led_ += race.place == 1 ? 1 : 0;
            fill(race.lap - 1);
        }
        lap_ = race.lap;
    }
    const int total = race.laps.value_or(laps);
    const auto me = std::ranges::find_if(race.results, &RaceView::Result::player);
    if (race.phase == RaceView::Phase::Finished && !flag_ && lap_ > 0 && lap_ <= total &&
        me != race.results.end()) {
        flag_ = true;
        led_ += race.place == 1 ? 1 : 0;
        if (!me->out)
            fill(std::max(lap_, me->laps.value_or(0)));
        lap_ = total + 1;
    }
    seeCars(race);
}

void RoundTally::seeCars(const RaceView& race) {
    for (const RaceView::Car& now : race.cars) {
        const auto added =
            now.player ? others_.end() : others_.try_emplace(now.code, Laps{.lap = now.lap}).first;
        if (now.player && !playerSeen_) {
            playerSeen_ = true;
            player_.lap = now.lap;
        }
        Laps& car = now.player ? player_ : added->second;
        car.out = car.out || now.out;
        if (car.finished)
            continue;
        const bool timed = now.last.value_or(0.0) > 0.0;
        if (now.lap > car.lap) {
            // The time is that of the last lap only
            if (timed && now.lap == car.lap + 1)
                car.times[car.lap] = *now.last;
            car.lap = now.lap;
        } else if (now.finished) {
            if (timed)
                car.times[car.lap] = *now.last;
            car.finished = true;
        }
        if (now.inPit || race.virtualSafetyCar)
            car.spoiled.insert(now.lap);
    }
}

RoundTally::Result RoundTally::result(const RaceView& race, const LapMarks& marks,
                                      double qualifyingBase) const {
    Result out;
    const auto me = std::ranges::find_if(race.results, &RaceView::Result::player);
    out.lapsLed = led_;
    out.realism = realism_;
    out.lapsDone =
        std::max(0, me != race.results.end() && me->laps ? *me->laps : static_cast<int>(places_.size()));
    const std::set<int> unclean = uncleanLaps(race.calls, marks);
    out.cleanLaps = cleanOf(out.lapsDone, unclean);
    out.incidents = incidentsOf(race.calls, marks);
    if (const auto ended = std::min(std::ssize(places_), std::ptrdiff_t{out.lapsDone}); ended > 0)
        out.meanPlace =
            std::accumulate(places_.begin(), places_.begin() + ended, 0.0) / static_cast<double>(ended);

    // From the second lap to the last that the result counts: a lapped car's flag shows it on one more
    const auto lapsOf = [](const Laps& car, std::optional<int> most, const std::set<int>& without) {
        std::vector<double> times;
        for (const auto& [lap, ms] : car.times)
            if (lap >= 2 && lap <= most.value_or(std::numeric_limits<int>::max()) &&
                !car.spoiled.contains(lap) && !without.contains(lap))
                times.push_back(ms);
        return times;
    };
    out.pace.player = medianOf(lapsOf(player_, me != race.results.end() ? me->laps : std::nullopt, unclean));
    std::vector<double> field;
    for (const auto& [code, car] : others_) {
        if (car.out)
            continue;
        const auto its = std::ranges::find_if(
            race.results, [&code = code](const RaceView::Result& r) { return !r.player && r.code == code; });
        const std::vector<double> times =
            lapsOf(car, its != race.results.end() ? its->laps : std::nullopt, {});
        const double most = medianOf(times).value_or(0.0) * kSlow;
        std::ranges::copy_if(times, std::back_inserter(field), [most](double ms) { return ms <= most; });
    }
    out.pace.field = medianOf(field);
    std::vector<double> qualifying;
    for (const RaceView::Qualified& car : race.qualifying) {
        if (car.player)
            out.pace.playerQualifying = car.lap;
        else if (car.lap.value_or(0.0) > 0.0)
            qualifying.push_back(*car.lap);
    }
    out.pace.fieldQualifying = medianOf(qualifying);
    out.pace.qualifyingBase = qualifyingBase;
    return out;
}

RoundTally::Live RoundTally::live(std::span<const RaceView::Call> calls, const LapMarks& marks) const {
    const int laps = static_cast<int>(places_.size());
    return {laps, cleanOf(laps, uncleanLaps(calls, marks)), incidentsOf(calls, marks), led_};
}

} // namespace lcd::career
