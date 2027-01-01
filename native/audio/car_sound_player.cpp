#include "audio/car_sound_player.hpp"

#include "audio/car_sound_files.hpp"

#include <algorithm>

namespace lcd {

CarSoundPlayer::CarSoundPlayer(std::span<const ModelSound> sounds, std::size_t own, std::uint32_t seed)
    : graph_(kSampleRate) {
    car_ = std::make_unique<CarSound>(graph_, graph_.destination(), *sounds[own].files, sounds[own].source,
                                      seed);
    others_ = std::make_unique<OtherCarsSound>(graph_, car_->output(), outsidesOf(sounds), seed + 1);
    spotter_ = std::make_unique<SpotterVoice>(graph_, car_->output(), spotterClips(), seed + 2);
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

void CarSoundPlayer::hear(const HeardCars& cars, double seconds) {
    // (Never at the same time as the one before, or it wouldn't be heard)
    pictureAt_ += std::max(seconds, 1e-4);
    pictures_.next() = {cars, pictureAt_};
    pictures_.publish();
}

void CarSoundPlayer::order(const SpotterOrder& order) {
    orders_.next() = {order, ++ordered_};
    orders_.publish();
}

void CarSoundPlayer::beforeQuantum(double) noexcept {
    if (const Ordered& newest = orders_.read(); newest.number != obeyed_) {
        obeyed_ = newest.number;
        spotter_->take(newest.order);
    }
    if (const Picture& picture = pictures_.read(); picture.at > heardAt_) {
        others_->frame(picture.cars, picture.at - heardAt_);
        heardAt_ = picture.at;
    }
    if (quantum_++ % (kStep / kQuantum) != 0)
        return;
    if (resync_.exchange(false, std::memory_order_relaxed))
        car_->resync();
    car_->frame(latest_.read(), static_cast<double>(kStep) / graph_.sampleRate());
    if (const int cue = cue_.exchange(-1, std::memory_order_relaxed); cue >= 0)
        car_->play(static_cast<RaceCue>(cue));
}

} // namespace lcd
