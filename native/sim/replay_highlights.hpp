#pragma once

#include "sim/replay.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <vector>

/// What is worth watching again in a replay, found once as it opens (the web's `replay-highlights.ts`)
namespace lcd {

struct ReplayHighlight {
    enum class Kind { Contact, Wall, Overtake, OffTrack, Slide, FastestLap };
    double time = 0.0;
    Kind kind = Kind::Contact;
    /// The one that passes, slides or sets the lap; the player's side of a contact
    int car = ReplayCar::kPlayer;
    /// The one passed, or touched
    std::optional<int> other{};
    /// How much it is worth, the more the better
    double score = 0.0;
};

inline constexpr std::size_t kMostHighlights = 30;

/// In the order of their times. Moments close together are one; with too many the best stay, the player's own
/// first
std::vector<ReplayHighlight> findHighlights(const Replay& replay, std::size_t most = kMostHighlights);

/// Where a highlight is played (s)
struct ReplayWindow {
    double from = 0.0;
    double to = 0.0;
};

/// The highlights played one after another, each from a few seconds before it. None is shown twice
class HighlightReel {
public:
    /// @param start, end of what is recorded (s)
    HighlightReel(std::span<const ReplayHighlight> highlights, double start, double end);

    /// On to the first from this one on that the last didn't already show
    /// @returns false past the last one
    bool go(std::size_t from);
    std::size_t index() const { return index_; }
    const ReplayWindow& window() const { return windows_[index_]; }
    const std::vector<ReplayWindow>& windows() const { return windows_; }

private:
    std::vector<ReplayWindow> windows_;
    std::size_t index_ = 0;
};

} // namespace lcd
