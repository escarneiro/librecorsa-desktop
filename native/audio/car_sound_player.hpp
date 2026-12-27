#pragma once

// The car's sound playing on the system's device: its graph on the sound thread, which takes the newest frame of
// the car each 16 ms

#include "audio/car_sound.hpp"
#include "audio/output.hpp"
#include "audio/sound_graph.hpp"
#include "core/latest.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>

namespace lcd {

class CarSoundPlayer : private SoundControl {
public:
    /// Starts at once, paused until the first `set`
    /// @throws std::runtime_error with nothing to play on, or from the bank
    CarSoundPlayer(const CarSoundFiles& files, CarSoundSource source, std::uint32_t seed);
    ~CarSoundPlayer() override;
    CarSoundPlayer(const CarSoundPlayer&) = delete;
    CarSoundPlayer& operator=(const CarSoundPlayer&) = delete;

    /// The car now: once a frame, from one thread
    void set(const CarSoundInputs& in);
    /// After a gap, such as the car put back on the grid: shifts and lifts aren't heard from it
    void resync() { resync_.store(true, std::memory_order_relaxed); }
    /// A tone over the engine
    void play(RaceCue cue) { cue_.store(static_cast<int>(cue), std::memory_order_relaxed); }
    int gaps() const { return output_ ? output_->gaps() : 0; }
    bool usesBank() const { return car_->usesBank(); }

    /// Frames of sound between two frames of the car (16 ms at 48 kHz, as the reference plays it)
    static constexpr int kStep = 768;

private:
    void beforeQuantum(double now) noexcept override;

    SoundGraph graph_;
    std::unique_ptr<CarSound> car_;
    Latest<CarSoundInputs> latest_;
    std::atomic<bool> resync_ = false;
    /// A RaceCue, -1 for none
    std::atomic<int> cue_ = -1;
    std::uint64_t quantum_ = 0;
    /// Last, so that it stops before the rest goes
    std::optional<AudioOutput> output_;
};

} // namespace lcd
