#include "audio/car_sound_files.hpp"
#include "audio/car_sound_player.hpp"
#include "audio/sound_graph.hpp"
#include "audio/spotter.hpp"
#include "made_up_sound.hpp"

#include <SDL3/SDL_hints.h>
#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <random>
#include <string>
#include <thread>
#include <utility>
#include <vector>

// The spotter next to the web's: made-up moments of traffic from tools/spotter-reference.ts, what the web's
// own SpotterEngine calls in them, and what that sounds like in Chromium

namespace {

using Json = nlohmann::json;

std::vector<char> readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE_MESSAGE(in, path.string());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

/// Hands over the orders, each at the start of its frame of `step` frames of sound
class Driver : public lcd::SoundControl {
public:
    Driver(lcd::SpotterVoice& voice, std::vector<std::vector<lcd::SpotterOrder>> orders, int step)
        : voice_(voice), orders_(std::move(orders)), quanta_(static_cast<std::size_t>(step / lcd::kQuantum)) {
    }

    void beforeQuantum(double) noexcept override {
        if (quantum_ % quanta_ == 0 && quantum_ / quanta_ < orders_.size())
            for (const lcd::SpotterOrder& order : orders_[quantum_ / quanta_])
                voice_.take(order);
        quantum_++;
    }

private:
    lcd::SpotterVoice& voice_;
    std::vector<std::vector<lcd::SpotterOrder>> orders_;
    std::size_t quanta_;
    std::size_t quantum_ = 0;
};

} // namespace

TEST_CASE("the spotter calls what the web version's does, and sounds like it") {
    // (LCD_SPOTTER_REFERENCE: another folder's, for a trial)
    const char* other = std::getenv("LCD_SPOTTER_REFERENCE");
    const std::filesystem::path folder = other != nullptr
                                             ? std::filesystem::path(other)
                                             : std::filesystem::path(LCD_REPOSITORY) / "native/tests";
    const Json all = Json::parse(readFile(folder / "spotter_reference.json"));
    const std::vector<char> raw = readFile(folder / "spotter_reference.f32");
    std::vector<float> reference(raw.size() / sizeof(float));
    std::memcpy(reference.data(), raw.data(), reference.size() * sizeof(float));
    const double sampleRate = all.at("sampleRate");
    const int step = all.at("step");
    const auto kept = all.at("kept").get<std::size_t>();
    lcd::SpotterClips clips;
    for (std::size_t voice = 0; voice < clips.size(); voice++)
        for (std::size_t call = 0; call < lcd::kSpotterCalls; call++)
            clips[voice][call] = lcd::test::madeUpSound(all.at("clips")[voice][call], sampleRate);

    std::size_t at = 0;
    for (const Json& scene : all.at("scenes")) {
        const std::string name = scene.at("name");
        CAPTURE(name);
        lcd::Spotter spotter;
        std::vector<std::vector<lcd::SpotterOrder>> orders;
        std::vector<std::pair<int, int>> calls;
        for (const Json& f : scene.at("frames")) {
            auto& mine = orders.emplace_back();
            const auto k = static_cast<int>(orders.size()) - 1;
            if (f.contains("reset")) {
                spotter.reset();
                mine.push_back({});
            }
            std::vector<lcd::Vector3> cars;
            for (const Json& c : f.at("cars"))
                cars.push_back({c[0], c[1], c[2]});
            const Json &p = f.at("p"), &q = f.at("q");
            const lcd::Spotter::Said said =
                spotter.update(f.at("ms").get<double>() / 1000.0, {p[0], p[1], p[2]},
                               {q[0], q[1], q[2], q[3]}, f.at("speed"), cars);
            lcd::SpotterOrder order{.call = {},
                                    .voice = f.at("voice"),
                                    .volume = f.at("volume"),
                                    .radio = f.at("radio").get<bool>(),
                                    .delay = 0.0};
            if (said.cut)
                mine.push_back(order);
            if (said.call) {
                order.call = said.call;
                mine.push_back(order);
                calls.emplace_back(k, static_cast<int>(*said.call));
            }
            if (f.contains("blue")) {
                order.call = lcd::SpotterCall::BlueFlag;
                order.delay = f.at("blue");
                mine.push_back(order);
                calls.emplace_back(k, static_cast<int>(*order.call));
            }
        }
        CHECK(Json(calls) == scene.at("calls"));
        CHECK(calls.size() > 10);

        const std::size_t count = orders.size();
        REQUIRE(at + count * kept <= reference.size());
        lcd::SoundGraph graph(sampleRate);
        lcd::SpotterVoice voice(graph, graph.destination(), clips, all.at("seed"));
        Driver driver(voice, std::move(orders), step);
        graph.start(&driver);
        std::vector<float> stereo(static_cast<std::size_t>(step) * 2);
        double worst = 0.0;
        double loudest = 0.0;
        std::size_t where = 0;
        for (std::size_t k = 0; k < count; k++) {
            graph.render(stereo);
            for (std::size_t i = 0; i < kept; i++) {
                const double web = reference[at + k * kept + i];
                loudest = std::max(loudest, std::abs(web));
                if (const double off = std::abs(stereo[2 * i] - web); off > worst) {
                    worst = off;
                    where = k;
                }
            }
        }
        at += count * kept;
        MESSAGE(name << ": worst " << worst << " in step " << where << ", loudest " << loudest);
        CHECK(worst < 2e-6);
        CHECK(loudest > 0.1);
    }
    CHECK(at == reference.size());
}

