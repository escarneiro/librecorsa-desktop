#include "audio/car_sound_player.hpp"

namespace lcd {

CarSoundPlayer::CarSoundPlayer(const CarSoundFiles& files, CarSoundSource source, std::uint32_t seed)
    : graph_(kSampleRate) {
    car_ = std::make_unique<CarSound>(graph_, graph_.destination(), files, source, seed);
    CarSoundInputs waiting;
    waiting.paused = true;
    latest_.next() = waiting;
    latest_.publish();
    graph_.start(this);
    output_.emplace(graph_);
}

CarSoundPlayer::~CarSoundPlayer() {
    output_.reset();
}

void CarSoundPlayer::set(const CarSoundInputs& in) {
    latest_.next() = in;
    latest_.publish();
}

void CarSoundPlayer::beforeQuantum(double) noexcept {
    if (quantum_++ % (kStep / kQuantum) != 0)
        return;
    if (resync_.exchange(false, std::memory_order_relaxed))
        car_->resync();
    car_->frame(latest_.read(), static_cast<double>(kStep) / graph_.sampleRate());
    if (const int cue = cue_.exchange(-1, std::memory_order_relaxed); cue >= 0)
        car_->play(static_cast<RaceCue>(cue));
}

} // namespace lcd
