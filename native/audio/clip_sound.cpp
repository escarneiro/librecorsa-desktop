#include "audio/clip_sound.hpp"

#include "audio/car_sound_player.hpp"

namespace lcd {

ClipSound::ClipSound(const CarSoundFiles& files, CarSoundSource source, std::uint32_t seed)
    : graph_(kSampleRate) {
    car_ = std::make_unique<CarSound>(graph_, graph_.destination(), files, source, seed);
    graph_.start(this);
}

ClipSound::~ClipSound() = default;

void ClipSound::set(const CarSoundInputs& in) {
    in_ = in;
    in_.paused = false;
    in_.muted = false;
    in_.volume = 1.0;
}

void ClipSound::beforeQuantum(double) noexcept {
    constexpr int kStep = CarSoundPlayer::kStep;
    if (quantum_++ % (kStep / kQuantum) == 0)
        car_->frame(in_, static_cast<double>(kStep) / graph_.sampleRate());
}

} // namespace lcd
