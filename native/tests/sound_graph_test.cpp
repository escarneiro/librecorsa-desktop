#include "audio/compressor.hpp"
#include "audio/nodes.hpp"
#include "audio/panner.hpp"
#include "audio/param.hpp"
#include "audio/sound_file.hpp"
#include "audio/sound_graph.hpp"

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <algorithm>
#include <stdexcept>
#include <map>
#include <memory>
#include <string>
#include <vector>

// The sound nodes next to Chromium's: graphs made by tools/audio-reference.ts, rendered there in an
// OfflineAudioContext and here by audio/

namespace {

const std::filesystem::path kRepository = LCD_REPOSITORY;
using Json = nlohmann::json;

struct Reference {
    Json scenarios;
    std::vector<float> samples;
};

const Reference& reference() {
    static const Reference all = [] {
        Reference made;
        // LCD_AUDIO_REFERENCE=path/name compares with name.json and name.f32 in place of the stored ones
        const char* other = std::getenv("LCD_AUDIO_REFERENCE");
        const std::filesystem::path base = other ? std::filesystem::path(other) : kRepository / "native/tests/audio";
        std::ifstream json(other ? base.string() + ".json" : base.string() + "_scenarios.json");
        REQUIRE(json);
        made.scenarios = Json::parse(json);
        std::ifstream raw(other ? base.string() + ".f32" : base.string() + "_reference.f32",
                          std::ios::binary | std::ios::ate);
        REQUIRE(raw);
        const auto bytes = static_cast<std::size_t>(raw.tellg());
        made.samples.resize(bytes / sizeof(float));
        raw.seekg(0);
        raw.read(reinterpret_cast<char*>(made.samples.data()), static_cast<std::streamsize>(bytes));
        return made;
    }();
    return all;
}

/// The same noise as the tool's xorshift, rounded to float as an AudioBuffer holds it
std::vector<float> noise(std::uint32_t seed, std::size_t frames) {
    std::uint32_t s = seed == 0 ? 1 : seed;
    std::vector<float> out(frames);
    if (seed == 0) {
        // Seed 0 is a ramp, each frame its own number, for looking at where a source reads
        for (std::size_t i = 0; i < frames; i++)
            out[i] = static_cast<float>(i);
        return out;
    }
    for (auto& v : out) {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        v = static_cast<float>(static_cast<double>(s) / 4294967296.0 * 2.0 - 1.0);
    }
    return out;
}

lcd::BiquadNode::Type filterType(const std::string& name) {
    using T = lcd::BiquadNode::Type;
    static const std::map<std::string, T> types{
        {"lowpass", T::Lowpass},   {"highpass", T::Highpass},   {"bandpass", T::Bandpass}, {"lowshelf", T::Lowshelf},
        {"highshelf", T::Highshelf}, {"peaking", T::Peaking}, {"notch", T::Notch},       {"allpass", T::Allpass}};
    return types.at(name);
}

/// The scenario's graph, rendered here: stereo, interleaved
std::vector<float> render(const Json& scenario, double sampleRate) {
    lcd::SoundGraph graph(sampleRate);
    std::map<std::string, lcd::SoundNode*> nodes;
    std::map<std::string, std::map<std::string, lcd::Param*>> params;
    std::map<std::string, lcd::ScheduledSource*> sources;
    std::map<std::string, lcd::PannerNode*> panners;
    for (const Json& node : scenario.at("nodes")) {
        const std::string id = node.at("id");
        const std::string type = node.at("type");
        if (type == "gain") {
            auto& made = graph.add<lcd::GainNode>(node.value("gain", 1.0f), node.value("mono", false));
            nodes[id] = &made;
            params[id]["gain"] = &made.gain;
        } else if (type == "biquad") {
            auto& made = graph.add<lcd::BiquadNode>(filterType(node.at("filter")), node.value("frequency", 350.0f),
                                                    node.value("q", 1.0f), node.value("gain", 0.0f));
            nodes[id] = &made;
            params[id] = {{"frequency", &made.frequency}, {"q", &made.q}, {"gain", &made.gain}};
        } else if (type == "osc") {
            using Shape = lcd::OscillatorNode::Shape;
            const float hz = node.value("frequency", 440.0f);
            auto& made = node.contains("sines")
                             ? graph.add<lcd::OscillatorNode>(
                                   hz, lcd::wavesOf(graph, node.at("cosines").get<std::vector<float>>(),
                                                    node.at("sines").get<std::vector<float>>()))
                             : graph.add<lcd::OscillatorNode>(hz, node.contains("shape") ? Shape::Triangle
                                                                                         : Shape::Sine);
            nodes[id] = &made;
            sources[id] = &made;
            params[id]["frequency"] = &made.frequency;
        } else if (type == "panner") {
            auto& made = graph.add<lcd::PannerNode>(node.at("full").get<double>());
            made.x.set(node.at("at")[0]);
            made.y.set(node.at("at")[1]);
            made.z.set(node.at("at")[2]);
            if (node.value("head", false))
                made.setModel(lcd::PannerNode::Model::Head);
            nodes[id] = &made;
            panners[id] = &made;
            params[id] = {{"x", &made.x}, {"y", &made.y}, {"z", &made.z}};
        } else if (type == "stereo") {
            auto& made = graph.add<lcd::StereoPannerNode>(node.value("pan", 0.0f));
            nodes[id] = &made;
            params[id]["pan"] = &made.pan;
        } else if (type == "compressor") {
            auto& made = graph.add<lcd::CompressorNode>(lcd::CompressorNode::Settings{
                .threshold = node.at("threshold"),
                .knee = node.at("knee"),
                .ratio = node.at("ratio"),
                .attack = node.at("attack"),
                .release = node.at("release")});
            nodes[id] = &made;
        } else {
            auto buffer = std::make_shared<lcd::SoundBuffer>();
            buffer->sampleRate = node.at("rate");
            const int channels = node.at("channels");
            const std::size_t frames = node.at("frames");
            // The tool fills channel after channel from one generator
            auto all = noise(node.at("seed"), frames * static_cast<std::size_t>(channels));
            if (node.contains("constant"))
                std::fill(all.begin(), all.end(), node.at("constant").get<float>());
            for (int c = 0; c < channels; c++)
                buffer->channels.emplace_back(all.begin() + static_cast<std::ptrdiff_t>(frames) * c,
                                              all.begin() + static_cast<std::ptrdiff_t>(frames) * (c + 1));
            auto& made = graph.add<lcd::BufferSourceNode>(buffer);
            made.loop = node.value("loop", true);
            // As the tool's `source.playbackRate.value = rate`, which also sets it at time 0
            made.playbackRate.set(node.value("playbackRate", 1.0f));
            nodes[id] = &made;
            sources[id] = &made;
            params[id]["playbackRate"] = &made.playbackRate;
        }
    }
    for (const Json& pair : scenario.at("connect"))
        if (const std::string to = pair[1]; to == "out")
            nodes.at(pair[0])->connect(graph.destination());
        else if (const std::size_t dot = to.find('.'); dot != std::string::npos)
            nodes.at(pair[0])->connect(*nodes.at(to.substr(0, dot)),
                                       *params.at(to.substr(0, dot)).at(to.substr(dot + 1)));
        else
            nodes.at(pair[0])->connect(*nodes.at(to));
    const auto give = [&](const Json& event) {
        if (event[1] == "model") {
            using Model = lcd::PannerNode::Model;
            panners.at(event[0])->setModel(event[2] == "head" ? Model::Head : Model::EqualPower);
            return;
        }
        lcd::Param& param = *params.at(event[0]).at(event[1]);
        const std::string kind = event[2];
        if (kind == "set")
            param.setAt(event[3], event[4]);
        else if (kind == "target")
            param.setTarget(event[3], event[4], event[5]);
        else if (kind == "linear")
            param.rampTo(event[3], event[4]);
        else if (kind == "exponential")
            param.rampByShareTo(event[3], event[4]);
        else if (kind == "value")
            param.set(event[3]);
        else
            param.cancelFrom(event[3]);
    };
    for (const Json& event : scenario.at("events"))
        give(event);
    for (const Json& start : scenario.at("starts")) {
        lcd::ScheduledSource* source = sources.at(start[0]);
        if (auto* buffer = dynamic_cast<lcd::BufferSourceNode*>(source))
            buffer->startAt(start[1], start[2]);
        else
            source->start(start[1]);
    }
    for (const Json& stop : scenario.at("stops"))
        sources.at(stop[0])->stop(stop[1]);
    // Given before the quantum they name is worked out, as the tool's suspend does
    struct Late : lcd::SoundControl {
        const Json& events;
        const decltype(give)& giveOne;
        std::int64_t quantum = 0;
        Late(const Json& e, const decltype(give)& g) : events(e), giveOne(g) {}
        void beforeQuantum(double) noexcept override {
            for (const Json& late : events)
                if (late[0].get<std::int64_t>() == quantum)
                    giveOne(late[1]);
            quantum++;
        }
    };
    static const Json kNone = Json::array();
    Late late(scenario.contains("late") ? scenario.at("late") : kNone, give);
    graph.start(&late);
    const auto frames = static_cast<std::size_t>(std::lround(scenario.at("seconds").get<double>() * sampleRate));
    std::vector<float> out(frames * 2);
    graph.render(out);
    return out;
}

} // namespace

