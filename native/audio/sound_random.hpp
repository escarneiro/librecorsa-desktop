#pragma once

#include <cstdint>

namespace lcd {

/// The car sound's chance (its noise, where each loop starts playing): mulberry32, which
/// tools/car-sound-reference.ts puts in place of the web's Math.random, so that both play the same sound from a
/// seed
class SoundRandom {
public:
    explicit SoundRandom(std::uint32_t seed) : state_(seed) {}

    /// 0 to 1, 1 left out
    double next() {
        state_ += 0x6d2b79f5u;
        std::uint32_t t = (state_ ^ (state_ >> 15)) * (1u | state_);
        t = (t + (t ^ (t >> 7)) * (61u | t)) ^ t;
        return static_cast<double>(t ^ (t >> 14)) / 4294967296.0;
    }

private:
    std::uint32_t state_;
};

} // namespace lcd
