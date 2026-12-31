#pragma once

#include "audio/car_sound.hpp"
#include "audio/sound_graph.hpp"

#include <cstdint>
#include <memory>
#include <span>

namespace lcd {

/// The car's sound for a video, worked out as fast as it is asked for, whatever the player hears. The web
/// records what it plays instead
class ClipSound : private SoundControl {
public:
    /// @throws std::runtime_error from the bank
    ClipSound(const CarSoundFiles& files, CarSoundSource source, std::uint32_t seed);
    ~ClipSound() override;
    ClipSound(const ClipSound&) = delete;
    ClipSound& operator=(const ClipSound&) = delete;

    /// How the car is from now on. The player's volume and mute, and a pause, don't count
    void set(const CarSoundInputs& in);
    /// The next of it, at kSampleRate: left, right, left, right
    void render(std::span<float> stereo) { graph_.render(stereo); }

private:
    void beforeQuantum(double now) noexcept override;

    SoundGraph graph_;
    std::unique_ptr<CarSound> car_;
    CarSoundInputs in_;
    std::uint64_t quantum_ = 0;
};

} // namespace lcd