TEST_CASE("the sound nodes play as Chromium's") {
    const Reference& ref = reference();
    const double sampleRate = ref.scenarios.at("sampleRate");
    std::size_t at = 0;
    for (const Json& scenario : ref.scenarios.at("scenarios")) {
        const std::string name = scenario.at("name");
        CAPTURE(name);
        const auto ours = render(scenario, sampleRate);
        // Both channels stored, or the left alone when they are the same
        const bool stereo = scenario.value("stereo", false);
        const std::size_t stored = stereo ? ours.size() : ours.size() / 2;
        REQUIRE(at + stored <= ref.samples.size());
        double worst = 0.0;
        double loudest = 0.0;
        std::size_t where = 0;
        for (std::size_t i = 0; i < ours.size(); i++) {
            const double theirs = ref.samples[at + (stereo ? i : i / 2)];
            loudest = std::max(loudest, std::abs(theirs));
            const double off = std::abs(ours[i] - theirs);
            if (off > worst) {
                worst = off;
                where = i;
            }
        }
        if (const char* dump = std::getenv("LCD_AUDIO_DUMP")) {
            // Both renders, for a closer look
            std::ofstream out(std::filesystem::path(dump) / (std::to_string(at) + ".f32"), std::ios::binary);
            out.write(reinterpret_cast<const char*>(ours.data()), static_cast<std::streamsize>(ours.size() * sizeof(float)));
            for (std::size_t i = 0; i < ours.size(); i++) {
                const float theirs = ref.samples[at + (stereo ? i : i / 2)];
                out.write(reinterpret_cast<const char*>(&theirs), sizeof theirs);
            }
        }
        at += stored;
        MESSAGE(name << ": worst " << worst << " at frame " << where / 2 << " of " << ours.size() / 2
                     << ", loudest " << loudest);
        // Chromium makes its sine table by an inverse FFT, which this copy doesn't: a few float steps apart
        CHECK(worst < 1e-5);
        // Those without it are the same to the bit
        if (scenario.value("exact", false))
            CHECK(worst == 0.0);
    }
    CHECK(at == ref.samples.size());
}

