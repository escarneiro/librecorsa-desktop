#pragma once

#include "content/replayed_car.hpp"
#include "sim/drive_thread.hpp"
#include "sim/replay_highlights.hpp"
#include "sim/replay_player.hpp"
#include "sim/replay_view.hpp"

#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace lcd {

/// An open replay: where all the cars were at its moment, in place of where they are. The drive waits
/// meanwhile
class Rerun {
public:
    /// @param others other players' cars, where the drive has none of its own
    /// @param drive with at least a second recorded (`canOpen`), paused. Has to live as long
    Rerun(DriveThread& drive, bool fromStart, bool plays,
          const std::vector<std::optional<DriveThread::Other>>& others);
    static bool canOpen(const DriveThread& drive);
    /// How much there is (s)
    static double recorded(const DriveThread& drive);

    ReplayPlayer player;

    /// On to the next picture
    /// @param mine the player's model
    /// @param others the model of each of the computer's cars
    /// @returns whether it went over to another highlight
    bool advance(double seconds, const ReplayedModel& mine,
                 const std::function<ReplayedModel(std::size_t)>& others, Ground& ground);
    /// The player's car. Where it was last, at a moment in which it isn't recorded
    const DriveState& car() const { return car_; }
    /// As DriveThread::others; they point into this until it advances
    std::vector<std::optional<DriveThread::Other>> others() const;

    /// The car that is watched and heard, as ReplayCar::id
    int followed() const { return followed_; }
    void follow(int car);
    /// Which of the others it is; none for the player's
    std::optional<std::size_t> followedOther() const;
    /// Where it was last, standing, once it is gone; before it came the player's car is followed again
    const DriveState& followedCar() const { return held_ ? *held_ : car_; }
    /// None at a moment without it
    const std::optional<ReplayView>& view() const { return view_; }
    /// As Replay::inputs, up to now
    std::vector<Replay::Inputs> inputs(double seconds) const;
    // Of all that is recorded
    std::vector<int> cars() const;
    std::vector<Replay::Lap> laps() const;
    bool full() const;

    /// Found as it was opened
    const std::vector<ReplayHighlight>& highlights() const { return highlights_; }
    /// Made-up ones in their place, for the self-test
    void pretendHighlights(std::vector<ReplayHighlight> list) { highlights_ = std::move(list); }
    /// One after another, the first of them now
    void playHighlights();
    /// On to the next. After the last one it stops where it is
    void skipHighlight();
    /// It goes on as an ordinary replay
    void leaveHighlights() { reel_.reset(); }
    /// Which of them is played
    std::optional<std::size_t> highlight() const {
        return reel_ ? std::optional(reel_->index()) : std::nullopt;
    }

private:
    void hold();
    void goToHighlight(std::size_t from);

    const DriveThread& drive_;
    // As they were when it was opened
    DriveState myself_;
    std::vector<DriveState> themselves_;
    DriveState car_;
    std::vector<std::optional<DriveState>> others_;
    int followed_ = ReplayCar::kPlayer;
    /// The followed one of the others, once it was seen
    std::optional<DriveState> held_;
    std::optional<ReplayView> view_;
    std::vector<ReplayHighlight> highlights_;
    /// While they are played one after another
    std::optional<HighlightReel> reel_;
    /// Of the player's wheels since then (m)
    double rolled_ = 0.0;
};

} // namespace lcd
