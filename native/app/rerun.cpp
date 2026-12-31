#include "app/rerun.hpp"

#include <utility>

namespace lcd {

namespace {

/// Shorter than this it isn't worth opening (s)
constexpr double kShortest = 1.0;

ReplayPlayer playerOf(const DriveThread& drive, bool fromStart, bool plays) {
    double start = 0.0;
    double end = 0.0;
    drive.lookAtReplay([&](const Replay& replay) {
        start = replay.start();
        end = replay.end();
    });
    return {start, end, fromStart, plays};
}

} // namespace

bool Rerun::canOpen(const DriveThread& drive) {
    return recorded(drive) >= kShortest;
}

double Rerun::recorded(const DriveThread& drive) {
    double out = 0.0;
    drive.lookAtReplay([&out](const Replay& replay) { out = replay.length(); });
    return out;
}

Rerun::Rerun(DriveThread& drive, bool fromStart, bool plays,
             const std::vector<std::optional<DriveThread::Other>>& others)
    : player(playerOf(drive, fromStart, plays)), drive_(drive), myself_(drive.state()), car_(myself_) {
    for (const std::optional<DriveThread::Other>& other : others)
        themselves_.push_back(other ? *other->state : DriveState{});
    drive_.lookAtReplay([this](const Replay& replay) { highlights_ = findHighlights(replay); });
}

void Rerun::playHighlights() {
    if (highlights_.empty())
        return;
    reel_.emplace(highlights_, player.start(), player.end());
    goToHighlight(0);
}

void Rerun::skipHighlight() {
    if (reel_)
        goToHighlight(reel_->index() + 1);
}

void Rerun::goToHighlight(std::size_t from) {
    if (!reel_->go(from)) {
        reel_.reset();
        player.stop();
        return;
    }
    player.playFrom(reel_->window().from);
    if (const int car = highlights_[reel_->index()].car; car != followed_) {
        // It is held once it is seen at that moment
        followed_ = car;
        held_.reset();
    }
}

bool Rerun::advance(double seconds, const ReplayedModel& mine,
                    const std::function<ReplayedModel(std::size_t)>& others, Ground& ground) {
    const bool played = player.playing();
    player.advance(seconds);
    const bool over = reel_ && played && player.time() >= reel_->window().to;
    if (over)
        goToHighlight(reel_->index() + 1);
    struct Found {
        ReplayCar car;
        Vector3 velocity;
    };
    std::vector<Found> found;
    std::vector<ReplayCar> cars;
    drive_.lookAtReplay([&](const Replay& replay) {
        cars = replay.at(player.time());
        for (const ReplayCar& car : cars)
            found.push_back({car, replay.velocityAt(player.time(), car.id)});
    });
    others_.assign(themselves_.size(), std::nullopt);
    for (const auto& [car, velocity] : found) {
        if (car.id == ReplayCar::kPlayer) {
            rolled_ += car.speedKmh / 3.6 * player.moved();
            car_ = replayed(car, velocity, myself_, mine, rolled_, player.wheels(), ground);
        } else if (const auto i = static_cast<std::size_t>(car.id - 1); i < others_.size()) {
            others_[i] = replayed(car, velocity, themselves_[i], others(i), 0.0, player.wheels(), ground);
        }
    }
    hold();
    view_ = replayView(cars, followed_);
    return over && reel_;
}

void Rerun::follow(int car) {
    followed_ = car;
    held_.reset();
    hold();
}

void Rerun::hold() {
    if (followed_ == ReplayCar::kPlayer)
        return;
    const auto i = static_cast<std::size_t>(followed_ - 1);
    if (i < others_.size() && others_[i]) {
        held_ = others_[i];
    } else if (held_) {
        held_->place.forwards = 0.0;
        held_->pose.velocity = {};
    } else {
        followed_ = ReplayCar::kPlayer;
    }
}

std::optional<std::size_t> Rerun::followedOther() const {
    return followed_ == ReplayCar::kPlayer ? std::nullopt
                                           : std::optional(static_cast<std::size_t>(followed_ - 1));
}

std::vector<Replay::Inputs> Rerun::inputs(double seconds) const {
    std::vector<Replay::Inputs> out;
    drive_.lookAtReplay([&](const Replay& replay) {
        out = replay.inputs(followed_, player.time(), seconds,
                            static_cast<std::size_t>(seconds * Replay::kRate));
    });
    return out;
}

std::vector<int> Rerun::cars() const {
    std::vector<int> out;
    drive_.lookAtReplay([&](const Replay& replay) { out = replay.cars(); });
    return out;
}

std::vector<Replay::Lap> Rerun::laps() const {
    std::vector<Replay::Lap> out;
    drive_.lookAtReplay([&](const Replay& replay) { out = replay.laps(); });
    return out;
}

bool Rerun::full() const {
    bool out = false;
    drive_.lookAtReplay([&](const Replay& replay) { out = replay.full(); });
    return out;
}

std::vector<std::optional<DriveThread::Other>> Rerun::others() const {
    std::vector<std::optional<DriveThread::Other>> out;
    for (const std::optional<DriveState>& car : others_)
        out.push_back(car ? std::optional(DriveThread::Other{.state = &*car, .pose = car->pose})
                          : std::nullopt);
    return out;
}

} // namespace lcd