TEST_CASE("sound files decode as Chromium's decodeAudioData does") {
    const Reference& ref = reference();
    for (const Json& expected : ref.scenarios.at("decoded")) {
        const std::string file = expected.at("file");
        CAPTURE(file);
        if (file.ends_with(".ogg") && !lcd::readsVorbis()) {
            MESSAGE("skipped, built without libvorbis: " << file);
            continue;
        }
        std::ifstream in(kRepository / file, std::ios::binary);
        REQUIRE(in);
        const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        const lcd::SoundBuffer buffer =
            lcd::decodeSound(std::as_bytes(std::span(bytes)), ref.scenarios.at("sampleRate").get<double>());
        CHECK(buffer.sampleRate == ref.scenarios.at("sampleRate").get<double>());
        REQUIRE(buffer.channels.size() == expected.at("channels").get<std::size_t>());
        // Ogg at its own rate: another decoder, the same samples to a float step. WAV at another rate: SDL's
        // resampler, not Chromium's, so near and not equal
        const bool resampled = file.ends_with(".wav");
        CHECK(buffer.frames() == expected.at("frames").get<std::size_t>());
        for (std::size_t c = 0; c < buffer.channels.size(); c++) {
            const Json& picks = expected.at("picks")[c];
            double worst = 0.0;
            double ours = 0.0;
            double theirs = 0.0;
            for (std::size_t i = 0; i < picks.size() && i * 97 < buffer.frames(); i++) {
                const double a = buffer.channels[c][i * 97];
                const double b = picks[i].get<double>();
                worst = std::max(worst, std::abs(a - b));
                ours += a * a;
                theirs += b * b;
            }
            MESSAGE(file << ": worst " << worst << ", loudness " << std::sqrt(ours / static_cast<double>(picks.size())) << " against "
                         << std::sqrt(theirs / static_cast<double>(picks.size())));
            if (resampled) {
                CHECK(worst < 1e-3);
                CHECK(std::abs(std::sqrt(ours) - std::sqrt(theirs)) < 1e-4 * std::sqrt(theirs));
            } else {
                CHECK(worst < 1e-6);
            }
        }
    }
}

