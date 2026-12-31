#include "audio/car_sound.hpp"
#include "audio/car_sound_files.hpp"
#include "audio/car_sound_player.hpp"
#include "audio/clip_sound.hpp"
#include "audio/sound_bank.hpp"
#include "audio/sound_buffer.hpp"
#include "audio/sound_graph.hpp"
#include "core/jsmath.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <numbers>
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

lcd::CarSoundInputs inputsOf(const Json& f) {
    lcd::CarSoundInputs in;
    in.speedKmh = f.at("speedKmh");
    in.rpm = f.at("rpm");
    in.throttle = f.at("throttle");
    in.brake = f.at("brake");
    in.gear = f.at("gear");
    in.tcCut = f.at("tcCut");
    in.tcActive = f.at("tcActive");
    in.shaftSpeed = f.at("shaftRadS");
    in.shaftTorque = f.at("shaftNm");
    in.stalled = f.at("stalled");
    in.boostBar = f.at("boostBar");
    for (std::size_t i = 0; i < 4; i++) {
        in.slipRatios[i] = f.at("slipRatios")[i];
        in.slipAnglesDeg[i] = f.at("slipAnglesDeg")[i];
        in.loadsN[i] = f.at("loadsN")[i];
        in.combinedSlips[i] = f.at("combinedSlips")[i];
        in.brakeTempsC[i] = f.at("brakeTempsC")[i];
        in.tyreDirt[i] = f.at("tyreDirt")[i];
        in.suspensionMs[i] = f.at("suspensionMs")[i];
    }
    const std::string surface = f.at("surface");
    const auto named = [](const std::string& name) {
        return name == "grass"    ? lcd::CarSoundInputs::Surface::Grass
               : name == "runoff" ? lcd::CarSoundInputs::Surface::Runoff
               : name == "kerb"   ? lcd::CarSoundInputs::Surface::Kerb
                                  : lcd::CarSoundInputs::Surface::Asphalt;
    };
    in.surface = named(surface);
    for (std::size_t i = 0; i < 4; i++)
        in.wheelSurfaces[i] = f.contains("wheelSurfaces") ? named(f.at("wheelSurfaces")[i]) : in.surface;
    in.kerbVolume = f.value("kerbVolume", 1.0);
    in.along = f.at("along");
    in.brakeBiasPct = f.value("brakeBiasPct", 56.0);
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

/// A made-up bank's file: a tone and xorshift noise, the same in each channel (the tool's `madeUpSound`)
std::shared_ptr<const lcd::SoundBuffer> madeUpSound(const Json& file, double sampleRate) {
    auto buffer = std::make_shared<lcd::SoundBuffer>();
    buffer->sampleRate = sampleRate;
    const std::size_t frames = file.at("frames");
    const double tone = file.at("tone");
    std::vector<float> samples(frames);
    auto s = file.at("seed").get<std::uint32_t>();
    for (std::size_t n = 0; n < frames; n++) {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        const double noise = static_cast<double>(s) / 4294967296.0 * 2.0 - 1.0;
        samples[n] = static_cast<float>(
            0.5 * lcd::js::sin(2.0 * std::numbers::pi * tone * static_cast<double>(n) / sampleRate) + 0.25 * noise);
    }
    buffer->channels.assign(file.at("channels").get<std::size_t>(), samples);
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
    // (LCD_CAR_SOUND_REFERENCE: another folder's, for a trial)
    const char* other = std::getenv("LCD_CAR_SOUND_REFERENCE");
    const std::filesystem::path folder = other != nullptr ? std::filesystem::path(other) : kRepository / "native/tests";
    const Json all = Json::parse(readFile(folder / "car_sound_scenarios.json"));
    const std::vector<char> raw = readFile(folder / "car_sound_reference.f32");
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
        const bool stereoDrive = drive.value("stereo", false);
        const std::size_t oneSide = count * static_cast<std::size_t>(kept);
        at += oneSide * (stereoDrive ? 2 : 1);
        REQUIRE(at <= reference.size());

        lcd::CarSoundFiles files;
        if (car == "scirocco") {
            files = loops;
        } else if (car == "local") {
            files = lcd::bankFiles(drive.at("folder").get<std::string>());
        } else if (car == "madeup") {
            // A made-up bank, or the Bonneville's manifest: made-up files either way, so that no decoder's build
            // comes into it (see the tool; decoding is checked in sound_graph_test.cpp)
            files.bank = lcd::readBankManifest(drive.at("bank").at("manifest").dump());
            for (const Json& file : drive.at("bank").at("files"))
                if (file.at("present"))
                    files.bankFiles[file.at("name")] = madeUpSound(file, sampleRate);
        }
        lcd::CarSoundSource source;
        source.limiterRpm = drive.at("limiterRpm");
        source.closed = !drive.value("open", false);
        if (drive.contains("physicsLimiterRpm"))
            source.physicsLimiterRpm = drive.at("physicsLimiterRpm").get<double>();
        std::vector<lcd::CarSoundInputs> frames;
        for (const Json& f : drive.at("frames"))
            frames.push_back(inputsOf(f));
        for (lcd::CarSoundInputs& f : frames)
            f.kerbRidgeM = drive.value("kerbRidgeM", 0.65);

        lcd::SoundGraph graph(sampleRate);
        lcd::CarSound sound(graph, graph.destination(), files, source, seed);
        CHECK(sound.usesBank() == (car == "madeup" || car == "local"));
        Driver driver(sound, frames, step, sampleRate);
        graph.start(&driver);
        std::vector<float> stereo(static_cast<std::size_t>(step) * 2);
        // Chromium's own spread in each step of a bank's drive (see the tool)
        std::vector<double> spread(count, 0.0);
        if (drive.contains("spread"))
            for (const auto& [index, off] : drive.at("spread").items())
                spread.at(std::stoul(index)) = off.get<double>();
        double worst = 0.0;
        double loudest = 0.0;
        // Left from right, in the web's
        double apart = 0.0;
        double squares = 0.0;
        std::size_t where = 0;
        // Samples more than 1e-6 off, and the steps they are in; steps more off than Chromium varies there
        std::size_t over = 0;
        std::size_t stepsOver = 0;
        std::size_t beyond = 0;
        for (std::size_t k = 0; k < count; k++) {
            graph.render(stereo);
            const std::size_t overBefore = over;
            double stepWorst = 0.0;
            for (std::size_t i = 0; i < static_cast<std::size_t>(kept); i++) {
                double ours = stereo[2 * i];
                double theirs = reference[from + k * static_cast<std::size_t>(kept) + i];
                if (stereoDrive) {
                    // The side that is more off
                    const double right = stereo[2 * i + 1];
                    const double theirRight =
                        reference[from + oneSide + k * static_cast<std::size_t>(kept) + i];
                    apart = std::max(apart, std::abs(theirs - theirRight));
                    if (std::abs(right - theirRight) > std::abs(ours - theirs)) {
                        ours = right;
                        theirs = theirRight;
                    }
                } else {
                    CHECK(stereo[2 * i] == stereo[2 * i + 1]);
                }
                loudest = std::max(loudest, std::abs(theirs));
                squares += (ours - theirs) * (ours - theirs);
                stepWorst = std::max(stepWorst, std::abs(ours - theirs));
                if (std::abs(ours - theirs) > 1e-6)
                    over++;
                if (std::abs(ours - theirs) > worst) {
                    worst = std::abs(ours - theirs);
                    where = k * static_cast<std::size_t>(step) + i;
                }
            }
            if (over > overBefore)
                stepsOver++;
            if (stepWorst > 1e-6 + 2.0 * spread[k]) {
                beyond++;
                MESSAGE(name << ": step " << k << " (" << static_cast<double>(k * static_cast<std::size_t>(step)) / sampleRate
                             << " s) is " << stepWorst << " off, Chromium varies by " << spread[k] << " there");
            }
        }
        const double rms = std::sqrt(squares / static_cast<double>(count * static_cast<std::size_t>(kept)));
        MESSAGE(name << ": worst " << worst << " at frame " << where << ", rms " << rms << ", " << over
                     << " samples over 1e-6 in " << stepsOver << " steps, loudest " << loudest);
        // Every step within 1e-6 of what Chromium played, or within twice what Chromium itself varies by there
        CHECK(beyond == 0);
        CHECK((apart > 0.01) == stereoDrive);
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
    // Every part the web version reads: those it plays for the player's car are played, the others read past
    const std::string whole = "{" + engine + R"(,
        "source": "made up", "loopSeconds": 2, "silentEvents": [], "limiterParamEffect": {}, "engineFront": [],
        "throttleGainFront": {}, "cone": {}, "mgu": {}, "granular": {"tracks": []},
        "turbo": [{"file": "t.ogg", "layer": "on", "boost": 1.2}],
        "transmission": [{"file": "g.ogg", "layer": "on", "drivetrainSpeed": 70, "gain": [[0, 1]],
                          "eq": [{"db": [0, -3, 2], "hz": [400, 3000], "slope": 1}]}],
        "transmissionMix": {"throttleGain": [[0, 0.5], [1, 1]], "view": {"int": 2}, "maxSpeed": 250},
        "oneshots": [{"file": "p.ogg", "role": "pop_ext", "gain": 0.5}],
        "backfire": {"triggerGas": 0.8, "maxGas": 0.1, "minRpm": 3000, "maxRpm": 7000,
                     "throttleGain": {"ext": [[0, 1]], "int": [[0, 1]]}, "chance": {"ext": 0.5}},
        "rpmShots": {"ext": [{"file": "r.ogg", "rpm": 7000, "range": [6000, null], "gain": [], "throttle": []}]},
        "skid": {"int": {"file": "s.ogg", "gain": 0.7}},
        "tractionControl": {"file": "c.ogg", "gain": {"ext": 1}, "release": [[0, 1], [0.2, 0]]},
        "wind": {"file": "w.ogg", "gain": [[0, 0], [300, 1]], "view": {"ext": 1, "int": 0.5}},
        "bodywork": {"file": "b.ogg", "param": "bodywork"},
        "shift": {"style": "sequential", "throttleCut": true, "blip": {"level": 0.6, "riseS": 0.02, "holdS": 0.05, "endS": 0.1}},
        "loadFilter": {"coastHz": 900, "loadHz": 6000}, "viewTone": {"int": {"peakHz": 200, "peakDb": 4, "shelfHz": 3000, "shelfDb": -6}},
        "lift": {"popMinRpm": 6000, "crackleMinRpm": 6500, "downshiftPopChance": 0.4}, "limiterRetriggerS": 0.7})";
    const lcd::SoundBankManifest read = lcd::readBankManifest(whole);
    CHECK(read.turbo.size() == 1);
    CHECK(read.transmission.at(0).eq.at(0).db[1] == -3.0);
    CHECK(read.transmissionMix->view == std::array<double, 2>{0.0, 2.0});
    CHECK(read.transmissionMix->maxSpeed == 250.0);
    CHECK(read.backfire->minRpm == 3000.0);
    CHECK(read.backfire->maxRpm == 7000.0);
    CHECK(read.popMinRpm == 6000.0);
    CHECK(read.crackleMinRpm == 6500.0);
    CHECK(read.downshiftPopChance == 0.4);
    CHECK(read.oneshots.at(0).role == "pop_ext");
    CHECK(read.backfire->chance[lcd::kOutside] == 0.5);
    CHECK(!read.backfire->chance[lcd::kInside]);
    CHECK(!read.rpmShots[lcd::kOutside].at(0).high);
    CHECK(read.skid[lcd::kInside]->gain == 0.7);
    CHECK(!read.skid[lcd::kOutside]);
    CHECK(read.tractionControl->gain == std::array<double, 2>{1.0, 0.0});
    CHECK(read.wind->view[lcd::kInside] == 0.5);
    CHECK(read.bodywork->byBodywork);
    CHECK(read.throttleCut);
    CHECK(read.blip->end == 0.1);
    CHECK(read.viewTone[lcd::kInside]->shelfDb == -6.0);
    CHECK(read.limiterRetrigger == 0.7);
    CHECK(read.notes == std::vector<std::string>{"its engine's recorded sweeps (granular) aren't played here: its loops are"});
    CHECK(read.files() ==
          std::vector<std::string>{"a.ogg", "b.ogg", "c.ogg", "g.ogg", "p.ogg", "r.ogg", "s.ogg", "t.ogg", "w.ogg"});
    CHECK(read.engineFiles() == std::vector<std::string>{"a.ogg", "a.ogg"});

    CHECK(refusal("{" + engine + R"(, "sirens": []})").ends_with("sirens: not a part of a sound bank"));
    CHECK(refusal("{" + engine + R"(, "oneshots": [{"file": "pop.ogg"}]})").ends_with("oneshots[0].role: missing"));
    CHECK(refusal("{" + engine +
                  R"(, "turbo": [{"file": "t.ogg", "layer": "on", "boost": 1, "rpm": [[0, 1]]}]})")
              .ends_with("turbo[0].rpm: not a part of a loop"));
    CHECK(refusal(R"({"engine": {"ext": [], "int": [{"file": "../x.ogg", "layer": "up", "rpm": -1}]}})") ==
          "Sound bank: manifest.json can't be played:\n  engine.ext: no loops\n  engine.int[0].file: not a file name "
          "in the bank's folder\n  engine.int[0].layer: neither \"on\" nor \"off\"\n  engine.int[0].rpm: not above 0");
    CHECK(refusal(R"({"engine": {"ext": [{"file": "a.ogg", "layer": "on"}], "int": []}})")
              .find("engine.ext[0].rpm: missing\n") != std::string::npos);
    // On another drive, on Windows
    CHECK(refusal(R"({"engine": {"ext": [], "int": [{"file": "c:x.ogg", "layer": "on", "rpm": 1000}]}})")
              .find("engine.int[0].file: not a file name in the bank's folder") != std::string::npos);
    // Where the web version tells a table given from none, an empty one is refused
    CHECK(refusal("{" + engine + R"(, "tractionControl": {"file": "c.ogg", "release": []}})")
              .ends_with("tractionControl.release: an empty table"));
    CHECK(refusal("{" + engine + R"(, "wind": {"file": "w.ogg", "rate": []}})").ends_with("wind.rate: an empty table"));
    CHECK(refusal("{" + engine + R"(, "rpmShots": {"int": [{"file": "r.ogg", "rpm": 1, "range": [1]}]}})")
              .ends_with("rpmShots.int[0].range: not [low, high or null]"));
    CHECK(refusal("{" + engine + R"(, "transmission": [{"file": "g.ogg", "layer": "on", "drivetrainSpeed": 70,
              "eq": [{"db": [0, 1], "hz": [0, 3000], "slope": 1}]}]})")
              .ends_with("transmission[0].eq[0].db: not 3 numbers\n  transmission[0].eq[0].hz: not above 0"));
    CHECK(refusal("{" + engine + R"(, "shift": {"style": "automatic", "blip": {"level": 1}}})")
              .ends_with("shift.style: neither \"sequential\" nor \"manual\"\n  shift.blip.riseS: missing\n  "
                         "shift.blip.holdS: missing\n  shift.blip.endS: missing"));
    CHECK(refusal("{" + engine + R"(, "throttleCurve": {"ext": [[0, 0], [1, "x"]]}})")
              .ends_with("throttleCurve.ext: not a table of [x, y] points"));
    // Each check of a shape on its own
    const auto refuses = [&](const std::string& part, const std::string& problem) {
        const std::string said = refusal("{" + engine + ", " + part + "}");
        INFO(part, " gives ", said);
        CHECK(said.ends_with("\n  " + problem));
    };
    refuses(R"("throttleCurve": {"ext": [0, 1]})", "throttleCurve.ext: not a table of [x, y] points");
    refuses(R"("throttleCurve": {"ext": [[0, 1, 2]]})", "throttleCurve.ext: not a table of [x, y] points");
    refuses(R"("throttleCurve": {"ext": [["x", 1]]})", "throttleCurve.ext: not a table of [x, y] points");
    refuses(R"("limiterRetriggerS": "x")", "limiterRetriggerS: not a number");
    refuses(R"("wind": {"file": 5})", "wind.file: not a file name in the bank's folder");
    refuses(R"("transmission": [{"file": "g.ogg", "layer": "on", "drivetrainSpeed": 70,
              "eq": [{"db": [0, "x", 1], "hz": [300, 3000], "slope": 1}]}])",
            "transmission[0].eq[0].db: not numbers");
    refuses(R"("transmission": [{"file": "g.ogg", "layer": "on", "drivetrainSpeed": 70,
              "eq": [{"db": [0, 1, 1], "hz": [300, 0], "slope": 1}]}])",
            "transmission[0].eq[0].hz: not above 0");
    refuses(R"("backfire": {"triggerGas": 0.8, "maxGas": 0.1, "minRpm": 3000, "maxRpm": 7000, "throttleGain": []})",
            "backfire.throttleGain: wants an \"ext\" and an \"int\" table");
    refuses(R"("backfire": {"triggerGas": 0.8, "maxGas": 0.1, "minRpm": 3000, "maxRpm": 7000,
              "throttleGain": {"ext": [[0, 1]]}})",
            "backfire.throttleGain: wants an \"ext\" and an \"int\" table");
    refuses(R"("backfire": {"triggerGas": 0.8, "maxGas": 0.1, "maxRpm": 7000, "throttleGain": {"ext": [[0, 1]], "int": [[0, 1]]}})",
            "backfire.minRpm: missing");
    refuses(R"("rpmShots": {"ext": [{"file": "r.ogg", "rpm": 1, "range": 5}]})", "rpmShots.ext[0].range: not [low, high or null]");
    refuses(R"("rpmShots": {"ext": [{"file": "r.ogg", "rpm": 1, "range": [1, 2, 3]}]})",
            "rpmShots.ext[0].range: not [low, high or null]");
    refuses(R"("rpmShots": {"ext": [{"file": "r.ogg", "rpm": 1, "range": [null, 2]}]})",
            "rpmShots.ext[0].range: not [low, high or null]");
    refuses(R"("throttleGain": {"ext": []})", "throttleGain.ext: wants an \"on\" and an \"off\" table");
    refuses(R"("throttleGain": {"ext": {"on": [[0, 1]]}})", "throttleGain.ext: wants an \"on\" and an \"off\" table");
    refuses(R"("throttleGain": {"ext": {"off": [[0, 1]]}})", "throttleGain.ext: wants an \"on\" and an \"off\" table");
    refuses(R"("flatEngine": 1)", "flatEngine: not true or false");
    refuses(R"("shift": {"throttleCut": "yes"})", "shift.throttleCut: not true or false");
    refuses(R"("loadFilter": {"coastHz": 0, "loadHz": 6000})", "loadFilter: its frequencies aren't above 0");
    refuses(R"("loadFilter": {"coastHz": 900, "loadHz": 0})", "loadFilter: its frequencies aren't above 0");
    CHECK(refusal(R"({"engine": {"ext": {}, "int": [)" + loop + "]}}").ends_with("engine.ext: no loops"));
    CHECK(refusal(R"({"engine": {"ext": [{"file": "a.ogg", "layer": "on", "rpm": 0}], "int": [)" + loop + "]}}")
              .ends_with("engine.ext[0].rpm: not above 0"));
    // A loop at 0 is one that a table of its own tells the speed of
    const auto still = [&](const std::string& rpm, const std::string& rate) {
        return refusal(R"({"engine": {"ext": [{"file": "a.ogg", "layer": "on", "rpm": )" + rpm + R"(, "rate": )" + rate +
                       R"(}], "int": [)" + loop + "]}}");
    };
    CHECK(still("0", "[[0, 1], [4500, 1]]") == "read");
    CHECK(still("0", "[]").ends_with("engine.ext[0].rpm: not above 0"));
    CHECK(still("-1", "[[0, 1], [4500, 1]]").ends_with("engine.ext[0].rpm: not above 0"));
    CHECK(refusal("{" + engine + R"(, "flatEngine": false, "shift": {"throttleCut": false}})") == "read");

    // The gearbox's and the turbo's own events, with what they leave out
    const lcd::SoundBankManifest box = lcd::readBankManifest("{" + engine + R"(,
        "turbo": [{"file": "t.ogg", "layer": "on", "boost": 1, "gain": [[0, 1]], "rate": [[0, 1]], "throttle": [[0, 1]]}],
        "turboMix": {"view": {"ext": 0.5}, "maxBoost": 1.4, "bovBelow": 0.3, "bovThrottle": [[0, 1]]},
        "driveline": {"kmhPerRadS": 1.1, "torqueRefNm": 1500, "gain": {"ext": 0.4}},
        "gearWhine": {"file": "w.ogg", "baseHz": 900, "teeth": [14, 17]},
        "gearMesh": {"gears": [{"drive": "d1.ogg", "coast": "c1.ogg", "shaftHz": 80}], "speedLevel": {"dbPerDoubling": 5},
                     "resonances": [{"hz": 500, "db": 3}], "lowpassHz": 6000},
        "gearMeshInt": {"gears": [{"drive": "d2.ogg", "coast": "c2.ogg", "shaftHz": 90, "ratio": 9}], "gain": {"int": 0.7}},
        "tractionControl": {"file": "c.ogg", "views": {"ext": {"file": "ce.ogg"}, "int": {"file": "ci.ogg"}}},
        "silentEvents": ["limiter", "wind"]})");
    CHECK(box.turbo.at(0).rate.size() == 1);
    CHECK(box.turboMix->view == std::array<double, 2>{0.5, 0.0});
    CHECK(box.turboMix->blowOffBelow == 0.3);
    CHECK(box.driveline->view == std::array<double, 2>{0.4, 1.0});
    CHECK(box.driveline->floor == 0.15);
    CHECK(!box.driveline->fullCoastTorque);
    CHECK(box.gearWhine->teeth == std::vector<double>{14.0, 17.0});
    CHECK(box.gearWhine->floor == 0.2);
    CHECK(box.gearMesh->dbPerDoubling == 5.0);
    CHECK(!box.gearMesh->refHz);
    CHECK(box.gearMesh->resonances.at(0).q == 1.0);
    CHECK(!box.gearMesh->pairs.at(0).ratio);
    CHECK(box.gearMeshInside->pairs.at(0).ratio == 9.0);
    CHECK(box.gearMeshInside->view == std::array<double, 2>{1.0, 0.7});
    CHECK(box.noWind);
    CHECK(!read.noWind);
    // (A recording for both views isn't played, nor asked for, where each has its own)
    CHECK(box.files() == std::vector<std::string>{"a.ogg", "c1.ogg", "c2.ogg", "ce.ogg", "ci.ogg", "d1.ogg",
                                                  "d2.ogg", "t.ogg", "w.ogg"});
    CHECK(
        lcd::readBankManifest(
            "{" + engine + R"(, "tractionControl": {"file": "c.ogg", "views": {"ext": {"file": "ce.ogg"}}}})")
            .files() == std::vector<std::string>{"a.ogg", "c.ogg"});
    refuses(R"("turboMix": {"maxBoost": 1})", "turboMix.view: missing");
    refuses(R"("turboMix": {"view": {}, "maxBoost": 1, "bovThrottle": []})",
            "turboMix.bovThrottle: an empty table");
    refuses(R"("driveline": {"kmhPerRadS": 1})", "driveline.torqueRefNm: missing");
    refuses(R"("gearWhine": {"file": "w.ogg", "baseHz": 0, "teeth": [1]})", "gearWhine.baseHz: not above 0");
    refuses(R"("gearWhine": {"file": "w.ogg", "baseHz": 1, "teeth": []})",
            "gearWhine.teeth: not a list of numbers");
    refuses(R"("gearWhine": {"file": "w.ogg", "baseHz": 1, "teeth": ["x"]})",
            "gearWhine.teeth: not a list of numbers");
    refuses(R"("gearMesh": {"gears": []})", "gearMesh.gears: no gears");
    refuses(R"("gearMeshInt": {"gears": [{"drive": "../d.ogg", "coast": "c.ogg", "shaftHz": 1}]})",
            "gearMeshInt.gears[0].drive: not a file name in the bank's folder");
    refuses(R"("gearMesh": {"gears": [{"drive": "d.ogg", "coast": "c.ogg"}]})",
            "gearMesh.gears[0].shaftHz: missing");
    refuses(R"("silentEvents": "wind")", "silentEvents: not a list");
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

