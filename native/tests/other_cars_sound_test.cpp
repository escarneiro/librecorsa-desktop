#include "audio/bundled_loops.hpp"
#include "audio/car_sound_files.hpp"
#include "audio/clip_sound.hpp"
#include "audio/other_cars_sound.hpp"
#include "audio/sound_bank.hpp"
#include "audio/sound_graph.hpp"
#include "made_up_sound.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// The other cars' sound next to the web's: moments of traffic scripted by
// tools/other-cars-sound-reference.ts, played there by the web's own OpponentAudio in Chromium

namespace {

using Json = nlohmann::json;

std::vector<char> readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE_MESSAGE(in, path.string());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

lcd::Vector3 vectorOf(const Json& v) {
    return {v[0], v[1], v[2]};
}

lcd::Quaternion turnOf(const Json& q) {
    return {q[0], q[1], q[2], q[3]};
}

lcd::HeardCars heardIn(const Json& f) {
    lcd::HeardCars out;
    out.on = f.at("on");
    out.inside = f.at("inside");
    out.plain = f.at("plain");
    out.ears = vectorOf(f.at("ears"));
    const lcd::Quaternion look = turnOf(f.at("look"));
    out.right = rotated({1.0, 0.0, 0.0}, look);
    out.up = rotated({0.0, 1.0, 0.0}, look);
    out.back = rotated({0.0, 0.0, 1.0}, look);
    for (const Json& c : f.at("cars")) {
        lcd::HeardCar& car = out.cars.at(out.count++);
        car.id = c.at("id");
        car.sound = c.at("sound");
        car.position = vectorOf(c.at("p"));
        car.velocity = vectorOf(c.at("v"));
        car.orientation = turnOf(c.at("q"));
        car.throttle = c.at("throttle");
        for (std::size_t i = 0; i < 4; i++)
            car.wheelRpms[i] = c.at("wheels")[i];
        car.rpm = c.at("rpm");
        car.gear = c.at("gear");
        car.touched = c.at("touched");
    }
    return out;
}

/// Hands them over, a moment every `step` frames of sound
class Driver : public lcd::SoundControl {
public:
    Driver(lcd::OtherCarsSound& sound, std::vector<lcd::HeardCars> frames, int step, double sampleRate)
        : sound_(sound), frames_(std::move(frames)), quanta_(static_cast<std::size_t>(step / lcd::kQuantum)),
          seconds_(step / sampleRate) {}

    void beforeQuantum(double) noexcept override {
        if (quantum_ % quanta_ == 0 && quantum_ / quanta_ < frames_.size())
            sound_.frame(frames_[quantum_ / quanta_], seconds_);
        quantum_++;
    }

private:
    lcd::OtherCarsSound& sound_;
    std::vector<lcd::HeardCars> frames_;
    std::size_t quanta_;
    double seconds_;
    std::size_t quantum_ = 0;
};

} // namespace

TEST_CASE("the other cars sound as the web version's do in Chromium") {
    // (LCD_OTHER_CARS_REFERENCE: another folder's, for a trial)
    const char* other = std::getenv("LCD_OTHER_CARS_REFERENCE");
    const std::filesystem::path folder = other != nullptr
                                             ? std::filesystem::path(other)
                                             : std::filesystem::path(LCD_REPOSITORY) / "native/tests";
    const Json all = Json::parse(readFile(folder / "other_cars_sound.json"));
    const std::vector<char> raw = readFile(folder / "other_cars_sound.f32");
    std::vector<float> reference(raw.size() / sizeof(float));
    std::memcpy(reference.data(), raw.data(), reference.size() * sizeof(float));
    const double sampleRate = all.at("sampleRate");
    const int step = all.at("step");
    const auto kept = all.at("kept").get<std::size_t>();

    std::vector<lcd::ModelSound> sounds;
    for (const Json& sound : all.at("sounds")) {
        auto files = std::make_shared<lcd::CarSoundFiles>();
        files->bank = lcd::readBankManifest(sound.at("bank").at("manifest").dump());
        for (const Json& file : sound.at("bank").at("files"))
            files->bankFiles[file.at("name")] = lcd::test::madeUpSound(file, sampleRate);
        lcd::CarSoundSource source;
        source.limiterRpm = sound.at("limiterRpm");
        if (sound.contains("physicsLimiterRpm"))
            source.physicsLimiterRpm = sound.at("physicsLimiterRpm").get<double>();
        sounds.push_back({std::move(files), source});
    }

    std::size_t at = 0;
    for (const Json& scene : all.at("scenes")) {
        const std::string name = scene.at("name");
        CAPTURE(name);
        std::vector<lcd::HeardCars> frames;
        for (const Json& f : scene.at("frames"))
            frames.push_back(heardIn(f));
        const std::size_t count = frames.size();
        REQUIRE(at + 2 * count * kept <= reference.size());

        lcd::SoundGraph graph(sampleRate);
        lcd::OtherCarsSound sound(graph, graph.destination(), sounds, all.at("seed"));
        Driver driver(sound, std::move(frames), step, sampleRate);
        graph.start(&driver);
        std::vector<float> stereo(static_cast<std::size_t>(step) * 2);
        double worst = 0.0;
        double loudest = 0.0;
        double apart = 0.0;
        std::size_t where = 0;
        std::size_t over = 0;
        for (std::size_t k = 0; k < count; k++) {
            graph.render(stereo);
            for (std::size_t i = 0; i < kept; i++) {
                const float* theirs = reference.data() + at + k * kept + i;
                const std::array<double, 2> web{theirs[0], theirs[count * kept]};
                for (std::size_t side = 0; side < 2; side++) {
                    const double off = std::abs(stereo[2 * i + side] - web[side]);
                    loudest = std::max(loudest, std::abs(web[side]));
                    if (off > 1e-6)
                        over++;
                    if (off > worst) {
                        worst = off;
                        where = k;
                    }
                }
                apart = std::max(apart, std::abs(web[0] - web[1]));
            }
        }
        at += 2 * count * kept;
        MESSAGE(name << ": worst " << worst << " in step " << where << ", " << over << " over 1e-6, loudest "
                     << loudest);
        CHECK(worst < 5e-6);
        CHECK(apart > 0.05);
    }
    CHECK(at == reference.size());
}

