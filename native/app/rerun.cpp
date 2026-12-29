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
    bool out = false;
    drive.lookAtReplay([&out](const Replay& replay) { out = replay.length() >= kShortest; });
    return out;
}

Rerun::Rerun(DriveThread& drive, bool fromStart, bool plays)
    : player(playerOf(drive, fromStart, plays)), drive_(drive), myself_(drive.state()), car_(myself_) {
    for (const std::optional<DriveThread::Other>& other : drive.others())
        themselves_.push_back(other ? *other->state : DriveState{});
}

void Rerun::advance(double seconds, const ReplayedModel& mine,
                    const std::function<ReplayedModel(std::size_t)>& others, Ground& ground) {
    player.advance(seconds);
    struct Found {
        ReplayCar car;
        Vector3 velocity;
    };
    std::vector<Found> found;
    drive_.lookAtReplay([&](const Replay& replay) {
        for (ReplayCar& car : replay.at(player.time())) {
            const Vector3 velocity = replay.velocityAt(player.time(), car.id);
            found.push_back({std::move(car), velocity});
        }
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
}

std::vector<std::optional<DriveThread::Other>> Rerun::others() const {
    std::vector<std::optional<DriveThread::Other>> out;
    for (const std::optional<DriveState>& car : others_)
        out.push_back(car ? std::optional(DriveThread::Other{.state = &*car, .pose = car->pose})
                          : std::nullopt);
    return out;
}

} // namespace lcd
