#include "app/replay_model.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <utility>

namespace lcd {

namespace {

/// As RaceDrivers counts them, where the player is the last
std::size_t driverOf(int car, const RaceDrivers& drivers) {
    return car == ReplayCar::kPlayer ? drivers.codes.size() - 1 : static_cast<std::size_t>(car - 1);
}

} // namespace

void ReplayModel::open(Rerun& rerun, const RaceDrivers& drivers) {
    rerun_ = &rerun;
    drivers_ = drivers;
    cars_ = rerun.cars();
    std::ranges::stable_sort(cars_, {}, [this](int car) {
        return std::pair(car != ReplayCar::kPlayer, drivers_.code(driverOf(car, drivers_)));
    });
    now_ = {};
    emit opened();
    emit carChanged();
    update();
}

void ReplayModel::close() {
    rerun_ = nullptr;
    now_ = {};
    cars_.clear();
    emit opened();
    emit carChanged();
    emit changed();
}

void ReplayModel::update() {
    if (!rerun_)
        return;
    const ReplayPlayer& player = rerun_->player;
    Now now{.time = player.time(),
            .playing = player.playing(),
            .speed = player.speed(),
            .car = rerun_->followed(),
            .highlight = rerun_->highlight() ? static_cast<int>(*rerun_->highlight()) : -1,
            .view = rerun_->view()};
    if (now == now_)
        return;
    const bool another = now.car != now_.car;
    now_ = std::move(now);
    if (another)
        emit carChanged();
    emit changed();
}

QVariantList ReplayModel::laps() const {
    QVariantList out;
    if (rerun_)
        for (const Replay::Lap& lap : rerun_->laps())
            out.append(QVariantMap{{"lap", lap.lap}, {"time", lap.time - rerun_->player.start()}});
    return out;
}

QVariantList ReplayModel::highlights() const {
    constexpr std::array kKinds{"contact", "wall", "overtake", "offTrack", "slide", "fastestLap"};
    QVariantList out;
    if (!rerun_)
        return out;
    const auto code = [this](int car) { return drivers_.code(driverOf(car, drivers_)); };
    for (const ReplayHighlight& h : rerun_->highlights())
        out.append(QVariantMap{{"time", h.time - rerun_->player.start()},
                               {"kind", kKinds[static_cast<std::size_t>(h.kind)]},
                               {"car", code(h.car)},
                               {"other", h.other ? code(*h.other) : QString()}});
    return out;
}

void ReplayModel::pretendHighlights(std::vector<ReplayHighlight> list) {
    if (rerun_)
        rerun_->pretendHighlights(std::move(list));
    emit opened();
}

void ReplayModel::playHighlights() {
    if (!rerun_ || rerun_->highlights().empty())
        return;
    rerun_->playHighlights();
    emit cut();
    update();
}

void ReplayModel::skipHighlight() {
    if (!rerun_ || !rerun_->highlight())
        return;
    rerun_->skipHighlight();
    if (rerun_->highlight())
        emit cut();
    else
        emit jumped();
    update();
}

void ReplayModel::leaveHighlights() {
    if (!rerun_)
        return;
    rerun_->leaveHighlights();
    update();
}

int ReplayModel::minutes() const {
    return rerun_ && rerun_->full() ? static_cast<int>(std::lround(Replay::kSeconds / 60.0)) : 0;
}

QVariantMap ReplayModel::car() const {
    return rerun_ ? drivers_.driver(driverOf(rerun_->followed(), drivers_)) : QVariantMap();
}

QVariantMap ReplayModel::view() const {
    if (!now_.view)
        return {};
    const ReplayView& v = *now_.view;
    return {{"kmh", v.speedKmh},
            {"gear", v.gear < 0    ? QStringLiteral("R")
                     : v.gear == 0 ? QStringLiteral("N")
                                   : QString::number(v.gear)},
            {"throttle", v.throttle},
            {"brake", v.brake},
            {"steering", v.steering},
            {"position", v.position.value_or(0)},
            {"of", v.of},
            {"pit", v.pit},
            {"offTrack", v.offTrack}};
}

void ReplayModel::toggle() {
    if (!rerun_)
        return;
    const double before = rerun_->player.time();
    rerun_->player.toggle();
    // Started over from the other end
    if (rerun_->player.time() != before)
        emit cut();
    else
        emit jumped();
    update();
}

void ReplayModel::seek(double time) {
    if (!rerun_)
        return;
    rerun_->leaveHighlights();
    rerun_->player.seek(rerun_->player.start() + time);
    emit cut();
    update();
}

void ReplayModel::setSpeed(double speed) {
    if (!rerun_)
        return;
    rerun_->leaveHighlights();
    rerun_->player.setSpeed(speed);
    emit jumped();
    update();
}

void ReplayModel::step(int by) {
    if (!rerun_)
        return;
    rerun_->leaveHighlights();
    rerun_->player.step(by);
    emit jumped();
    update();
}

std::size_t ReplayModel::place() const {
    const auto it = std::ranges::find(cars_, rerun_->followed());
    return it == cars_.end() ? 0 : static_cast<std::size_t>(std::distance(cars_.begin(), it));
}

void ReplayModel::nextCar(int by) {
    if (!rerun_ || cars_.size() < 2)
        return;
    const auto count = static_cast<int>(cars_.size());
    const int next = ((static_cast<int>(place()) + by) % count + count) % count;
    rerun_->follow(cars_[static_cast<std::size_t>(next)]);
    emit cut();
    update();
}

} // namespace lcd