TEST_CASE("the player's volume scales the car's sound, and changes only when it is changed") {
    constexpr double kRate = 48000.0;
    constexpr int kStep = 1024;
    lcd::CarSoundFiles loops;
    for (std::size_t i = 0; i < loops.loops.size(); i++)
        loops.loops[i] = madeUpLoop(i, 48000, kRate);
    lcd::CarSoundSource source;
    source.limiterRpm = 7000.0;
    // A second of an engine held at 4000 rpm, at a volume
    const auto heard = [&](double volume, bool muted) {
        lcd::CarSoundInputs in;
        in.rpm = 4000.0;
        in.throttle = 0.6;
        in.speedKmh = 80.0;
        in.volume = volume;
        in.muted = muted;
        lcd::SoundGraph graph(kRate);
        lcd::CarSound sound(graph, graph.destination(), loops, source, 7);
        Driver driver(sound, std::vector<lcd::CarSoundInputs>(60, in), kStep, kRate);
        graph.start(&driver);
        std::vector<float> stereo(static_cast<std::size_t>(kStep) * 2);
        std::vector<float> last;
        for (int k = 0; k < 47; k++) {
            graph.render(stereo);
            if (k >= 40)
                last.insert(last.end(), stereo.begin(), stereo.end());
        }
        return last;
    };
    const std::vector<float> full = heard(1.0, false);
    const std::vector<float> half = heard(0.5, false);
    const std::vector<float> none = heard(0.3, true);
    double loud = 0.0;
    double worst = 0.0;
    for (std::size_t i = 0; i < full.size(); i++) {
        loud = std::max(loud, std::abs(static_cast<double>(full[i])));
        worst = std::max(worst, std::abs(static_cast<double>(half[i]) - 0.5 * static_cast<double>(full[i])));
        CHECK(std::abs(none[i]) < 1e-6f);
    }
    CHECK(loud > 0.01);
    // The compressor after the player's gain hears a quieter car: a little off half, never much
    CHECK(worst < 0.05 * loud);
    CHECK(heard(1.0, false) == full);
}

