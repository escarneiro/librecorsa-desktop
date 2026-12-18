#include "audio/tone.hpp"

#include <SDL3/SDL.h>
#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numbers>
#include <thread>
#include <vector>

using namespace std::chrono_literals;

TEST_CASE("the tone fades in, holds, fades out and never jumps") {
    lcd::Tone tone;
    std::vector<float> sound(2 * lcd::kSampleRate);
    const std::span<float> all(sound);
    const auto loudest = [](std::span<const float> part) { return *std::ranges::max_element(part); };
    tone.render(all.first(1000));
    CHECK(loudest(all.first(1000)) == 0.0F);
    tone.setPlaying(true);
    // In uneven portions, as the sound system may ask
    tone.render(all.subspan(1000, 30'002));
    tone.render(all.subspan(31'002, 20'000));
    tone.setPlaying(false);
    tone.render(all.subspan(51'002));
    CHECK(loudest(all.subspan(20'000, 20'000)) == doctest::Approx(lcd::Tone::kLoudness).epsilon(0.001));
    CHECK(loudest(all.last(20'000)) == 0.0F);
    const double steepest =
        lcd::Tone::kLoudness * 2.0 * std::numbers::pi * lcd::Tone::kHertz / lcd::kSampleRate;
    double jump = 0.0;
    bool bothSides = true;
    for (std::size_t i = 2; i + 1 < sound.size(); i += 2) {
        jump = std::max(jump, static_cast<double>(std::fabs(sound[i] - sound[i - 2])));
        bothSides = bothSides && sound[i] == sound[i + 1];
    }
    CHECK(jump < 1.05 * steepest);
    CHECK(bothSides);
}

TEST_CASE("a gap is counted when the sound thread is kept waiting") {
    lcd::GapCounter counter;
    auto now = lcd::GapCounter::Clock::time_point{} + 1h;
    for (const auto wait : {0ms, 10ms, 14ms, 6ms, 10ms}) {
        now += wait;
        counter.asked(0.010, now);
    }
    CHECK(counter.gaps() == 0);
    now += 30ms;
    counter.asked(0.010, now);
    CHECK(counter.gaps() == 1);
    now += 10ms;
    counter.asked(0.010, now);
    CHECK(counter.gaps() == 1);
}

TEST_CASE("an output asks its source for sound until it is gone, without SDL's video") {
    class Counting : public lcd::AudioSource {
    public:
        void render(std::span<float> stereo) noexcept override {
            std::ranges::fill(stereo, 0.0F);
            frames += static_cast<int>(stereo.size() / 2);
        }
        std::atomic<int> frames = 0;
    };
    // Plays to nowhere, at the right speed
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    Counting source;
    {
        const lcd::AudioOutput output(source);
        std::this_thread::sleep_for(300ms);
        CHECK(SDL_WasInit(SDL_INIT_VIDEO) == 0);
    }
    const int frames = source.frames;
    CHECK(frames > lcd::kSampleRate / 10);
    CHECK(frames < lcd::kSampleRate);
    std::this_thread::sleep_for(50ms);
    CHECK(source.frames == frames);

    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "no such driver");
    CHECK_THROWS_AS(lcd::AudioOutput{source}, std::runtime_error);
    SDL_ResetHint(SDL_HINT_AUDIO_DRIVER);
}
