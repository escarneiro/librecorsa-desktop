#include "core/jsmath.hpp"
#include "sim/computer_drivers.hpp"
#include "sim/lap_ring.hpp"
#include "sim/own_line.hpp"
#include "sim/pit_stop.hpp"
#include "sim/speed_plan.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

// A computer driver's stops in a race with a pit lane: when it comes in, what for, and its way through

namespace lcd {

int ComputerDriver::lapsLeft() const {
    return race_->laps - clock_.laps();
}

int ComputerDriver::stopLapsLeft() const {
    return lapsLeft() - (lanePassesLine(*race_->lane) ? 1 : 0);
}

CompoundSlot ComputerDriver::nextTyres() const {
    using enum CompoundSlot;
    const CompoundSlot now = car_.compound();
    if (const auto weather = race_->calls.forStop(profile_.code, now))
        return *weather;
    if (kindOf(now) != TyreKind::Slick)
        return now;
    const bool longStint = lapsLeft() > race_->expected * 0.4;
    CompoundSlot next = now == Soft     ? Medium
                        : now == Medium ? (longStint ? Hard : Soft)
                                        : (longStint ? Medium : Soft);
    if (race_->asksTwoCompounds() && !stops_.used.satisfied() && stops_.used.has(next)) {
        const auto order = longStint ? std::array{Hard, Medium, Soft} : std::array{Soft, Medium, Hard};
        const auto fresh =
            std::ranges::find_if(order, [this](CompoundSlot tyres) { return !stops_.used.has(tyres); });
        if (fresh != order.end())
            next = *fresh;
    }
    return next;
}

void ComputerDriver::planStop() {
    const double wear = car_.vehicle().tyreWear();
    const double lapWear = js::max(0.0, wear - stops_.wear);
    stops_.wear = wear;
    if (race_ == nullptr || inPits() || stops_.wanted || clock_.finishedAt() || retired())
        return;
    const double repair = repairSeconds(damage_.overall(), 0);
    std::vector<int>& planned = stops_.planned;
    if (!planned.empty() && planned.front() <= clock_.laps() + 1 && stopLapsLeft() >= 1) {
        planned.erase(planned.begin());
        stops_.wanted = {.compound = nextTyres(), .repair = damage_.pristine() ? 0.0 : repair};
        return;
    }
    // Worn by as much again once it is at the way in
    const auto why = ownStop(wear + lapWear,
                             damage_.level != DamageLevel::Off ? std::optional(damage_.overall()) : std::nullopt,
                             lapsLeft());
    if (!why)
        return;
    // One of its own counts as one of those asked for
    if (!planned.empty())
        planned.erase(planned.begin());
    stops_.wanted = {.compound = nextTyres(), .repair = why == StopReason::Damage ? repair : 0.0};
}

void ComputerDriver::hearWeather(double lineWater, std::size_t rank, double now) {
    if (retired() || removed_ || clock_.finishedAt())
        return;
    const TyreCalls::Call call =
        race_->calls.update(now, lineWater,
                            {.code = profile_.code,
                             .tyres = car_.compound(),
                             .rank = rank,
                             .lapsDone = clock_.laps(),
                             .lapsLeft = lapsLeft(),
                             .racing = !inPits() && hands_.mode() == DriverHands::Mode::Racing});
    std::optional<StopOrder>& wanted = stops_.wanted;
    if (inPits()) {
        StopOrder& order = stops_.run->order;
        if (stops_.run->phase() == PitRun::Phase::In && (call.change || order.weather))
            order.compound = call.tyres;
    } else if (!call.change) {
        if (wanted && wanted->weather)
            wanted.reset();
    } else if (wanted) {
        wanted->compound = call.tyres;
    } else if (call.due) {
        wanted = {.compound = call.tyres, .weather = true};
    }
}

std::optional<double> ComputerDriver::asideForPits(double seconds, double now) const {
    // From the road's edge, and how fast over there (m, m/s)
    constexpr double kFromEdge = 1.6;
    constexpr double kMovesOver = 2.5;
    if (race_ == nullptr || !stops_.wanted || inPits())
        return std::nullopt;
    const PitLane& lane = *race_->lane;
    const CarPlace& at = car_.place();
    const double left = wrap(lane.entryS(kPitTurnBefore) - at.s, circuit_.track.length());
    if (left > kPitMoveOver ||
        !race_->calls.mayEnter(profile_.code, now + left / js::max(10.0, at.forwards), stopLapsLeft() <= 1))
        return std::nullopt;
    const TrackSample here = circuit_.track.sampleAt(at.s);
    const double edge = lane.side * js::max(0.0, here.width / 2.0 - kFromEdge);
    const double want = edge - lineOffset(here, drivenLine(car_.vehicle().car()));
    return aside_ + clamp(want - aside_, -kMovesOver * seconds, kMovesOver * seconds);
}

bool ComputerDriver::turnsIn(double now) {
    // Farther past the place it has missed the way in (m)
    constexpr double kMissed = 40.0;
    if (race_ == nullptr || !stops_.wanted || inPits() || clock_.finishedAt() || retired() ||
        hands_.mode() != DriverHands::Mode::Racing)
        return false;
    if (stopLapsLeft() < 1) {
        stops_.wanted.reset();
        return false;
    }
    const PitLane& lane = *race_->lane;
    if (wrap(car_.place().s - lane.entryS(kPitTurnBefore), circuit_.track.length()) > kMissed)
        return false;
    if (!race_->calls.mayEnter(profile_.code, now, stopLapsLeft() <= 1)) {
        race_->calls.turnedAway(profile_.code, now);
        return false;
    }
    race_->calls.entered(profile_.code, now);
    // Whatever it came in for
    StopOrder order = *std::exchange(stops_.wanted, std::nullopt);
    if (order.repair <= 0.0 && !damage_.pristine())
        order.repair = repairSeconds(damage_.overall(), 0);
    const PitBox* box = stops_.box < lane.boxes.size() ? &lane.boxes[stops_.box] : nullptr;
    const Vector3& at = car_.place().position;
    stops_.run.emplace(lane, box, at.x, at.z, car_.place().forwards, order, dice_);
    learning_.interrupt();
    return true;
}

void ComputerDriver::drivePits(double seconds, double now, bool clear) {
    PitRun& run = *stops_.run;
    const PitRun::Step step = run.step(seconds, clear);
    const PitRun::Place& to = step.place;
    car_.autopilotDrives = true;
    car_.carryInPits({to.x, to.z}, to.yaw, to.speed, to.laneM, to.offset);
    if (step.served) {
        const StopOrder& order = run.order;
        car_.fitCompound(order.compound);
        if (order.repair > 0.0) {
            damage_.repair();
            car_.vehicle().damage = {};
        }
        stops_.made++;
        stops_.used.add(order.compound);
        if (order.weather && !stops_.planned.empty())
            stops_.planned.erase(stops_.planned.begin());
        race_->calls.stopped(profile_.code, now, clock_.laps(), order.compound);
    }
    if (!step.released)
        return;
    stops_.run.reset();
    car_.leavePits({to.x, to.z}, to.yaw, to.speed);
    hands_.reset();
    aside_ = clamp(car_.place().lateral - lineHere(), -8.0, 8.0);
    car_.autopilot().cap = std::numeric_limits<double>::infinity();
    car_.autopilot().offset = aside_;
    stuck_ = 0.0;
    noteWake();
    stops_.since = clock_.laps();
}

} // namespace lcd