TEST_CASE("every voice of the spotter has every call") {
    for (const auto& voice : lcd::spotterClips())
        for (const auto& clip : voice) {
            REQUIRE(clip != nullptr);
            CHECK(clip->channels.size() == 1);
            CHECK(clip->seconds() > 0.3);
            CHECK(clip->seconds() < 3.0);
            CHECK(*std::ranges::max_element(clip->channels[0]) > 0.1F);
        }
}

TEST_CASE("the drive's player plays the other cars and the spotter as it is told") {
    // Into a file, in place of a device
    const std::filesystem::path file =
        std::filesystem::temp_directory_path() / ("lcd-sound-" + std::to_string(std::random_device{}()));
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "disk");
    SDL_SetHint(SDL_HINT_AUDIO_DISK_OUTPUT_FILE, file.string().c_str());
    // How much of it has passed when it is last heard
    double quietFrom = 0.0;
    // How loud the left and the right are at most
    const auto heard = [&](const std::function<void(lcd::CarSoundPlayer&)>& tell) {
        {
            const lcd::ModelSound own{std::make_shared<lcd::CarSoundFiles>(lcd::bundledLoops()), {}};
            lcd::CarSoundPlayer player({&own, 1}, 0, 3);
            lcd::CarSoundInputs mine;
            mine.stalled = true;
            player.set(mine);
            for (int i = 0; i < 70; i++) {
                tell(player);
                std::this_thread::sleep_for(std::chrono::milliseconds(16));
            }
        }
        const std::vector<char> raw = readFile(file);
        std::vector<float> samples(raw.size() / sizeof(float));
        std::memcpy(samples.data(), raw.data(), samples.size() * sizeof(float));
        std::array<double, 2> most{};
        for (std::size_t i = 0; i < samples.size(); i++)
            if (std::abs(samples[i]) > 1e-4f)
                quietFrom = static_cast<double>(i) / static_cast<double>(samples.size());
        for (std::size_t i = 0; i < samples.size(); i++)
            most[i % 2] = std::max(most[i % 2], std::abs(static_cast<double>(samples[i])));
        return most;
    };
    const auto nothing = heard([](lcd::CarSoundPlayer&) {});
    lcd::HeardCars cars;
    cars.on = true;
    cars.count = 1;
    cars.cars[0].position = {10.0, 0.0, 0.0};
    cars.cars[0].rpm = 7000.0;
    cars.cars[0].gear = 3;
    cars.cars[0].throttle = 1.0;
    const auto beside = heard([&](lcd::CarSoundPlayer& player) { player.hear(cars, 0.016); });
    const auto called = heard([told = false](lcd::CarSoundPlayer& player) mutable {
        if (!std::exchange(told, true))
            player.order({.call = lcd::SpotterCall::CarLeft, .radio = false});
    });
    // Once: its last tenth of a second is over well before the end
    CHECK(quietFrom < 0.9);
    const auto cut = heard([told = 0](lcd::CarSoundPlayer& player) mutable {
        if (told++ == 0)
            player.order({.call = lcd::SpotterCall::CarLeft, .radio = false, .delay = 0.3});
        else if (told == 6)
            player.order({});
    });
    std::filesystem::remove(file);
    SDL_ResetHint(SDL_HINT_AUDIO_DRIVER);
    SDL_ResetHint(SDL_HINT_AUDIO_DISK_OUTPUT_FILE);
    MESSAGE("nothing " << nothing[0] << ", a car " << beside[0] << " and " << beside[1] << ", a call "
                       << called[0] << ", one cut " << cut[0]);
    CHECK(beside[1] > 1.5 * beside[0]);
    CHECK(beside[1] > 5.0 * nothing[1]);
    CHECK(called[0] > 5.0 * nothing[0]);
    CHECK(cut[0] < 0.1 * called[0]);
}

TEST_CASE("the spotter says that a car is still there once for each time") {
    lcd::Spotter spotter;
    int stillThere = 0;
    double now = 10.0;
    const auto drive = [&](double seconds, double across) {
        const std::array others{lcd::Vector3{across, 0.0, 0.0}};
        for (double t = 0.0; t < seconds; t += 0.02) {
            now += 0.02;
            if (spotter.update(now, {}, {}, 40.0, others).call == lcd::SpotterCall::StillThere)
                stillThere++;
        }
    };
    drive(20.0, 2.0);
    CHECK(stillThere == 1);
    drive(3.0, 30.0);
    drive(20.0, 2.0);
    CHECK(stillThere == 2);
}
