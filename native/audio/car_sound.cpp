#include "audio/car_sound.hpp"

#include "audio/bundled_loops.hpp"
#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>

// Ported from the web version's src/lib/sim/CarAudio.ts (CarAudioEngine: buildGraph, loadEngineSounds,
// loadRealSamples, setEngineVoice, setPaused, setMuted, update, kerbSides,
// tyreSqueal, bodyworkLevel), in the same order of operations: each parameter gets the same events, and the
// chance is drawn on in the same order. The kerbs' sound (kerbRumble, updateKerbs) is the port's own

namespace lcd {

namespace {

constexpr double kPi = std::numbers::pi;

/// A wheel that carries less is in the air (N)
constexpr double kKerbLeastLoad = 150.0;
/// A side of the car on a kerb, both its wheels, at full speed: some 10 dB under an engine at full throttle
constexpr double kKerbLevel = 0.095;
/// Its recording's length (s), and the speed at which it is played as it is (km/h)
constexpr double kKerbSeconds = 3.0;

/// How fast the kerbs' rumble is played at a speed: its pitch goes up slowly, by a half from 40 to 120 km/h
double kerbRate(double speedKmh) {
    return clamp(0.5 + speedKmh / 240.0, 0.5, 1.65);
}

/// Its loudness at a speed (km/h): gone at a walking pace, nearly whole from 40 km/h
const SoundTable kKerbLoudness = {{5.0, 0.0}, {20.0, 0.25}, {40.0, 0.75}, {80.0, 0.94}, {120.0, 1.0}};

/// Tyres over a kerb, a loop made up here and not the web's (its noise swelling evenly with each ridge is
/// heard as a buzz): blows that come unevenly, no two alike, each ringing through the tyre and the body and
/// dying away. Its bands are set after Assetto Corsa's kerbs, measured: most of it from 120 to 500 Hz, next
/// to nothing under 60
std::shared_ptr<const SoundBuffer> kerbRumble(double sampleRate) {
    struct Mode {
        double hz;
        double level;
        double decay;
    };
    // The last three are the tread's slap
    constexpr std::array<Mode, 12> kModes{{{95.0, 0.45, 0.028},
                                           {135.0, 0.8, 0.028},
                                           {175.0, 0.75, 0.028},
                                           {230.0, 0.7, 0.028},
                                           {290.0, 0.75, 0.028},
                                           {355.0, 1.0, 0.028},
                                           {450.0, 0.65, 0.028},
                                           {580.0, 0.5, 0.024},
                                           {820.0, 0.35, 0.018},
                                           {1250.0, 0.3, 0.01},
                                           {1800.0, 0.22, 0.008},
                                           {2600.0, 0.12, 0.006}}};
    constexpr double kBlowsPerSecond = 48.0;
    constexpr double kRise = 0.003;
    auto buffer = std::make_shared<SoundBuffer>();
    buffer->sampleRate = sampleRate;
    const auto length = static_cast<std::size_t>(std::floor(sampleRate * kKerbSeconds));
    std::vector<double> sum(length);
    // (Numbers of its own, so that the car's other sounds keep theirs)
    SoundRandom random(0x6b657262);
    for (double at = 0.0; at < kKerbSeconds; at += (0.4 + 1.2 * random.next()) / kBlowsPerSecond) {
        const double blow = 0.7 + 0.6 * random.next();
        const auto first = static_cast<std::size_t>(at * sampleRate);
        for (const Mode& mode : kModes) {
            const double level = blow * mode.level * (0.5 + random.next());
            const double hz = mode.hz * (0.92 + 0.16 * random.next());
            const double phase = 2.0 * kPi * random.next();
            const auto rings = static_cast<std::size_t>(sampleRate * mode.decay * 7.0);
            for (std::size_t i = 0; i < rings; i++) {
                const double t = static_cast<double>(i) / sampleRate;
                // (What rings past the end goes on at the beginning: no seam)
                sum[(first + i) % length] += level * (1.0 - js::exp(-t / kRise)) * js::exp(-t / mode.decay) *
                                             js::sin(2.0 * kPi * hz * t + phase);
            }
        }
    }
    double power = 0.0;
    for (const double v : sum)
        power += v * v;
    // To an rms of 1: the level is the player's side
    const double scale = 1.0 / std::sqrt(power / static_cast<double>(length));
    auto& data = buffer->channels.emplace_back(length);
    for (std::size_t i = 0; i < length; i++)
        data[i] = static_cast<float>(sum[i] * scale);
    return buffer;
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

    // The kerbs' rumble, one loop for each side, begun apart
    const auto rumble = kerbRumble(graph.sampleRate());
    for (std::size_t i = 0; i < kerbSides_.size(); i++) {
        KerbSide& side = kerbSides_[i];
        side.rumble = &loop(graph, rumble);
        side.level = &gain(graph, 0.0f);
        side.rumble->connect(*side.level);
        auto& panner = graph.add<StereoPannerNode>();
        panner.pan.set(i == 0 ? -0.7f : 0.7f);
        side.level->connect(panner);
        panner.connect(*compressor_);
        side.rumble->startAt(0.0, i == 0 ? 0.0 : 0.43 * kKerbSeconds);
    }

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
    for (std::size_t i = 0; i < kBundledLoops.size(); i++) {
        if (!files.loops[i])
            continue;
        auto& node = graph.add<BufferSourceNode>(files.loops[i]);
        node.loop = true;
        auto& level = gain(graph, 0.0f);
        node.connect(level);
        level.connect(*sampleBus_);
        node.startAt(0.0, 0.0);
        samples_.push_back({kBundledLoops[i], &node, &level});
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
    silenceKerbs();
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

void CarSound::updateKerbs(const CarSoundInputs& in) {
    const double now = graph_.now();
    const std::array<double, 2> sides = kerbSides(in);
    const double speedKmh = std::abs(in.speedKmh);
    const double level =
        kKerbLevel * in.kerbVolume * lerpTable(kKerbLoudness, speedKmh) * (in.inside ? 1.0 : 0.8);
    for (std::size_t i = 0; i < kerbSides_.size(); i++) {
        KerbSide& side = kerbSides_[i];
        // A little apart, so that two sides on kerbs don't move as one
        side.rumble->playbackRate.setTarget(static_cast<float>(kerbRate(speedKmh) * (i == 1 ? 1.03 : 1.0)),
                                            now, 0.03);
        side.level->gain.setTarget(static_cast<float>(sides[i] * level), now, sides[i] > 0.0 ? 0.012 : 0.045);
    }
}

void CarSound::silenceKerbs() {
    const double now = graph_.now();
    for (KerbSide& side : kerbSides_) {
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
        silenceKerbs();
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
        b.motorPower = in.motorPower;
        b.motorRpm = in.motorRpm;
        bank->update(b, dt);
    }

    // The smoothing constants were tuned per 60 Hz frame: scaled to the frame's time
    const auto per60 = [dt](double k) { return 1.0 - js::pow(1.0 - k, dt * 60.0); };
    const double rawRpm = clamp(in.rpm, kBundledLowest, kBundledHighest);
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
        const double overrunWeight = (1.0 - smoothAccel_) * overrunShare(rpm) * engineAlive;
        for (auto& layer : samples_) {
            const double rate = clamp(rpm / layer.loop.baseRpm, 0.30, 2.50);
            layer.source->playbackRate.setTarget(static_cast<float>(rate), now, 0.018);
            const double window = bundledShare(layer.loop, rpm);
            const double target = layer.loop.overrun ? window * overrunWeight * kOverrunLevel
                                                     : window * onThrottleWeight * kBundledLevel * shiftDip;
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
        const double axleFreq = 320.0 + speedMs * 16.5 + std::abs(in.motorPower) * 1.1;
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

    updateKerbs(in);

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
