#pragma once

#include "content/model.hpp"
#include "sim/ground.hpp"
#include "sim/track.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace lcd {

/// Someone in a stand or at a marshal post, as the web's crowds.ts places them
struct Spectator {
    enum class Kind {
        Seated,
        Marshal = 2,
        /// Nobody: a place in the circuit's own crowd where a camera may flash at night
        Flash
    };
    Vector3 place;
    /// Turned to the track, about the vertical (rad)
    double yaw = 0.0;
    /// 0 to 100: their colours, and what they do when
    double seed = 0.0;
    Kind kind = Kind::Seated;
    /// Against a person of 1.77 m
    double size = 1.0;
    /// How many cameras flash there, against one person's
    double flashes = 1.0;
    std::array<double, 3> shirt{};
    /// From dark to light, 0 to 1; 2 for the shirt's colour
    double trousers = 0.0;
    /// 0 to 1: the later ones stay away first where fewer are drawn
    double keep = 0.0;
};

/// The people of a circuit
struct Crowd {
    std::vector<Spectator> people;
    /// The model's nodes that stand for people (flat boxes), to be hidden while these are drawn
    std::vector<std::size_t> standIns;
    /// Whether the model has people of its own, in its stands or at its posts: it keeps them
    bool ownCrowd = false;
    bool ownMarshals = false;
    /// Marshal posts found in it
    std::size_t posts = 0;

    std::size_t count(Spectator::Kind kind) const;
};

/// Where people sit and marshals stand, by the names of the model's materials: on its seats and steps, but
/// for a circuit that has a crowd, and at its marshal posts, or along the lap behind the barriers where it
/// has neither those nor marshals
/// @param model made ready to draw (prepareCircuitModel)
/// @param ground the model's own, or none, and no marshals along the lap
/// @param seed the same for the same people
Crowd placeCrowd(const Model& model, const Track& track, Ground* ground, std::uint32_t seed);

/// The web's seed for a circuit
/// @param trackId the menus'
std::uint32_t crowdSeed(const std::string& trackId);

} // namespace lcd
