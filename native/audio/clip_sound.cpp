#include "audio/clip_sound.hpp"

#include "audio/car_sound_files.hpp"
#include "audio/car_sound_player.hpp"

#include <utility>

namespace lcd {

ClipSound::ClipSound(std::span<const ModelSound> sounds, std::size_t own, std::uint32_t seed)
    : graph_(kSampleRate) {
    car_ = std::make_unique<CarSound>(graph_, graph_.destination(), *sounds[own].files, sounds[own].source,
                                      seed);
    others_ = std::make_unique<OtherCarsSound>(graph_, car_->output(), outsidesOf(sounds), seed + 1);
    graph_.start(this);
}

ClipSound::~ClipSound() = default;

void ClipSound::set(const CarSoundInputs& in) {
    in_ = in;
    in_.paused = false;
    in_.muted = false;
    in_.volume = 1.0;
}

void ClipSound::hear(const HeardCars& cars, double seconds) {
    cars_ = cars;
    moved_ = seconds;
}

void ClipSound::beforeQuantum(double) noexcept {
    if (const auto moved = std::exchange(moved_, std::nullopt))
        others_->frame(cars_, *moved);
    constexpr int kStep = CarSoundPlayer::kStep;
    if (quantum_++ % (kStep / kQuantum) == 0)
        car_->frame(in_, static_cast<double>(kStep) / graph_.sampleRate());
}

} // namespace lcd