TEST_CASE("a clip's sound is the car's, whatever the player hears of it, in pieces of a picture's length") {
    constexpr double kRate = 48000.0;
    constexpr std::size_t kPicture = 800;
    lcd::CarSoundFiles loops;
    for (std::size_t i = 0; i < loops.loops.size(); i++)
        loops.loops[i] = madeUpLoop(i, 48000, kRate);
    lcd::CarSoundSource source;
    source.limiterRpm = 7000.0;
    lcd::CarSoundInputs in;
    in.rpm = 4000.0;
    in.throttle = 0.6;
    in.speedKmh = 80.0;
    std::vector<float> expected(kPicture * 2 * 60);
    lcd::SoundGraph graph(kRate);
    lcd::CarSound sound(graph, graph.destination(), loops, source, 7);
    Driver driver(sound, std::vector<lcd::CarSoundInputs>(63, in), lcd::CarSoundPlayer::kStep, kRate);
    graph.start(&driver);
    graph.render(expected);

    lcd::ClipSound clip(loops, source, 7);
    std::vector<float> made;
    std::vector<float> piece(kPicture * 2);
    lcd::CarSoundInputs hushed = in;
    hushed.muted = hushed.paused = true;
    hushed.volume = 0.2;
    for (int i = 0; i < 60; i++) {
        clip.set(hushed);
        clip.render(piece);
        made.insert(made.end(), piece.begin(), piece.end());
    }
    // (not CHECK(made == expected), which would print all of both)
    const auto [first, other] = std::ranges::mismatch(made, expected);
    CHECK(first - made.begin() == static_cast<std::ptrdiff_t>(expected.size()));
    CHECK(*std::ranges::max_element(made) > 0.01F);
}

