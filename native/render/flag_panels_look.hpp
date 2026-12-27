#pragma once

#include "content/flag_posts.hpp"
#include "render/racing_line_look.hpp"
#include "sim/post_flags.hpp"

#include <utility>
#include <vector>

namespace lcd {

/// The flags at the marshals' posts (the web's `flag-panels.ts`): the circuit's own lights lit up, or panels of
/// lamps on poles.
///
/// Otherwise than in the web the panels and poles cast no shadow and aren't lit by the sun, a lit light covers
/// the model's own glass instead of shining over it, and none shows in mirrors or reflections.
class FlagPanels {
public:
    FlagPanels() = default;
    explicit FlagPanels(std::vector<FlagPost> posts) : posts_(std::move(posts)) {}

    const std::vector<FlagPost>& posts() const { return posts_; }
    /// Those to draw, after what `out` has: the farthest first, as they hide each other
    /// @param shown as many as there are posts, or none, and all are dark
    /// @param now as PostFlags::update's
    void add(std::vector<LinePiece>& out, const PostFlags& shown, double now, const Vector3& eye) const;

private:
    std::vector<FlagPost> posts_;
};

} // namespace lcd