TEST_CASE("a car without a bank is heard on the side that it is on, in a clip too, until it is far off") {
    constexpr double kRate = 48000.0;
    constexpr std::size_t kPicture = 800;
    auto loops = std::make_shared<lcd::CarSoundFiles>(lcd::bundledLoops());
    const lcd::ModelSound own{loops, {}};
    // The player's own engine is off
    lcd::CarSoundInputs mine;
    mine.stalled = true;
    // Left and right, over half a second
    const auto heard = [&](double x, bool on) {
        lcd::ClipSound clip({&own, 1}, 0, 11);
        lcd::HeardCars cars;
        cars.on = on;
        cars.count = 1;
        cars.cars[0].position = {x, 0.0, -2.0};
        cars.cars[0].rpm = 6500.0;
        cars.cars[0].gear = 3;
        cars.cars[0].throttle = 1.0;
        std::vector<float> piece(kPicture * 2);
        std::array<double, 2> loud{};
        for (int i = 0; i < 60; i++) {
            clip.set(mine);
            clip.hear(cars, static_cast<double>(kPicture) / kRate);
            clip.render(piece);
            for (std::size_t s = 0; i >= 30 && s < piece.size(); s++)
                loud[s % 2] += piece[s] * piece[s];
        }
        return loud;
    };
    const auto left = heard(-12.0, true);
    const auto right = heard(12.0, true);
    const auto off = heard(12.0, false);
    const auto far = heard(460.0, true);
    const auto further = heard(120.0, true);
    CHECK(left[0] > 2.0 * left[1]);
    CHECK(right[1] > 2.0 * right[0]);
    CHECK(right[1] > 20.0 * off[1]);
    CHECK(far == off);
    CHECK(further[1] < 0.1 * right[1]);
}

TEST_CASE("the built-in loops stand in for a bank that a car hasn't") {
    lcd::CarSoundFiles with;
    with.bank.emplace();
    const std::vector<lcd::ModelSound> given{{std::make_shared<lcd::CarSoundFiles>(lcd::bundledLoops()), {}},
                                             {std::make_shared<lcd::CarSoundFiles>(with), {}},
                                             {std::make_shared<lcd::CarSoundFiles>(), {}}};
    const std::vector<lcd::ModelSound> made = lcd::outsidesOf(given);
    REQUIRE(made.size() == 3);
    CHECK(made[1].files == given[1].files);
    CHECK(!made[2].files->bank);
    REQUIRE(made[0].files->bank);
    const lcd::SoundBankManifest& bank = *made[0].files->bank;
    CHECK(bank.rpmFloor == 4000.0);
    const auto& loops = bank.engine[lcd::kOutside];
    REQUIRE(loops.size() == 5);
    for (std::size_t i = 0; i < loops.size(); i++) {
        CHECK(loops[i].on == (i < 4));
        CHECK(loops[i].key == lcd::kBundledLoops[i].baseRpm);
        CHECK(made[0].files->bankFiles.at(loops[i].file) == given[0].files->loops[i]);
        // Loudest about its own middle
        const auto& loudest =
            *std::ranges::max_element(loops[i].gain, {}, [](const auto& at) { return at[1]; });
        CHECK(std::abs(loudest[0] - lcd::kBundledLoops[i].centerRpm) < (i < 4 ? 51.0 : 1500.0));
        CHECK(loudest[1] == doctest::Approx(i < 4 ? 0.42 : 0.24).epsilon(0.05));
    }
    // The engine's by the pedal, the overrun's without it
    const auto& pedal = bank.throttleGain[lcd::kOutside];
    REQUIRE(pedal);
    CHECK(pedal->on.front()[1] == 0.35);
    CHECK(pedal->on.back()[1] == 1.0);
    CHECK(pedal->off.front()[1] == 1.0);
    CHECK(pedal->off.back()[1] == 0.0);
}

TEST_CASE("a car of which only the speed is known changes gear by it, and keeps its gear at a steady speed") {
    // Of a car with fewer revs, six gears up to 78 m/s
    CHECK(lcd::nominalGear(0.0, 8000.0, 1).gear == 1);
    CHECK(lcd::nominalGear(0.0, 8000.0, 1).rpm == doctest::Approx(2560.0));
    lcd::NominalGear at;
    for (double speed = 0.0; speed <= 78.0; speed += 0.25)
        at = lcd::nominalGear(speed, 8000.0, at.gear);
    CHECK(at.gear == 6);
    CHECK(at.rpm == doctest::Approx(8000.0));
    CHECK(lcd::nominalGear(60.0, 8000.0, 5).gear == 6);
    CHECK(lcd::nominalGear(60.0, 8000.0, 6).gear == 6);
    CHECK(lcd::nominalGear(40.0, 8000.0, 6).gear == 5);
    // And eight of one with more
    CHECK(lcd::nominalGear(95.0, 12000.0, 8).rpm == doctest::Approx(12000.0));
    CHECK(lcd::nominalGear(95.0, 12000.0, 7).gear == 8);
}
