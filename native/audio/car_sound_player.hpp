#pragma once

// The sound of the drive playing on the system's device: the player's car and the others about it, their
// graph on the sound thread, which takes the newest frame of the car each 16 ms, and each picture's of the
// others

#include "audio/car_sound.hpp"
#include "audio/other_cars_sound.hpp"
#include "audio/output.hpp"
#include "audio/sound_graph.hpp"
#include "audio/spotter.hpp"
#include "core/latest.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>

namespace lcd {

class CarSoundPlayer : private SoundControl {
public:
    /// Starts at once, paused until the first `set`
    /// @param sounds of all the models about, as HeardCar::sound tells them apart
    /// @param own the one that the player's car has
    /// @throws std::runtime_error with nothing to play on, or from the bank
    CarSoundPlayer(std::span<const ModelSound> sounds, std::size_t own, std::uint32_t seed);
    ~CarSoundPlayer() override;
    CarSoundPlayer(const CarSoundPlayer&) = delete;
    CarSoundPlayer& operator=(const CarSoundPlayer&) = delete;

    /// The car now: once a frame, from one thread
    void set(const CarSoundInputs& in);
    /// The others now: once a picture, from that thread
    /// @param seconds since the last one
    void hear(const HeardCars& cars, double seconds);
    /// After a gap, such as the car put back on the grid: shifts and lifts aren't heard from it
    void resync() { resync_.store(true, std::memory_order_relaxed); }
    /// A tone over the engine
    void play(RaceCue cue) { cue_.store(static_cast<int>(cue), std::memory_order_relaxed); }
    /// The spotter's: the newest order counts, from the thread that calls `set`
    void order(const SpotterOrder& order);
    int gaps() const { return output_ ? output_->gaps() : 0; }
    bool usesBank() const { return car_->usesBank(); }

    /// Frames of sound between two frames of the car (16 ms at 48 kHz, as the reference plays it)
    static constexpr int kStep = 768;

private:
    struct Picture {
        HeardCars cars;
        /// Of all the pictures so far (s); 0 for none
        double at = 0.0;
    };
    struct Ordered {
        SpotterOrder order;
        std::uint64_t number = 0;
    };
    void beforeQuantum(double now) noexcept override;

    SoundGraph graph_;
    std::unique_ptr<CarSound> car_;
    std::unique_ptr<OtherCarsSound> others_;
    std::unique_ptr<SpotterVoice> spotter_;
    Latest<CarSoundInputs> latest_;
    Latest<Picture> pictures_;
    /// Of the last picture handed over, and of the last one heard (s)
    double pictureAt_ = 0.0;
    double heardAt_ = 0.0;
    Latest<Ordered> orders_;
    std::uint64_t ordered_ = 0;
    std::uint64_t obeyed_ = 0;
    std::atomic<bool> resync_ = false;
    /// A RaceCue, -1 for none
    std::atomic<int> cue_ = -1;
    std::uint64_t quantum_ = 0;
    /// Last, so that it stops before the rest goes
    std::optional<AudioOutput> output_;
};

} // namespace lcd
