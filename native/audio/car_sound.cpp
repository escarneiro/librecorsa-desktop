#include "audio/car_sound.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

// Ported from the web version's src/lib/sim/CarAudio.ts (CarAudioEngine: buildGraph, loadEngineSounds,
// loadRealSamples, setEngineVoice, setPaused, setMuted, update, kerbSides, updateKerbRoar, resetKerbRoar,
// kerbRidgeWave, tyreSqueal, bodyworkLevel), in the same order of
// operations: each parameter gets the same events, and the chance is drawn on in the same order

namespace lcd {

namespace {

constexpr double kPi = std::numbers::pi;

/// The bundled engine loops' revs: recorded at, loudest at, and how far either side they are heard
struct LayerDef {
    double baseRpm;
    double centerRpm;
    double widthRpm;
    bool overrun;
};
constexpr std::array<LayerDef, 5> kLayers{{
    {7080.0, 5600.0, 3400.0, false},
    {9000.0, 8600.0, 3200.0, false},
    {10920.0, 11000.0, 2800.0, false},
    {12600.0, 13200.0, 3000.0, false},
    {8760.0, 9500.0, 5500.0, true},
}};

/// Between a kerb's ridges where the circuit doesn't say (m), and the fastest they come (a second)
constexpr double kRidgeFallbackM = 0.65;
constexpr double kMostRidgesHz = 140.0;
/// A wheel that carries less is in the air (N)
constexpr double kKerbLeastLoad = 150.0;
/// Back on the kerbs within this, a side carries straight on (s); and how long its first strike lasts
constexpr double kKerbReentry = 0.12;
constexpr double kKerbEdge = 0.05;
/// The roar's level, and how much of it swells with each ridge
constexpr double kRoarLevel = 0.57;
constexpr double kRidgeDepth = 0.4;
/// Its tone: voiced at this speed (m/s), and how it follows another
constexpr double kRoarToneSpeed = 120.0 / 3.6;
constexpr double kRoarLowpassHz = 700.0;
constexpr double kRoarRattleHz = 1600.0;

/// How far the roar swells with each ridge, so many a second: less as they blur
double ridgeDepth(double ridgeHz) {
    return kRidgeDepth - 0.08 * clamp((ridgeHz - 51.0) / 49.0, 0.0, 1.0);
}

/// The roar's loudness at a speed (m/s)
double kerbSpeedLevel(double speedMs) {
    return (0.7 + 0.3 * clamp((speedMs - 4.0) / 36.0, 0.0, 1.0)) *
           (1.0 + 0.5 * clamp((speedMs - 40.0) / 30.0, 0.0, 1.0));
}

/// One ridge's swell by its partials: a strike, then dying away
std::shared_ptr<const WaveTables> ridgeWave(SoundGraph& graph) {
    constexpr double kDecay = 0.18;
    constexpr double kRise = 0.02;
    std::array<float, 24> cosines{};
    std::array<float, 24> sines{};
    const double k = 1.0 - js::exp(-1.0 / kDecay);
    for (std::size_t h = 1; h <= cosines.size(); h++) {
        const double w = 2.0 * kPi * static_cast<double>(h);
        const double den = 1.0 / (kDecay * kDecay) + w * w;
        const double dr = k / kDecay / den;
        const double di = (-k * w) / den;
        const double rden = 1.0 + (w * kRise) * (w * kRise);
        const double lr = 1.0 / rden;
        const double li = (-w * kRise) / rden;
        cosines[h - 1] = static_cast<float>(2.0 * (dr * lr - di * li));
        sines[h - 1] = static_cast<float>(-2.0 * (dr * li + di * lr));
    }
    return wavesOf(graph, cosines, sines);
}

/// The mix's level at full volume (the web's `gateLevel`), 0 while paused
float gateLevel(bool paused) {
    return paused ? 0.0f : 0.36f;
}

/// The player's volume, 0 while muted
float userLevel(bool muted, double volume) {
    return muted ? 0.0f : static_cast<float>(volume);
}

/// Pink noise from the chance, 2.5 s of it (`createPinkNoiseBuffer`)
std::shared_ptr<SoundBuffer> pinkNoise(double sampleRate, double seconds, SoundRandom& random) {
    auto buffer = std::make_shared<SoundBuffer>();
    buffer->sampleRate = sampleRate;
    const auto length = static_cast<std::size_t>(std::floor(sampleRate * seconds));
    buffer->channels.assign(1, std::vector<float>(length));
    std::vector<float>& data = buffer->channels[0];
    double b0 = 0.0, b1 = 0.0, b2 = 0.0, b3 = 0.0, b4 = 0.0, b5 = 0.0, b6 = 0.0;
    for (std::size_t i = 0; i < length; i++) {
        const double white = random.next() * 2.0 - 1.0;
        b0 = 0.99886 * b0 + white * 0.0555179;
        b1 = 0.99332 * b1 + white * 0.0750759;
        b2 = 0.96900 * b2 + white * 0.1538520;
        b3 = 0.86650 * b3 + white * 0.3104856;
        b4 = 0.55000 * b4 + white * 0.5329522;
        b5 = -0.7616 * b5 - white * 0.0168980;
        data[i] = static_cast<float>((b0 + b1 + b2 + b3 + b4 + b5 + b6 + white * 0.5362) * 0.04);
        b6 = white * 0.115926;
    }
    return buffer;
}

BiquadNode& filter(SoundGraph& graph, BiquadNode::Type type, float frequency, std::optional<float> q = {}) {
    auto& node = graph.add<BiquadNode>(type);
    node.frequency.set(frequency);
    if (q)
        node.q.set(*q);
    return node;
}

GainNode& gain(SoundGraph& graph, float value) {
    auto& node = graph.add<GainNode>();
    node.gain.set(value);
    return node;
}

OscillatorNode& oscillator(SoundGraph& graph, float frequency) {
    auto& node = graph.add<OscillatorNode>();
    node.frequency.set(frequency);
    return node;
}

/// A noise loop from the start of the buffer, through a band-pass, silent until its level is set
BufferSourceNode& loop(SoundGraph& graph, const std::shared_ptr<const SoundBuffer>& buffer) {
    auto& node = graph.add<BufferSourceNode>(buffer);
    node.loop = true;
    return node;
}

enum class CueWave { Sine, Triangle, Square };

struct CueTone {
    double hertz;
    double seconds;
    double level;
    CueWave shape;
    /// After the first (s)
    double from = 0.0;
};

/// `cue`'s tones, as an oscillator through a gain would play them
std::shared_ptr<const SoundBuffer> cueOf(std::span<const CueTone> tones, double rate) {
    // Risen after so long, and heard so long after its end (s)
    constexpr double kRise = 0.006;
    constexpr double kRings = 0.25;
    double seconds = 0.0;
    for (const CueTone& tone : tones)
        seconds = std::max(seconds, tone.from + tone.seconds + kRings);
    auto out = std::make_shared<SoundBuffer>();
    out->sampleRate = rate;
    auto& sound = out->channels.emplace_back(static_cast<std::size_t>(seconds * rate));
    for (const CueTone& tone : tones) {
        const auto frames = static_cast<std::size_t>((tone.seconds + kRings) * rate);
        const double falls = tone.seconds * 0.55;
        const auto from = static_cast<std::size_t>(tone.from * rate);
        for (std::size_t i = 0; i < frames && from + i < sound.size(); i++) {
            const double t = static_cast<double>(i) / rate;
            const double level = tone.level * std::min(1.0, t / kRise) *
                                 (t > falls ? std::exp(-(t - falls) / (tone.seconds * 0.22)) : 1.0);
            const double turn = 2.0 * std::numbers::pi * tone.hertz * t;
            double wave = std::sin(turn);
            // As many of their partials as the rate can carry
            if (tone.shape == CueWave::Triangle) {
                wave = 0.0;
                double sign = 1.0;
                for (int k = 1; k * tone.hertz < rate / 2.0; k += 2, sign = -sign)
                    wave += sign * std::sin(turn * k) / (k * k);
                wave *= 8.0 / (std::numbers::pi * std::numbers::pi);
            } else if (tone.shape == CueWave::Square) {
                wave = 0.0;
                for (int k = 1; k * tone.hertz < rate / 2.0; k += 2)
                    wave += std::sin(turn * k) / k;
                wave *= 4.0 / std::numbers::pi;
            }
            sound[from + i] += static_cast<float>(level * wave);
        }
    }
    return out;
}

} // namespace

CarSound::CarSound(SoundGraph& graph, SoundNode& destination, const CarSoundFiles& files, CarSoundSource source,
                   std::uint32_t seed)
    : graph_(graph), source_(source), random_(seed) {
    // buildGraph
    compressor_ = &graph.add<CompressorNode>(CompressorNode::Settings{
        .threshold = -8.0f, .knee = 12.0f, .ratio = 3.5f, .attack = 0.005f, .release = 0.12f});
    master_ = &gain(graph, gateLevel(paused_));
    user_ = &gain(graph, userLevel(muted_, volume_));
    compressor_->connect(*master_);
    master_->connect(*user_);
    user_->connect(destination);

    // The exhaust's low-pass resonance (`engine.lp` in CarSoundData.cpp)
    exhaustFilter_ = &filter(graph, BiquadNode::Type::Lowpass, 2400.0f, 0.85f);
    exhaustFilter_->connect(*compressor_);
    sampleBus_ = &gain(graph, 0.92f);
    sampleBus_->connect(*exhaustFilter_);

    // Half the V6's firing frequency under the engine loops, low-passed
    subOsc_ = &oscillator(graph, 105.0f);
    subFilter_ = &filter(graph, BiquadNode::Type::Lowpass, 240.0f, 0.7f);
    subGain_ = &gain(graph, 0.0f);
    subOsc_->connect(*subFilter_);
    subFilter_->connect(*subGain_);
    subGain_->connect(*compressor_);
    subOsc_->start(0.0);

    // The turbo spooling (`turbo_ilag`)
    turboOsc_ = &oscillator(graph, 1800.0f);
    auto& turboFilter = filter(graph, BiquadNode::Type::Bandpass, 2200.0f, 3.2f);
    turboGain_ = &gain(graph, 0.0f);
    turboOsc_->connect(turboFilter);
    turboFilter.connect(*turboGain_);
    turboGain_->connect(*compressor_);
    turboOsc_->start(0.0);

    // The gears' whine (`axle.a`, `axle.f`)
    axleOsc_ = &oscillator(graph, 650.0f);
    auto& axleFilter = filter(graph, BiquadNode::Type::Bandpass, 1100.0f, 2.5f);
    axleGain_ = &gain(graph, 0.0f);
    axleOsc_->connect(axleFilter);
    axleFilter.connect(*axleGain_);
    axleGain_->connect(*compressor_);
    axleOsc_->start(0.0);

    noise_ = pinkNoise(graph.sampleRate(), 2.5, random_);

    // A5, A6 with E6, D6 and A5, and a short high one (`rolling_countdown`, `rolling_green`, `blue_flag`,
    // `shift`)
    cues_ = {cueOf(std::array{CueTone{880.0, 0.11, 0.42, CueWave::Triangle}}, graph.sampleRate()),
             cueOf(std::array{CueTone{1760.0, 0.28, 0.44, CueWave::Triangle},
                              CueTone{1319.0, 0.2, 0.22, CueWave::Sine}},
                   graph.sampleRate()),
             cueOf(std::array{CueTone{1175.0, 0.16, 0.3, CueWave::Sine},
                              CueTone{880.0, 0.26, 0.3, CueWave::Sine, 0.15}},
                   graph.sampleRate()),
             cueOf(std::array{CueTone{2600.0, 0.055, 0.32, CueWave::Square}}, graph.sampleRate()),
             // `hud_sector_pb` to `hud_count_go`
             cueOf(std::array{CueTone{1047.0, 0.1, 0.22, CueWave::Sine},
                              CueTone{1397.0, 0.16, 0.22, CueWave::Sine, 0.07}},
                   graph.sampleRate()),
             cueOf(std::array{CueTone{1047.0, 0.1, 0.22, CueWave::Sine},
                              CueTone{1397.0, 0.12, 0.22, CueWave::Sine, 0.07},
                              CueTone{2093.0, 0.22, 0.2, CueWave::Sine, 0.14}},
                   graph.sampleRate()),
             cueOf(std::array{CueTone{784.0, 0.12, 0.24, CueWave::Sine},
                              CueTone{1047.0, 0.12, 0.24, CueWave::Sine, 0.09},
                              CueTone{1319.0, 0.3, 0.24, CueWave::Sine, 0.18}},
                   graph.sampleRate()),
             cueOf(std::array{CueTone{784.0, 0.12, 0.24, CueWave::Sine},
                              CueTone{1047.0, 0.12, 0.24, CueWave::Sine, 0.09},
                              CueTone{1319.0, 0.14, 0.24, CueWave::Sine, 0.18},
                              CueTone{1568.0, 0.4, 0.26, CueWave::Sine, 0.27},
                              CueTone{3136.0, 0.3, 0.06, CueWave::Sine, 0.27}},
                   graph.sampleRate()),
             cueOf(std::array{CueTone{660.0, 0.1, 0.36, CueWave::Sine}}, graph.sampleRate()),
             cueOf(std::array{CueTone{1320.0, 0.38, 0.38, CueWave::Sine},
                              CueTone{990.0, 0.3, 0.16, CueWave::Triangle}},
                   graph.sampleRate())};
    cue_ = &graph.add<BufferSourceNode>(cues_[0]);
    cue_->connect(*master_);

    // The tyres' squeal, a tone, and their scrub, noise (`calculateTyreSound`)
    squealOsc_ = &oscillator(graph, 920.0f);
    squealFilter_ = &filter(graph, BiquadNode::Type::Bandpass, 980.0f, 5.5f);
    squealGain_ = &gain(graph, 0.0f);
    squealOsc_->connect(*squealFilter_);
    squealFilter_->connect(*squealGain_);
    squealGain_->connect(*compressor_);
    squealOsc_->start(0.0);

    auto& scrub = loop(graph, noise_);
    scrubFilter_ = &filter(graph, BiquadNode::Type::Bandpass, 840.0f, 2.4f);
    scrubGain_ = &gain(graph, 0.0f);
    scrub.connect(*scrubFilter_);
    scrubFilter_->connect(*scrubGain_);
    scrubGain_->connect(*compressor_);
    scrub.startAt(0.0);

    // The kerbs' rumble: a low triangle as fast as the ridges come
    kerbOsc_ = &graph.add<OscillatorNode>(440.0f, OscillatorNode::Shape::Triangle);
    kerbOsc_->frequency.set(58.0f);
    kerbFilter_ = &filter(graph, BiquadNode::Type::Lowpass, 155.0f);
    kerbGain_ = &gain(graph, 0.0f);
    kerbOsc_->connect(*kerbFilter_);
    kerbFilter_->connect(*kerbGain_);
    kerbGain_->connect(*compressor_);
    kerbOsc_->start(0.0);

    // Their roar: low noise with a little rattle, on each side swelling with each ridge crossed there
    auto& roar = loop(graph, noise_);
    kerbRoarLow_ = &filter(graph, BiquadNode::Type::Lowpass, static_cast<float>(kRoarLowpassHz), 0.7f);
    kerbRoarRattle_ = &filter(graph, BiquadNode::Type::Bandpass, static_cast<float>(kRoarRattleHz), 1.2f);
    auto& roarBed = gain(graph, 10.0f);
    auto& rattleMix = gain(graph, 7.5f);
    roar.connect(*kerbRoarLow_);
    kerbRoarLow_->connect(roarBed);
    roar.connect(*kerbRoarRattle_);
    kerbRoarRattle_->connect(rattleMix);
    const auto waves = ridgeWave(graph);
    for (std::size_t i = 0; i < kerbSides_.size(); i++) {
        KerbSide& side = kerbSides_[i];
        side.swell = &gain(graph, static_cast<float>(1.0 - kRidgeDepth));
        roarBed.connect(*side.swell);
        rattleMix.connect(*side.swell);
        side.ridges = &graph.add<OscillatorNode>(440.0f, waves);
        side.ridges->frequency.set(40.0f);
        side.depth = &gain(graph, static_cast<float>(kRidgeDepth));
        side.ridges->connect(*side.depth);
        side.depth->connect(*side.swell, side.swell->gain);
        side.level = &gain(graph, 0.0f);
        side.swell->connect(*side.level);
        auto& panner = graph.add<StereoPannerNode>();
        panner.pan.set(i == 0 ? -0.7f : 0.7f);
        side.level->connect(panner);
        panner.connect(*compressor_);
        side.ridges->start(0.0);
    }
    // (Where no other loop of the same noise starts)
    roar.startAt(0.0, 0.125 * noise_->seconds());

    // Grass and gravel off the road (`SURF_GRASS`, `SURF_SAND`)
    auto& gravel = loop(graph, noise_);
    gravelFilter_ = &filter(graph, BiquadNode::Type::Bandpass, 1450.0f, 1.4f);
    gravelGain_ = &gain(graph, 0.0f);
    gravel.connect(*gravelFilter_);
    gravelFilter_->connect(*gravelGain_);
    gravelGain_->connect(*compressor_);
    gravel.startAt(0.0);

    // The wind (`calculateAeroSound`)
    auto& wind = loop(graph, noise_);
    windFilter_ = &filter(graph, BiquadNode::Type::Bandpass, 380.0f, 0.9f);
    windGain_ = &gain(graph, 0.0f);
    wind.connect(*windFilter_);
    windFilter_->connect(*windGain_);
    windGain_->connect(*compressor_);
    wind.startAt(0.0);

    rig_ = std::make_unique<ContactRig>(graph, *compressor_, noise_);

    // loadEngineSounds: the bank if there is one, else the bundled loops, else the synthesised voices alone
    setVoice(Voice::Loading);
    if (files.bank) {
        bank_ = std::make_unique<SoundBank>(graph, *compressor_, *files.bank, files.bankFiles, random_);
        setVoice(Voice::Bank);
        return;
    }
    setVoice(Voice::Synth);
    for (std::size_t i = 0; i < kLayers.size(); i++) {
        if (!files.loops[i])
            continue;
        auto& node = graph.add<BufferSourceNode>(files.loops[i]);
        node.loop = true;
        auto& level = gain(graph, 0.0f);
        node.connect(level);
        level.connect(*sampleBus_);
        node.startAt(0.0, 0.0);
        samples_.push_back({kLayers[i].baseRpm, kLayers[i].centerRpm, kLayers[i].widthRpm, kLayers[i].overrun, &node,
                            &level});
    }
    if (!samples_.empty())
        setVoice(Voice::Samples);
}

CarSound::~CarSound() = default;

void CarSound::setVoice(Voice voice) {
    voice_ = voice;
    const double now = graph_.now();
    if (voice != Voice::Samples)
        for (auto& layer : samples_)
            layer.gain->gain.setTarget(0.0f, now, 0.05);
    if (voice == Voice::Bank || voice == Voice::Loading) {
        subGain_->gain.setTarget(0.0f, now, 0.05);
        turboGain_->gain.setTarget(0.0f, now, 0.05);
        axleGain_->gain.setTarget(0.0f, now, 0.05);
    }
}

void CarSound::play(RaceCue cue) noexcept {
    if (paused_ || muted_)
        return;
    cue_->renew(cues_[static_cast<std::size_t>(cue)]);
    cue_->startAt(graph_.now());
}

void CarSound::setPaused(bool paused) {
    if (paused_ == paused)
        return;
    paused_ = paused;
    master_->gain.setTarget(gateLevel(paused_), graph_.now(), 0.025);
}

void CarSound::setVolume(double volume) {
    const double v = std::min(1.0, std::max(0.0, volume));
    if (v == volume_)
        return;
    volume_ = v;
    user_->gain.setTarget(userLevel(muted_, volume_), graph_.now(), 0.04);
}

void CarSound::setMuted(bool muted) {
    muted_ = muted;
    user_->gain.setTarget(userLevel(muted_, volume_), graph_.now(), 0.04);
}

void CarSound::frame(const CarSoundInputs& in, double seconds) noexcept {
    inside_ = in.inside;
    setPaused(in.paused);
    setMuted(in.muted);
    setVolume(in.volume);
    update(in, seconds);
}

void CarSound::resync() noexcept {
    edgesStale_ = true;
    shiftCutTimer_ = 0.0;
    if (bank_)
        bank_->resync();
    rig_->reset();
    resetKerbRoar();
}

std::array<double, 2> CarSound::kerbSides(const CarSoundInputs& in) {
    const auto on = [&in](std::size_t i) {
        return in.wheelSurfaces[i] == CarSoundInputs::Surface::Kerb && !(in.loadsN[i] < kKerbLeastLoad);
    };
    const auto side = [&on](std::size_t front, std::size_t rear) {
        const bool f = on(front);
        const bool r = on(rear);
        return f && r ? 1.0 : f || r ? 0.8 : 0.0;
    };
    return {side(0, 2), side(1, 3)};
}

double CarSound::updateKerbRoar(const CarSoundInputs& in, const std::array<double, 2>& sides, double speedMs,
                                double dt) {
    const double now = graph_.now();
    const double rateHz = speedMs / (in.kerbRidgeM > 0.2 ? in.kerbRidgeM : kRidgeFallbackM);
    const double ridgeHz = js::min(kMostRidgesHz, rateHz);
    // Low and dull when slow, bright and rasping flat out
    const double tone = clamp(js::pow(speedMs / kRoarToneSpeed, 0.75), 0.55, 2.2);
    kerbRoarLow_->frequency.setTarget(static_cast<float>(kRoarLowpassHz * tone), now, 0.03);
    kerbRoarRattle_->frequency.setTarget(static_cast<float>(kRoarRattleHz * tone), now, 0.03);
    const double depth = ridgeDepth(rateHz);
    const double strength = kRoarLevel * in.kerbVolume * kerbSpeedLevel(speedMs) * (in.inside ? 1.0 : 0.8);
    for (std::size_t i = 0; i < kerbSides_.size(); i++) {
        KerbSide& side = kerbSides_[i];
        // A little apart, so that two sides on kerbs don't stack into one tone
        side.ridges->frequency.setTarget(static_cast<float>(js::max(5.0, ridgeHz) * (i == 1 ? 1.015 : 1.0)),
                                         now, 0.03);
        side.swell->gain.setTarget(static_cast<float>(1.0 - depth), now, 0.03);
        side.depth->gain.setTarget(static_cast<float>(depth), now, 0.03);
        Param& level = side.level->gain;
        if (sides[i] > 0.0) {
            const double wanted = sides[i] * strength;
            if (side.off > kKerbReentry) {
                // It strikes the edge first
                side.on = 0.0;
                level.setTarget(static_cast<float>(js::min(wanted * 1.8, js::max(wanted, 1.0))), now, 0.003);
            } else {
                level.setTarget(static_cast<float>(wanted), now, side.on < kKerbEdge ? 0.025 : 0.012);
            }
            side.on += dt;
            side.off = 0.0;
        } else {
            level.setTarget(0.0f, now, 0.03);
            side.off += dt;
        }
    }
    return ridgeHz;
}

void CarSound::resetKerbRoar() {
    const double now = graph_.now();
    for (KerbSide& side : kerbSides_) {
        side.on = 0.0;
        side.off = std::numeric_limits<double>::infinity();
        side.level->gain.cancelFrom(now);
        side.level->gain.setAt(0.0f, now);
    }
}

double CarSound::bodyworkLevel(const CarSoundInputs& in, double dt) {
    double sum = 0.0;
    for (double v : in.suspensionMs)
        sum += std::abs(std::isfinite(v) ? v : 0.0);
    const double target = clamp(sum / 4.0 / 0.35, 0.0, 1.0);
    bodyworkSmoothed_ += (target - bodyworkSmoothed_) * js::min(1.0, dt / 0.08);
    return bodyworkSmoothed_;
}

CarSound::Squeal CarSound::tyreSqueal(const CarSoundInputs& in) const {
    const double speedMs = js::max(0.0, in.speedKmh / 3.6);
    const double degToRad = kPi / 180.0;
    Squeal out;
    for (std::size_t i = 0; i < 4; i++) {
        const double s = js::hypot(in.slipRatios[i], in.slipAnglesDeg[i] * degToRad);
        const double fz = in.loadsN[i];
        // After CarSoundData.cpp: a = max(min(0.4 s Fz 0.0002 - 0.1, 1), 0) min(u 0.1, 1), retuned
        const double raw =
            js::max(0.0, js::min(1.0, 0.4 * (s * 4.5) * fz * 0.0002 - 0.12)) * js::min(1.0, speedMs * 0.08);
        if (raw > out.amp) {
            out.amp = raw;
            out.pitch = clamp(1.2 - 0.3 * s - fz * 0.00002, 0.55, 1.15);
        }
    }
    return out;
}

void CarSound::update(const CarSoundInputs& in, double seconds) {
    if (muted_ || paused_) {
        edgesStale_ = true;
        return;
    }
    // A physics blow-up must not stick in the smoothed state
    if (!(std::isfinite(in.speedKmh) && std::isfinite(in.rpm) && std::isfinite(in.throttle) &&
          std::isfinite(in.brake)))
        return;
    // The first frame heard after a gap: the gear (here and in the bank) as it is now
    if (edgesStale_) {
        edgesStale_ = false;
        prevGear_ = in.gear;
        shiftCutTimer_ = 0.0;
        if (bank_)
            bank_->resync();
        resetKerbRoar();
    }

    const double now = graph_.now();
    const double tau = 0.024;
    const double dt = clamp(std::isfinite(seconds) ? seconds : 1.0 / 60.0, 0.0, 0.1);

    SoundBank* bank = voice_ == Voice::Bank ? bank_.get() : nullptr;
    const Squeal squeal = tyreSqueal(in);
    // A bank with its own skid recordings plays them in place of the synthesised squeal and scrub
    const bool bankSkid = bank && bank->hasSkid();
    if (bank) {
        const double rpmScale = source_.physicsLimiterRpm && *source_.physicsLimiterRpm != 0.0
                                    ? source_.limiterRpm / *source_.physicsLimiterRpm
                                    : 1.0;
        BankInputs b;
        b.rpm = in.rpm * rpmScale;
        // The load the engine gives: the pedal less the traction control's cut, so the cut is heard
        b.throttle = in.throttle * (1.0 - clamp(in.tcCut, 0.0, 1.0));
        b.pedal = in.throttle;
        b.gear = in.gear;
        b.speedKmh = in.speedKmh;
        b.boostBarGauge = js::max(0.0, in.boostBar - 1.0);
        b.inside = inside_;
        b.limiterRpm = source_.limiterRpm;
        // sqrt: the recordings are already a full skid, so a light slide comes in early
        b.skid = bankSkid ? 0.55 * std::sqrt(squeal.amp) : 0.0;
        b.skidAmount = bankSkid ? std::sqrt(squeal.amp) : 0.0;
        b.skidRate = 0.85 + 0.25 * squeal.pitch;
        b.tcActive = in.tcActive;
        b.bodywork = bodyworkLevel(in, dt);
        b.stalled = in.stalled;
        b.shaftSpeed = in.shaftSpeed;
        b.shaftTorque = in.shaftTorque;
        bank->update(b, dt);
    }

    // The smoothing constants were tuned per 60 Hz frame: scaled to the frame's time
    const auto per60 = [dt](double k) { return 1.0 - js::pow(1.0 - k, dt * 60.0); };
    const double rawRpm = clamp(in.rpm, 4000.0, 15000.0);
    smoothedRpm_ += (rawRpm - smoothedRpm_) * per60(0.28);
    const double rpm = smoothedRpm_;
    const double redlineRpm = 13200.0;

    // calculateEngineSound
    const double mp = clamp(rpm / redlineRpm, 0.25, 1.15);
    const double revCor = mp - 0.5;
    const double accelCmd = clamp(in.throttle, 0.0, 1.0);
    smoothAccel_ += (accelCmd * 0.99 + 0.01 - smoothAccel_) * per60(0.18);
    const double engineLp =
        (0.75 * revCor * revCor + 0.25) * smoothAccel_ + (1.0 - smoothAccel_) * 0.25 * revCor * revCor;

    // A change between forward gears cuts the ignition for 65 ms
    if (in.gear != prevGear_) {
        if (prevGear_ > 0 && in.gear > 0)
            shiftCutTimer_ = 0.065;
        prevGear_ = in.gear;
    }
    if (shiftCutTimer_ > 0.0)
        shiftCutTimer_ = js::max(0.0, shiftCutTimer_ - dt);
    const double shiftDip = shiftCutTimer_ > 0.0 ? 0.52 : 1.0;

    const double cutoffHz = clamp(950.0 + engineLp * 6800.0 + mp * 1400.0, 900.0, 8800.0);
    exhaustFilter_->frequency.setTarget(static_cast<float>(cutoffHz), now, tau);

    const double engineAlive = in.stalled ? 0.0 : 1.0;

    // The bundled loops crossfaded by the revs
    if (voice_ == Voice::Samples) {
        const double onThrottleWeight = (0.35 + 0.65 * smoothAccel_) * engineAlive;
        const double overrunWeight =
            (1.0 - smoothAccel_) * clamp((rpm - 5000.0) / 7000.0, 0.15, 1.0) * engineAlive;
        for (auto& layer : samples_) {
            const double rate = clamp(rpm / layer.baseRpm, 0.30, 2.50);
            layer.source->playbackRate.setTarget(static_cast<float>(rate), now, 0.018);
            const double normDist = std::abs(rpm - layer.centerRpm) / layer.widthRpm;
            // A raised-cosine window, equal power
            const double window = normDist < 1.0 ? js::pow(js::cos(normDist * kPi * 0.5), 1.35) : 0.0;
            const double target = layer.overrun ? window * overrunWeight * 0.34
                                                : window * onThrottleWeight * 0.42 * shiftDip;
            layer.gain->gain.setTarget(static_cast<float>(target), now, tau);
        }
    }

    // A four-stroke V6 fires three times a turn
    const double f0 = (rpm / 60.0) * 3.0;
    const bool synthVoices = voice_ == Voice::Samples || voice_ == Voice::Synth;
    if (synthVoices) {
        subOsc_->frequency.setTarget(static_cast<float>(f0 * 0.5), now, tau);
        subFilter_->frequency.setTarget(static_cast<float>(js::min(260.0, f0 * 0.85)), now, tau);
        const double subLevel = (voice_ == Voice::Samples ? 0.055 : 0.16) * (0.4 + 0.6 * smoothAccel_) * shiftDip *
                                engineAlive;
        subGain_->gain.setTarget(static_cast<float>(subLevel), now, tau);
    }

    // The turbo's lag (`turbo_lag`, `turbo_ilag`)
    turboLag_ += (smoothAccel_ - turboLag_) * per60(0.1);
    const double turboIlag = js::exp(-3.0 * turboLag_);
    if (synthVoices) {
        const double turboFreq = 1650.0 + (1.0 - turboIlag) * 2400.0 + mp * 850.0;
        const double turboAmp = clamp((1.0 - turboIlag) * 0.022 * mp, 0.0, 0.025) * engineAlive;
        turboOsc_->frequency.setTarget(static_cast<float>(turboFreq), now, tau);
        turboGain_->gain.setTarget(static_cast<float>(turboAmp), now, tau);
    }

    // calculateAeroSound: the gears' whine and the wind
    const double speedMs = js::max(0.0, in.speedKmh / 3.6);
    const double u2 = speedMs * speedMs;
    if (synthVoices) {
        // (The web adds the electric machine's power here, times 1.1: none on these cars)
        const double axleFreq = 320.0 + speedMs * 16.5;
        const double axleAmp = clamp(
            0.022 * std::sqrt(speedMs * 0.05) * (0.45 + 0.55 * std::abs(in.throttle - in.brake)), 0.0, 0.028);
        axleOsc_->frequency.setTarget(static_cast<float>(axleFreq), now, tau);
        axleGain_->gain.setTarget(static_cast<float>(axleAmp), now, tau);
    }
    // (Silent with a bank of its own wind)
    const double aeroGain =
        bank && (bank->hasWind() || bank->silencesWind()) ? 0.0 : clamp(u2 * 0.000012, 0.0, 0.075);
    const double aeroCutoff = 260.0 + speedMs * 14.0;
    windFilter_->frequency.setTarget(static_cast<float>(aeroCutoff), now, 0.04);
    windGain_->gain.setTarget(static_cast<float>(aeroGain), now, 0.04);

    // calculateTyreSound (a bank's own skid loops take its place)
    const double maxSquealA = bankSkid ? 0.0 : squeal.amp;
    const double pitchHz = 860.0 * squeal.pitch;
    squealOsc_->frequency.setTarget(static_cast<float>(pitchHz), now, tau);
    squealFilter_->frequency.setTarget(static_cast<float>(pitchHz), now, tau);
    squealGain_->gain.setTarget(static_cast<float>(maxSquealA * 0.032), now, tau);
    scrubFilter_->frequency.setTarget(static_cast<float>(720.0 + maxSquealA * 480.0), now, tau);
    scrubGain_->gain.setTarget(static_cast<float>(maxSquealA * 0.065), now, tau);

    // The kerbs
    const std::array<double, 2> sides = speedMs > 4.0 ? kerbSides(in) : std::array<double, 2>{};
    const double kerbHz = clamp(updateKerbRoar(in, sides, speedMs, dt), 30.0, 145.0);
    const double kerbAmp =
        sides[0] > 0.0 || sides[1] > 0.0 ? clamp(speedMs * 0.00227, 0.025, 0.107) * in.kerbVolume : 0.0;
    kerbOsc_->frequency.setTarget(static_cast<float>(kerbHz), now, 0.015);
    kerbFilter_->frequency.setTarget(static_cast<float>(kerbHz * 2.2), now, 0.015);
    kerbGain_->gain.setTarget(static_cast<float>(kerbAmp), now, 0.015);

    // Grass and gravel
    const bool offTrack =
        (in.surface == CarSoundInputs::Surface::Grass || in.surface == CarSoundInputs::Surface::Runoff) &&
        speedMs > 3.0;
    const double gravelAmp = offTrack ? clamp((0.05 * speedMs + maxSquealA) * 0.028, 0.0, 0.075) : 0.0;
    gravelGain_->gain.setTarget(static_cast<float>(gravelAmp), now, 0.025);

    // Under a bank's own rolling tyres the road's roar is half as loud
    rig_->update(in, source_.closed, bank && bank->hasTyreRolling() ? 0.5 : 1.0, dt);
}

} // namespace lcd
