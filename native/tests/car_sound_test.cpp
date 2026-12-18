#include "audio/car_sound.hpp"
#include "audio/sound_bank.hpp"
#include "audio/sound_file.hpp"
#include "audio/sound_graph.hpp"
#include "core/jsmath.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <numbers>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

// The car's sound next to the web's: drives scripted by tools/car-sound-reference.ts, played there by the web's own
// CarAudio in Chromium and here by audio/car_sound

namespace {

const std::filesystem::path kRepository = LCD_REPOSITORY;
const std::string kBank = "test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/audio/";
using Json = nlohmann::json;

std::vector<char> readFile(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    REQUIRE_MESSAGE(in, path.string());
    return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

std::shared_ptr<const lcd::SoundBuffer> decoded(const std::filesystem::path& path) {
    const std::vector<char> bytes = readFile(path);
    return std::make_shared<lcd::SoundBuffer>(lcd::decodeSound(std::as_bytes(std::span(bytes))));
}

lcd::CarSoundInputs inputsOf(const Json& f) {
    lcd::CarSoundInputs in;
    in.speedKmh = f.at("speedKmh");
    in.rpm = f.at("rpm");
    in.throttle = f.at("throttle");
    in.brake = f.at("brake");
    in.gear = f.at("gear");
    in.tcCut = f.at("tcCut");
    in.stalled = f.at("stalled");
    in.boostBar = f.at("boostBar");
    for (std::size_t i = 0; i < 4; i++) {
        in.slipRatios[i] = f.at("slipRatios")[i];
        in.slipAnglesDeg[i] = f.at("slipAnglesDeg")[i];
        in.loadsN[i] = f.at("loadsN")[i];
        in.suspensionMs[i] = f.at("suspensionMs")[i];
    }
    const std::string surface = f.at("surface");
    in.surface = surface == "grass"    ? lcd::CarSoundInputs::Surface::Grass
                 : surface == "runoff" ? lcd::CarSoundInputs::Surface::Runoff
                                       : lcd::CarSoundInputs::Surface::Asphalt;
    in.inside = f.at("interior");
    in.paused = f.at("paused");
    in.muted = f.at("muted");
    return in;
}

/// The tool's made-up engine loop for a layer: a tone at 110 (layer + 1) Hz and xorshift noise
std::shared_ptr<const lcd::SoundBuffer> madeUpLoop(std::size_t layer, std::size_t frames, double sampleRate) {
    auto buffer = std::make_shared<lcd::SoundBuffer>();
    buffer->sampleRate = sampleRate;
    buffer->channels.assign(1, std::vector<float>(frames));
    auto s = static_cast<std::uint32_t>(layer + 1);
    for (std::size_t n = 0; n < frames; n++) {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        const double noise = static_cast<double>(s) / 4294967296.0 * 2.0 - 1.0;
        buffer->channels[0][n] = static_cast<float>(
            0.5 * lcd::js::sin(2.0 * std::numbers::pi * 110.0 * static_cast<double>(layer + 1) *
                               static_cast<double>(n) / sampleRate) +
            0.25 * noise);
    }
    return buffer;
}

/// Hands the car its frames of the drive, one every `step` frames of sound
class Driver : public lcd::SoundControl {
public:
    Driver(lcd::CarSound& car, std::vector<lcd::CarSoundInputs> frames, int step, double sampleRate)
        : car_(car), frames_(std::move(frames)), quanta_(static_cast<std::size_t>(step / lcd::kQuantum)), seconds_(step / sampleRate) {}

    void beforeQuantum(double) noexcept override {
        if (quantum_ % quanta_ == 0 && quantum_ / quanta_ < frames_.size())
            car_.frame(frames_[quantum_ / quanta_], seconds_);
        quantum_++;
    }

private:
    lcd::CarSound& car_;
    std::vector<lcd::CarSoundInputs> frames_;
    std::size_t quanta_;
    double seconds_;
    std::size_t quantum_ = 0;
};

} // namespace

TEST_CASE("the car sounds as the web version's does in Chromium") {
    const Json all = Json::parse(readFile(kRepository / "native/tests/car_sound_scenarios.json"));
    const std::vector<char> raw = readFile(kRepository / "native/tests/car_sound_reference.f32");
    std::vector<float> reference(raw.size() / sizeof(float));
    std::memcpy(reference.data(), raw.data(), reference.size() * sizeof(float));
    const double sampleRate = all.at("sampleRate");
    const int step = all.at("step");
    const int kept = all.at("kept");
    const auto seed = all.at("seed").get<std::uint32_t>();
    REQUIRE(step % lcd::kQuantum == 0);

    // The tool's made-up engine loops in place of the bundled ones (those are converted from 44.1 kHz, which SDL
    // does as Chromium doesn't: sound_graph_test.cpp checks that)
    lcd::CarSoundFiles loops;
    for (std::size_t i = 0; i < loops.loops.size(); i++)
        loops.loops[i] = madeUpLoop(i, all.at("loopFrames"), sampleRate);

    std::size_t at = 0;
    for (const Json& drive : all.at("drives")) {
        const std::string name = drive.at("name");
        const std::string car = drive.at("car");
        const std::size_t count = drive.at("frames").size();
        CAPTURE(name);
        const std::size_t from = at;
        at += count * static_cast<std::size_t>(kept);
        REQUIRE(at <= reference.size());

        lcd::CarSoundFiles files;
        if (car == "scirocco") {
            files = loops;
        } else if (car == "bonneville") {
            if (!lcd::readsVorbis()) {
                MESSAGE("skipped, built without libvorbis: " << name);
                continue;
            }
            const std::vector<char> text = readFile(kRepository / kBank / "manifest.json");
            files.bank = lcd::readBankManifest(std::string_view(text.data(), text.size()));
            for (const auto& view : files.bank->engine)
                for (const auto& loop : view)
                    files.bankFiles[loop.file] = decoded(kRepository / kBank / loop.file);
        }
        lcd::CarSoundSource source;
        source.limiterRpm = drive.at("limiterRpm");
        if (drive.contains("physicsLimiterRpm"))
            source.physicsLimiterRpm = drive.at("physicsLimiterRpm").get<double>();
        std::vector<lcd::CarSoundInputs> frames;
        for (const Json& f : drive.at("frames"))
            frames.push_back(inputsOf(f));

        lcd::SoundGraph graph(sampleRate);
        lcd::CarSound sound(graph, graph.destination(), files, source, seed);
        CHECK(sound.usesBank() == (car == "bonneville"));
        Driver driver(sound, frames, step, sampleRate);
        graph.start(&driver);
        std::vector<float> stereo(static_cast<std::size_t>(step) * 2);
        double worst = 0.0;
        double loudest = 0.0;
        double squares = 0.0;
        std::size_t where = 0;
        // Samples more than 1e-6 off, and the steps they are in
        std::size_t over = 0;
        std::size_t stepsOver = 0;
        for (std::size_t k = 0; k < count; k++) {
            graph.render(stereo);
            const std::size_t overBefore = over;
            for (std::size_t i = 0; i < static_cast<std::size_t>(kept); i++) {
                const double ours = stereo[2 * i];
                CHECK(stereo[2 * i] == stereo[2 * i + 1]);
                const double theirs = reference[from + k * static_cast<std::size_t>(kept) + i];
                loudest = std::max(loudest, std::abs(theirs));
                squares += (ours - theirs) * (ours - theirs);
                if (std::abs(ours - theirs) > 1e-6)
                    over++;
                if (std::abs(ours - theirs) > worst) {
                    worst = std::abs(ours - theirs);
                    where = k * static_cast<std::size_t>(step) + i;
                }
            }
            if (over > overBefore)
                stepsOver++;
        }
        const double rms = std::sqrt(squares / static_cast<double>(count * static_cast<std::size_t>(kept)));
        MESSAGE(name << ": worst " << worst << " at frame " << where << ", rms " << rms << ", " << over << " samples over 1e-6 in "
                     << stepsOver << " steps, loudest " << loudest);
        // Chromium plays a sound bank's drives differently from run to run: once in a while a step or two of one
        // (128 samples each) differ by up to 1.3e-5, around a moment where a loop's voice wakes (perhaps its buffer
        // source, which plays silence for a quantum when it can't take its lock). The tool marks those drives
        // jittery, and they may be off by more than 1e-6 in 3 steps at most. Every other step, and every step of the
        // other drives, Chromium plays the same each time, to within 5e-8.
        if (drive.value("jittery", false)) {
            CHECK(worst < 3e-5);
            CHECK(stepsOver <= 3);
        } else {
            CHECK(worst < 1e-6);
        }
    }
    CHECK(at == reference.size());
}

TEST_CASE("a sound bank's manifest is read, or refused naming what is wrong") {
    const std::vector<char> text = readFile(kRepository / kBank / "manifest.json");
    const lcd::SoundBankManifest bank = lcd::readBankManifest(std::string_view(text.data(), text.size()));
    CHECK(bank.engine[lcd::kOutside].size() == 20);
    CHECK(bank.engine[lcd::kInside].size() == 20);
    CHECK(bank.flatEngine);
    CHECK(bank.manualShift);
    CHECK(bank.rpmFloor == 100.0);
    CHECK(bank.throttleGain[lcd::kOutside].has_value());

    const auto refusal = [](const std::string& json) {
        try {
            lcd::readBankManifest(json);
        } catch (const std::runtime_error& error) {
            return std::string(error.what());
        }
        return std::string("read");
    };
    const std::string loop = R"({"file": "a.ogg", "layer": "on", "rpm": 1000})";
    const std::string engine = R"("engine": {"ext": [)" + loop + R"(], "int": [)" + loop + "]}";
    CHECK(refusal("{" + engine + "}") == "read");
    CHECK(refusal("[]") == "Sound bank: manifest.json is not a JSON object");
    CHECK(refusal("{}") == "Sound bank: manifest.json can't be played:\n  engine: missing");
    CHECK(refusal("{" + engine + R"(, "granular": {}, "wind": {"file": "w.ogg"}})") ==
          "Sound bank: manifest.json can't be played:\n  granular: not played here yet\n  wind: not played here yet");
    CHECK(refusal("{" + engine + R"(, "oneshots": [{"file": "pop.ogg"}]})").ends_with("oneshots: not played here yet"));
    CHECK(refusal(R"({"engine": {"ext": [], "int": [{"file": "../x.ogg", "layer": "up", "rpm": -1}]}})") ==
          "Sound bank: manifest.json can't be played:\n  engine.ext: no loops\n  engine.int[0].file: not a file name "
          "in the bank's folder\n  engine.int[0].layer: neither \"on\" nor \"off\"\n  engine.int[0].rpm: missing, or not "
          "above 0");
    CHECK(refusal("{" + engine + R"(, "shift": {"style": "manual", "throttleCut": true}})")
              .ends_with("shift.throttleCut: not played here yet"));
    CHECK(refusal("{" + engine + R"(, "throttleCurve": {"ext": [[0, 0], [1, "x"]]}})")
              .ends_with("throttleCurve.ext: not a table of [x, y] points"));
}

TEST_CASE("tables are read as the web's lerpTable reads them") {
    const lcd::SoundTable table{{0.0, 1.0}, {1.0, 3.0}, {1.0, 5.0}, {2.0, 4.0}};
    CHECK(lcd::lerpTable({}, 0.7) == 0.7);
    CHECK(lcd::lerpTable(table, -1.0) == 1.0);
    CHECK(lcd::lerpTable(table, 0.5) == 2.0);
    CHECK(lcd::lerpTable(table, 1.0) == 3.0);
    CHECK(lcd::lerpTable(table, 1.5) == 4.5);
    CHECK(lcd::lerpTable(table, 9.0) == 4.0);
}
