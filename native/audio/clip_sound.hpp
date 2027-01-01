#pragma once

#include "audio/car_sound.hpp"
#include "audio/other_cars_sound.hpp"
#include "audio/sound_graph.hpp"

#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace lcd {

/// The sound of the drive for a video, worked out as fast as it is asked for, whatever the player hears. The
/// web records what it plays instead
class ClipSound : private SoundControl {
public:
    /// As CarSoundPlayer
    /// @throws std::runtime_error from the bank
    ClipSound(std::span<const ModelSound> sounds, std::size_t own, std::uint32_t seed);
    ~ClipSound() override;
    ClipSound(const ClipSound&) = delete;
    ClipSound& operator=(const ClipSound&) = delete;

    /// How the car is from now on. The player's volume and mute, and a pause, don't count
    void set(const CarSoundInputs& in);
    /// And the others
    /// @param seconds since the last time
    void hear(const HeardCars& cars, double seconds);
    /// The next of it, at kSampleRate: left, right, left, right
    void render(std::span<float> stereo) { graph_.render(stereo); }

private:
    void beforeQuantum(double now) noexcept override;

    SoundGraph graph_;
    std::unique_ptr<CarSound> car_;
    std::unique_ptr<OtherCarsSound> others_;
    CarSoundInputs in_;
    HeardCars cars_;
    /// The others are where they weren't yet when last heard
    std::optional<double> moved_;
    std::uint64_t quantum_ = 0;
};

} // namespace lcd
