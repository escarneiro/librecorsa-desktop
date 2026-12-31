#pragma once

#include "audio/other_cars_sound.hpp"
#include "render/camera.hpp"
#include "sim/drive_thread.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>

namespace lcd {

/// The cars about the listener as the sound takes them, from where the drive or a replay has them
class HeardField {
public:
    /// The player's; the others have their places in the field
    static constexpr int kPlayerId = -1;

    struct Listener {
        const Camera& camera;
        bool inside = false;
        /// The Low graphics quality
        bool plain = false;
    };

    /// @param sound of each of them, its place among the sounds. The player's is the first
    /// @param followed not among them, as the player is heard as that one
    /// @param player heard among them, while another is followed
    /// @param now by any clock (s)
    /// @param drives they touch each other; not in a replay, which doesn't know
    const HeardCars& hear(std::span<const std::optional<DriveThread::Other>> cars,
                          const std::function<std::size_t(std::size_t)>& sound,
                          std::optional<std::size_t> followed, const DriveState* player, const Listener& by,
                          double now, bool drives);
    /// None of them
    const HeardCars& silence(const Listener& by);

    /// The last answer
    const HeardCars& heard() const { return heard_; }

private:
    struct Touches {
        std::uint64_t seen = 0;
        double until = 0.0;
    };
    void add(int id, const DriveState& car, const CarPose& pose, std::size_t sound, bool touched);
    void listen(const Listener& by);

    HeardCars heard_;
    std::map<std::size_t, Touches> touches_;
};

} // namespace lcd
