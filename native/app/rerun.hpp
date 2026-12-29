#pragma once

#include "content/replayed_car.hpp"
#include "sim/drive_thread.hpp"
#include "sim/replay_player.hpp"

#include <functional>
#include <optional>
#include <vector>

namespace lcd {

/// An open replay: where all the cars were at its moment, in place of where they are. The drive waits
/// meanwhile
class Rerun {
public:
    /// @param drive with at least a second recorded (`canOpen`), paused. Has to live as long
    Rerun(DriveThread& drive, bool fromStart, bool plays);
    static bool canOpen(const DriveThread& drive);

    ReplayPlayer player;

    /// On to the next picture
    /// @param mine the player's model
    /// @param others the model of each of the computer's cars
    void advance(double seconds, const ReplayedModel& mine,
                 const std::function<ReplayedModel(std::size_t)>& others, Ground& ground);
    /// The player's car. Where it was last, at a moment in which it isn't recorded
    const DriveState& car() const { return car_; }
    /// As DriveThread::others; they point into this until it advances
    std::vector<std::optional<DriveThread::Other>> others() const;

private:
    const DriveThread& drive_;
    // As they were when it was opened
    DriveState myself_;
    std::vector<DriveState> themselves_;
    DriveState car_;
    std::vector<std::optional<DriveState>> others_;
    /// Of the player's wheels since then (m)
    double rolled_ = 0.0;
};

} // namespace lcd