TEST_CASE("damaged sound files are refused with a message") {
    const auto refused = [](std::vector<unsigned char> bytes) {
        try {
            lcd::decodeSound(std::as_bytes(std::span(bytes)));
        } catch (const std::runtime_error& error) {
            return std::string(error.what());
        }
        return std::string("decoded");
    };
    CHECK(refused({}) == "Unreadable sound: neither Ogg Vorbis, Ogg Opus nor WAV");
    CHECK(refused({'f', 'L', 'a', 'C', 0, 0}) == "Unreadable sound: neither Ogg Vorbis, Ogg Opus nor WAV");
    CHECK(refused({'O', 'g', 'g', 'S', 1, 2, 3})
              .starts_with(lcd::readsVorbis() ? "Unreadable sound: not Ogg Vorbis, or damaged"
                                              : "Unreadable sound: built without libvorbis"));
    CHECK(refused({'R', 'I', 'F', 'F', 4, 0, 0, 0, 'W', 'A', 'V', 'E'}).starts_with("Unreadable sound: a damaged WAV"));

    // Cut short, or bytes changed at random, it is refused or decoded, never a crash
    for (const char* name : {"test-content/cars/pontiac-bonneville-1958/cars/bonneville-58/audio/engine_ext_on_3000.ogg",
                             "public/audio/f1_real_v6_low.wav"}) {
        CAPTURE(name);
        std::ifstream in(kRepository / name, std::ios::binary);
        REQUIRE(in);
        const std::vector<unsigned char> whole((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        std::uint32_t seed = 0x9e3779b9;
        const auto next = [&] {
            seed ^= seed << 13;
            seed ^= seed >> 17;
            seed ^= seed << 5;
            return seed;
        };
        const int rounds = std::getenv("LCD_SOUND_FILE_ROUNDS") ? std::atoi(std::getenv("LCD_SOUND_FILE_ROUNDS")) : 60;
        for (int round = 0; round < rounds; round++) {
            std::vector<unsigned char> broken = whole;
            if (round % 3 == 0) {
                broken.resize(next() % whole.size());
            } else {
                // Most often in the headers, where a wrong number does the most harm
                const std::size_t span = round % 3 == 1 ? std::min<std::size_t>(whole.size(), 8192) : whole.size();
                for (int k = 0; k < 20; k++)
                    broken[next() % span] = static_cast<unsigned char>(next());
            }
            const std::string result = refused(broken);
            CHECK((result == "decoded" || result.starts_with("Unreadable sound: ")));
        }
    }
}

TEST_CASE("a sound graph is checked as it is built, and is silent until it starts") {
    lcd::SoundGraph graph(48000.0);
    auto& a = graph.add<lcd::GainNode>(1.0f);
    auto& b = graph.add<lcd::GainNode>(1.0f);
    auto& tone = graph.add<lcd::OscillatorNode>(440.0f);
    tone.connect(a);
    tone.start(0.0);
    a.connect(graph.destination());
    std::vector<float> out(512, 1.0f);
    graph.render(out);
    CHECK(std::all_of(out.begin(), out.end(), [](float v) { return v == 0.0f; }));

    lcd::SoundGraph other(48000.0);
    CHECK_THROWS_AS(a.connect(other.destination()), std::logic_error);

    SUBCASE("a loop is refused") {
        a.connect(b);
        b.connect(a);
        CHECK_THROWS_WITH_AS(graph.start(), "A sound graph can't loop back on itself", std::logic_error);
    }
    SUBCASE("it starts once, and then plays") {
        graph.start();
        CHECK_THROWS_AS(graph.start(), std::logic_error);
        graph.render(out);
        CHECK(std::any_of(out.begin(), out.end(), [](float v) { return v != 0.0f; }));
    }
}
