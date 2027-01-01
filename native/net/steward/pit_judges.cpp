#include "net/steward/pit_judges.hpp"

#include <algorithm>
#include <utility>

namespace lcd::net {

namespace {

/// Slower than this it stands (m/s)
constexpr double kStands = 0.5;

} // namespace

// ---- PenaltyServing ----

void PenaltyServing::placeInPits(const std::string& peer) {
    placed_.insert(peer);
    if (const auto it = open_.find(peer); it != open_.end())
        for (Penalty& penalty : it->second) {
            penalty.entered = false;
            penalty.stood = penalty.stands = 0.0;
        }
}

void PenaltyServing::give(const std::string& peer, int number, CallKind kind, double seconds, int laps) {
    open_[peer].push_back({.number = number,
                           .kind = kind,
                           .seconds = kind == CallKind::StopGo ? seconds : 0.0,
                           .before = laps + kLapsToServe});
}

std::span<const PenaltyServing::Penalty> PenaltyServing::of(std::string_view peer) const {
    const auto it = open_.find(peer);
    return it != open_.end() ? std::span(it->second) : std::span<const Penalty>();
}

void PenaltyServing::clear(std::string_view peer, int number) {
    const auto it = open_.find(peer);
    if (it == open_.end())
        return;
    std::erase_if(it->second, [number](const Penalty& penalty) { return penalty.number == number; });
    if (it->second.empty())
        open_.erase(it);
}

std::vector<PenaltyServing::Event> PenaltyServing::update(std::span<const CarInRace> cars, double seconds) {
    /// Instead of a visit, at the flag (s)
    constexpr double kUnserved = 20.0;
    /// Less than asked for, and still enough (s)
    constexpr double kAlmost = 0.05;
    std::vector<Event> out;
    for (const CarInRace& car : cars) {
        const bool wasIn = in_.contains(car.peer);
        if (car.inPits)
            in_.insert(car.peer);
        else
            in_.erase(car.peer);
        const bool placed = placed_.contains(car.peer);
        if (placed && wasIn && !car.inPits)
            placed_.erase(car.peer);
        const auto it = open_.find(car.peer);
        if (it == open_.end())
            continue;
        std::vector<Penalty>& list = it->second;
        const auto missed = [&] {
            if (car.inPits || car.laps < list.front().before)
                return false;
            out.push_back({.kind = Event::Kind::Missed, .peer = car.peer, .number = list.front().number});
            open_.erase(it);
            return true;
        };
        if (placed) {
            if (!car.out && !car.finished)
                missed();
            continue;
        }
        if (car.out || car.finished) {
            if (!car.out)
                for (const Penalty& penalty : list)
                    out.push_back({.kind = Event::Kind::Converted,
                                   .peer = car.peer,
                                   .number = penalty.number,
                                   .seconds = kUnserved + penalty.seconds});
            open_.erase(it);
            continue;
        }
        // One visit serves one
        Penalty& penalty = list.front();
        if (car.inPits && !wasIn) {
            penalty.entered = true;
            penalty.stood = penalty.stands = 0.0;
        }
        if (car.inPits && penalty.entered) {
            penalty.stands = car.speed < kStands ? penalty.stands + seconds : 0.0;
            penalty.stood = std::max(penalty.stood, penalty.stands);
        }
        if (!car.inPits && wasIn && penalty.entered) {
            if (penalty.kind == CallKind::DriveThrough || penalty.stood >= penalty.seconds - kAlmost) {
                out.push_back({.kind = Event::Kind::Served, .peer = car.peer, .number = penalty.number});
                list.erase(list.begin());
                if (list.empty()) {
                    open_.erase(it);
                    continue;
                }
            } else {
                penalty.entered = false;
                penalty.stood = 0.0;
            }
        }
        missed();
    }
    return out;
}

// ---- RequiredStops ----

int RequiredStops::of(std::string_view peer) const {
    const auto it = cars_.find(peer);
    return it != cars_.end() ? it->second.made : 0;
}

std::vector<RequiredStops::Missed> RequiredStops::update(std::span<const CarInRace> cars, double seconds) {
    /// The crew is never quicker (s)
    constexpr double kShortest = 2.0;
    std::vector<Missed> out;
    if (required_ <= 0)
        return out;
    for (const CarInRace& car : cars) {
        Visit& visit = cars_[car.peer];
        if (visit.done)
            continue;
        if (car.out || car.finished) {
            visit.done = true;
            if (!car.out && visit.made < required_)
                out.push_back({.peer = car.peer, .stops = required_ - visit.made});
            continue;
        }
        const bool wasIn = std::exchange(visit.in, car.inPits);
        if (placed_.contains(car.peer)) {
            if (wasIn && !car.inPits)
                placed_.erase(car.peer);
            continue;
        }
        if (car.inPits && !wasIn) {
            visit.stood = visit.stands = 0.0;
            serving_.erase(car.peer);
        }
        if (car.inPits) {
            visit.stands = car.speed < kStands ? visit.stands + seconds : 0.0;
            visit.stood = std::max(visit.stood, visit.stands);
        } else if (wasIn) {
            if (visit.stood >= kShortest && !serving_.contains(car.peer))
                visit.made++;
            serving_.erase(car.peer);
            visit.stood = visit.stands = 0.0;
        }
    }
    return out;
}

} // namespace lcd::net
