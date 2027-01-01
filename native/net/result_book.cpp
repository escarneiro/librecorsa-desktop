#include "net/result_book.hpp"

#include "core/jsmath.hpp"
#include "sim/race_order.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace lcd::net {

namespace {

/// Clocks differ: a finish may be so much later than the keeper's (s)
constexpr double kSlack = 10.0;

} // namespace

ResultBook::ResultBook(const RaceStart& start)
    : race_(start.id), grid_(start.grid), laps_(start.raceMinutes ? kMostTimedLaps : start.laps),
      closesAfter_(kResultCloses * 1000.0) {
    if (start.raceMinutes)
        time_ = *start.raceMinutes * 60.0;
}

bool ResultBook::onGrid(std::string_view peer) const {
    return std::ranges::find(grid_, peer) != grid_.end();
}

ResultBook::Refusal ResultBook::problem(std::string_view peer, const Finished& finish,
                                        const Check& check) const {
    if (finish.race != race_)
        return Refusal::OtherRace;
    if (!onGrid(peer))
        return Refusal::NotOnGrid;
    if (final_)
        return Refusal::Closed;
    if (!check.seen)
        return Refusal::Unseen;
    if (finish.laps < 1 || finish.laps > laps_)
        return Refusal::LapCount;
    if (chequered_) {
        if (!first_ && finish.laps != laps_)
            return Refusal::TooShort;
    } else if (time_) {
        if (finish.time < *time_ - kSlack)
            return Refusal::BeforeTime;
    } else if (!first_ && finish.laps != laps_) {
        // One that was lapped comes only after the winner
        return Refusal::TooShort;
    }
    if (finish.time < check.shortestLap * finish.laps)
        return Refusal::TooFast;
    if (finish.time > check.now + kSlack)
        return Refusal::InTheFuture;
    return Refusal::None;
}

bool ResultBook::add(const std::string& peer, const Finished& finish, double now) {
    if (!finishes_.emplace(peer, finish).second)
        return false;
    if (!first_) {
        first_ = now;
        // Everybody still out has up to a whole lap to go
        if (time_) {
            const double lap = finish.bestLap && *finish.bestLap != 0.0 ? *finish.bestLap / 1000.0
                               : finish.laps > 0                        ? finish.time / finish.laps
                                                                        : 0.0;
            closesAfter_ = js::round(js::max(kResultCloses, 1.5 * lap) * 1000.0);
        }
    }
    return true;
}

std::optional<double> ResultBook::closesAt() const {
    return final_ || !first_ ? std::nullopt : std::optional(*first_ + closesAfter_);
}

bool ResultBook::due(double now) const {
    const std::optional<double> closes = closesAt();
    if (!closes)
        return false;
    return now >= *closes || std::ranges::all_of(grid_, [this](const std::string& peer) {
               const Called call = called(peer);
               return has(peer) || retired_.contains(peer) || call.disqualified || call.removed;
           });
}

bool ResultBook::retire(const std::string& peer) {
    return onGrid(peer) && !has(peer) && retired_.insert(peer).second;
}

ResultBook::Called ResultBook::called(std::string_view peer) const {
    const auto it = called_.find(peer);
    return it != called_.end() ? it->second : Called{};
}

bool ResultBook::setCalled(const std::string& peer, const Called& now) {
    if (!onGrid(peer) || called(peer) == now)
        return false;
    called_[peer] = now;
    return true;
}

void ResultBook::chequer(int laps) {
    if (final_ || std::exchange(chequered_, true))
        return;
    laps_ = std::clamp(laps, 1, laps_);
}

Result ResultBook::result(const std::function<std::optional<Progress>(const std::string&)>& progress) const {
    struct Line {
        const Finished* finish = nullptr;
        bool removed = false;
        std::optional<Progress> progress;
    };
    std::vector<Line> lines;
    std::vector<Racer> racers;
    for (std::size_t i = 0; i < grid_.size(); i++) {
        const std::string& peer = grid_[i];
        Line& line = lines.emplace_back();
        // Not home, whatever it said later
        line.removed = retired_.contains(peer) || called(peer).removed;
        line.progress = progress(peer);
        if (const auto found = finishes_.find(peer); found != finishes_.end() && !line.removed)
            line.finish = &found->second;
        Racer& racer = racers.emplace_back();
        racer.car = racer.grid = i;
        racer.distance = line.progress ? line.progress->distance : -static_cast<double>(i);
        if (line.finish != nullptr) {
            racer.finishedAt = line.finish->time;
            racer.penalty = line.finish->penalty + called(peer).penalty;
            racer.finishLaps = line.finish->laps;
        }
    }
    // Whoever is home is ahead of all the others, so there is no lap to compare by
    putInOrder(racers, std::numeric_limits<double>::infinity());
    const auto disqualified = [this](const Racer& racer) {
        const auto found = finishes_.find(grid_[racer.car]);
        return called(grid_[racer.car]).disqualified ||
               (found != finishes_.end() && found->second.disqualified);
    };
    std::ranges::stable_partition(racers, [&](const Racer& racer) { return !disqualified(racer); });

    Result out{.race = race_, .final = final_, .rows = {}};
    for (const Racer& racer : racers) {
        const Line& line = lines[racer.car];
        const bool no = disqualified(racer);
        ResultRow& row = out.rows.emplace_back();
        row.peer = grid_[racer.car];
        row.position = static_cast<int>(out.rows.size());
        row.penalty = (line.finish != nullptr ? line.finish->penalty : 0.0) + called(row.peer).penalty;
        if (line.finish != nullptr && !no)
            row.time = line.finish->time + row.penalty;
        row.laps = line.finish != nullptr ? line.finish->laps
                                          : std::clamp(line.progress ? line.progress->laps : 0, 0, laps_);
        if (line.finish != nullptr)
            row.bestLap = line.finish->bestLap;
        row.notFinished = no || line.removed || (final_ && line.finish == nullptr);
        row.disqualified = no;
        row.grid = static_cast<int>(racer.grid) + 1;
    }
    return out;
}

} // namespace lcd::net