TEST_CASE("the tones of a rolling start are heard over the car, but not paused or muted") {
    constexpr double kRate = 48000.0;
    constexpr int kStep = 1024;
    lcd::CarSoundFiles loops;
    for (std::size_t i = 0; i < loops.loops.size(); i++)
        loops.loops[i] = madeUpLoop(i, 48000, kRate);
    lcd::CarSoundSource source;
    source.limiterRpm = 7000.0;
    // What a tone adds to a quiet car, on the left (0.6 s from when it starts)
    const auto added = [&](const std::vector<lcd::RaceCue>& cues, bool paused, bool muted) {
        std::array<std::vector<float>, 2> heard;
        for (const bool with : {false, true}) {
            lcd::CarSoundInputs in;
            in.rpm = 900.0;
            in.volume = 0.1;
            in.paused = paused;
            in.muted = muted;
            lcd::SoundGraph graph(kRate);
            lcd::CarSound sound(graph, graph.destination(), loops, source, 7);
            Driver driver(sound, std::vector<lcd::CarSoundInputs>(60, in), kStep, kRate);
            graph.start(&driver);
            std::vector<float> stereo(static_cast<std::size_t>(kStep) * 2);
            for (int k = 0; k < 48; k++) {
                if (with && k == 20)
                    for (const lcd::RaceCue cue : cues)
                        sound.play(cue);
                graph.render(stereo);
                if (k >= 20)
                    for (std::size_t i = 0; i < stereo.size(); i += 2)
                        heard[with].push_back(stereo[i]);
            }
        }
        for (std::size_t i = 0; i < heard[0].size(); i++)
            heard[1][i] -= heard[0][i];
        return heard[1];
    };
    const auto loudest = [](const std::vector<float>& sound, double from, double to) {
        double most = 0.0;
        for (auto i = static_cast<std::size_t>(from * kRate); i < static_cast<std::size_t>(to * kRate); i++)
            most = std::max(most, std::abs(static_cast<double>(sound.at(i))));
        return most;
    };
    // How much of a pitch is in it, before it fades
    const auto pitch = [](const std::vector<float>& sound, double hertz) {
        double a = 0.0;
        double b = 0.0;
        constexpr std::size_t kFrom = 960;
        constexpr std::size_t kFrames = 1920;
        for (std::size_t i = kFrom; i < kFrom + kFrames; i++) {
            const double turn = 2.0 * std::numbers::pi * hertz * static_cast<double>(i) / kRate;
            a += static_cast<double>(sound.at(i)) * std::cos(turn);
            b += static_cast<double>(sound.at(i)) * std::sin(turn);
        }
        return 2.0 * std::hypot(a, b) / kFrames;
    };

    const std::vector<float> count = added({lcd::RaceCue::Count}, false, false);
    const double loud = loudest(count, 0.0, 0.06);
    CHECK(loud > 0.01);
    CHECK(pitch(count, 880.0) > 0.7 * loud);
    CHECK(pitch(count, 880.0) < 0.95 * loud); // a triangle's: 8 / pi^2
    CHECK(pitch(count, 2640.0) == doctest::Approx(pitch(count, 880.0) / 9.0).epsilon(0.1).scale(0.0));
    CHECK(pitch(count, 1760.0) < 0.05 * loud);
    // Gone soon after
    CHECK(loudest(count, 0.3, 0.55) < 0.002 * loud);

    const std::vector<float> green = added({lcd::RaceCue::Green}, false, false);
    CHECK(pitch(green, 1760.0) > 0.01);
    CHECK(pitch(green, 1319.0) ==
          doctest::Approx(pitch(green, 1760.0) * 0.22 / (0.44 * 0.8106)).epsilon(0.1).scale(0.0));
    CHECK(loudest(green, 0.15, 0.2) > 0.3 * loudest(green, 0.0, 0.06));

    // Each as loud as the web's gain has it, for as long
    CHECK(pitch(green, 1760.0) / pitch(count, 880.0) == doctest::Approx(0.44 / 0.42).epsilon(0.05).scale(0.0));
    CHECK(loudest(count, 0.1, 0.1025) / loud == doctest::Approx(std::exp(-(0.1 - 0.0605) / 0.0242)).epsilon(0.12).scale(0.0));
    CHECK(loudest(green, 0.25, 0.2525) / loudest(green, 0.1, 0.11) ==
          doctest::Approx(0.44 * std::exp(-(0.25 - 0.154) / 0.0616) / (0.44 + 0.22 * 0.9)).epsilon(0.2).scale(0.0));

    // (`scale(0)`: else doctest's tolerance is a share of the number and 1 together)
    // Two, the second a little after
    const std::vector<float> blue = added({lcd::RaceCue::Blue}, false, false);
    CHECK(pitch(blue, 1175.0) / pitch(count, 880.0) == doctest::Approx(0.3 / (0.42 * 0.8106)).epsilon(0.05).scale(0.0));
    CHECK(pitch(blue, 880.0) < 0.1 * pitch(blue, 1175.0));
    const std::vector<float> second(blue.begin() + static_cast<std::ptrdiff_t>(0.16 * kRate), blue.end());
    CHECK(pitch(second, 880.0) == doctest::Approx(pitch(blue, 1175.0)).epsilon(0.05).scale(0.0));
    CHECK(loudest(blue, 0.32, 0.36) > 0.3 * loudest(blue, 0.0, 0.06));
    // Each fades from 0.55 of its length on
    CHECK(loudest(blue, 0.12, 0.1225) / loudest(blue, 0.02, 0.06) ==
          doctest::Approx(std::exp(-(0.12 - 0.088) / 0.0352)).epsilon(0.06).scale(0.0));
    CHECK(loudest(blue, 0.4, 0.4025) / loudest(second, 0.03, 0.09) ==
          doctest::Approx(std::exp(-(0.4 - 0.293) / 0.0572)).epsilon(0.06).scale(0.0));
    CHECK(loudest(blue, 0.147, 0.1499) < 0.25 * loudest(blue, 0.156, 0.17));

    // The shift beep: a square wave's partials, 1 and a third, and soon over
    const std::vector<float> shift = added({lcd::RaceCue::Shift}, false, false);
    const auto beep = [&](double hertz) {
        double a = 0.0;
        double b = 0.0;
        // 0.008 to 0.028 s: 52 turns, before it fades
        for (std::size_t i = 384; i < 1344; i++) {
            const double turn = 2.0 * std::numbers::pi * hertz * static_cast<double>(i) / kRate;
            a += static_cast<double>(shift.at(i)) * std::cos(turn);
            b += static_cast<double>(shift.at(i)) * std::sin(turn);
        }
        return 2.0 * std::hypot(a, b) / 960.0;
    };
    CHECK(beep(2600.0) / pitch(count, 880.0) ==
          doctest::Approx(0.32 * 4.0 / std::numbers::pi / (0.42 * 0.8106)).epsilon(0.05).scale(0.0));
    CHECK(beep(7800.0) == doctest::Approx(beep(2600.0) / 3.0).epsilon(0.05).scale(0.0));
    CHECK(beep(5200.0) < 0.02 * beep(2600.0));
    // All that the rate can carry, and nothing under them
    CHECK(beep(23400.0) == doctest::Approx(beep(2600.0) / 9.0).epsilon(0.1).scale(0.0));
    CHECK(beep(0.0) < 0.01 * beep(2600.0));
    CHECK(loudest(shift, 0.05, 0.0504) / loudest(shift, 0.01, 0.0104) ==
          doctest::Approx(std::exp(-(0.05 - 0.0303) / 0.0121)).epsilon(0.08).scale(0.0));
    CHECK(loudest(shift, 0.12, 0.55) < 0.01 * loudest(shift, 0.0, 0.03));

    // The GT-Like HUD's: each of their notes when it is due, as loud as the web's gain has it
    struct Note {
        double hertz = 0.0;
        double from = 0.0;
        double level = 0.0;
    };
    using Cue = lcd::RaceCue;
    const std::vector<std::pair<Cue, std::vector<Note>>> cues{
        {Cue::SectorGain, {{1047.0, 0.0, 0.22}, {1397.0, 0.07, 0.22}}},
        {Cue::SectorBest, {{1047.0, 0.0, 0.22}, {1397.0, 0.07, 0.22}, {2093.0, 0.14, 0.2}}},
        {Cue::LapGain, {{784.0, 0.0, 0.24}, {1047.0, 0.09, 0.24}, {1319.0, 0.18, 0.24}}},
        {Cue::LapBest,
         {{784.0, 0.0, 0.24},
          {1047.0, 0.09, 0.24},
          {1319.0, 0.18, 0.24},
          {1568.0, 0.27, 0.26},
          {3136.0, 0.27, 0.06}}},
        {Cue::StartStep, {{660.0, 0.0, 0.36}}},
        {Cue::StartGo, {{1320.0, 0.0, 0.38}, {990.0, 0.0, 0.16 * 0.8106}}}};
    for (const auto& [cue, notes] : cues) {
        const std::vector<float> sound = added({cue}, false, false);
        for (const Note& note : notes) {
            CAPTURE(static_cast<int>(cue));
            CAPTURE(note.hertz);
            const auto due = static_cast<std::ptrdiff_t>(note.from * kRate);
            const std::vector<float> from(sound.begin() + due, sound.end());
            CHECK(pitch(from, note.hertz) / pitch(count, 880.0) ==
                  doctest::Approx(note.level / (0.42 * 0.8106)).epsilon(0.09).scale(0.0));
            // Not yet a little before
            if (due > 3000)
                CHECK(pitch({sound.begin() + due - 2880, sound.end()}, note.hertz) <
                      0.25 * pitch(from, note.hertz));
        }
    }

    // The next one takes over from the last
    CHECK(added({lcd::RaceCue::Count, lcd::RaceCue::Green}, false, false) == green);
    CHECK(loudest(added({lcd::RaceCue::Count}, true, false), 0.0, 0.55) == 0.0);
    CHECK(loudest(added({lcd::RaceCue::Green}, false, true), 0.0, 0.55) == 0.0);
}
