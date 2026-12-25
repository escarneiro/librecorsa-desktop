#pragma once

#include "content/model.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace lcd {

/// One of a model's animations, or what it moves of a part of the model
struct Clip {
    /// One for each moved node
    struct Track {
        /// In Model::nodes
        std::size_t node;
        std::vector<AnimationChannel> channels;
    };
    std::vector<Track> tracks;
    /// Of the whole animation (s)
    double duration = 0.0;
};
/// @param moved by node, those it may move
/// @returns an empty one if there is none of that name
Clip clipOf(const Model& model, const std::string& name, const std::vector<bool>& moved);

/// Writes a clip's values at a time into those of `out` that it has
void sample(const std::vector<AnimationChannel>& channels, double time, Placement& out);

/// Part of the way from one turn to another: Three.js's Quaternion.slerpFlat
Quaternion slerped(const Quaternion& a, Quaternion b, double t);

} // namespace lcd
