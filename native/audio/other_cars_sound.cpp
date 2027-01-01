#include "audio/other_cars_sound.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

namespace lcd {

namespace {

constexpr double kPi = std::numbers::pi;
/// Further off a car isn't heard at all, and nearer than this it is as loud as it gets (m)
constexpr double kFarthest = 450.0;
constexpr double kFull = 7.0;
/// m/s
constexpr double kSoundSpeed = 343.0;
/// A camera that moves faster (m/s) was put somewhere else
constexpr double kCut = 140.0;
/// For the road speed of a wheel (m)
constexpr double kWheelRadius = 0.34;
constexpr double kPerTurn = 2.0 * kPi / 60.0;
/// s
constexpr double kScrapeRest = 0.35;

double wheelSpeed(double rpm) {
    return std::abs(rpm) * kPerTurn * kWheelRadius;
}

/// `createPinkNoiseBuffer`'s cheaper kin (the web's `pinkNoise`)
std::shared_ptr<const SoundBuffer> pinkNoise(double sampleRate, double seconds, SoundRandom& random) {
    auto buffer = std::make_shared<SoundBuffer>();
    buffer->sampleRate = sampleRate;
    auto& data = buffer->channels.emplace_back(static_cast<std::size_t>(std::floor(sampleRate * seconds)));
    double b0 = 0.0, b1 = 0.0, b2 = 0.0;
    for (float& sample : data) {
        const double w = random.next() * 2.0 - 1.0;
        b0 = 0.99765 * b0 + w * 0.099046;
        b1 = 0.963 * b1 + w * 0.2965164;
        b2 = 0.57 * b2 + w * 1.0526913;
        sample = static_cast<float>((b0 + b1 + b2 + w * 0.1848) * 0.11);
    }
    return buffer;
}

void setTarget(Param& param, double value, double now, double tau) {
    param.setTarget(static_cast<float>(value), now, tau);
}

} // namespace

NominalGear nominalGear(double speed, double limiterRpm, int gear) {
    const bool gt = limiterRpm < 9500.0;
    const int gears = gt ? 6 : 8;
    const auto topOf = [&](int g) { return (gt ? 78.0 : 95.0) * js::pow(gt ? 0.786 : 0.82, gears - g); };
    int g = std::clamp(gear, 1, gears);
    if (g < gears && speed / topOf(g) > 0.96)
        g++;
    else if (g > 1 && speed / topOf(g) < 0.62)
        g--;
    return {g, limiterRpm * js::max(0.32, js::min(1.0, speed / topOf(g)))};
}

/// The outside of a bank, for every voice that plays it (`SharedBank`)
struct OtherCarsSound::Sound {
    struct Shot {
        std::shared_ptr<const SoundBuffer> buffer;
        double gain = 1.0;
        double rate = 1.0;
    };
    using Loops = std::vector<const SoundBankManifest::Loop*>;

    explicit Sound(ModelSound of) : files(std::move(of.files)), source(of.source) {
        if (!files || !files->bank)
            return;
        bank = &*files->bank;
        const auto split = [](const std::vector<SoundBankManifest::Loop>& from, Loops& onto, Loops& offTo) {
            for (const auto& loop : from)
                (loop.on ? onto : offTo).push_back(&loop);
        };
        const auto& outside = bank->engine[kOutside];
        split(outside, on, off);
        if (bank->front)
            split(bank->front->engine, frontOn, frontOff);
        double lowest = std::numeric_limits<double>::infinity();
        double highest = -lowest;
        for (const auto& loop : outside) {
            lowest = js::min(lowest, loop.key);
            highest = js::max(highest, loop.key);
        }
        lowestRpm = bank->rpmFloor.value_or(lowest * 0.75);
        highestRpm = highest * 1.35;
        if (bank->skid[kOutside])
            skid = buffer(bank->skid[kOutside]->file);
        if (!bank->throttleCut)
            return;
        for (const auto& shot : bank->oneshots) {
            std::vector<Shot>* list = shot.role == "gear_up_ext"     ? &gearUp
                                      : shot.role == "gear_down_ext" ? &gearDown
                                      : shot.role == "backfire_ext"  ? &backfires
                                                                     : nullptr;
            if (list == nullptr)
                continue;
            if (auto b = buffer(shot.file))
                list->push_back({std::move(b), shot.gain.value_or(1.0), shot.rate.value_or(1.0)});
        }
    }

    std::shared_ptr<const SoundBuffer> buffer(const std::string& file) const {
        const auto found = files->bankFiles.find(file);
        return found == files->bankFiles.end() ? nullptr : found->second;
    }

    std::shared_ptr<const CarSoundFiles> files;
    CarSoundSource source;
    /// None: it is silent
    const SoundBankManifest* bank = nullptr;
    Loops on;
    Loops off;
    Loops frontOn;
    Loops frontOff;
    std::shared_ptr<const SoundBuffer> skid;
    double lowestRpm = 0.0;
    double highestRpm = 0.0;
    // Of a bank whose engine hears its gearbox through the throttle
    std::vector<Shot> gearUp;
    std::vector<Shot> gearDown;
    std::vector<Shot> backfires;
};

/// Plays one car: its engine, skid and scrapes into one channel, dulled by the air, from where it is
class OtherCarsSound::Voice {
public:
    Voice(SoundGraph& graph, SoundNode& destination, const std::vector<std::unique_ptr<Sound>>& sounds,
          std::shared_ptr<const SoundBuffer> noise, SoundRandom& random)
        : graph_(graph), random_(random), noise_(std::move(noise)), input_(graph.add<GainNode>(1.0f, true)),
          engine_(graph.add<GainNode>()), skidFilter_(graph.add<BiquadNode>(BiquadNode::Type::Lowpass)),
          air_(graph.add<BiquadNode>(BiquadNode::Type::Lowpass, 18000.0f, 0.5f)),
          panner_(graph.add<PannerNode>(kFull)) {
        engine_.connect(input_);
        skidFilter_.connect(input_);
        input_.connect(air_);
        air_.connect(panner_);
        panner_.connect(destination);
        for (const auto& sound : sounds)
            played_.push_back(sound->bank ? std::make_unique<Played>(*this, *sound) : nullptr);
        for (Shot& shot : shots_) {
            shot.source = &graph.add<BufferSourceNode>(nullptr);
            shot.gain = &graph.add<GainNode>();
            shot.source->connect(*shot.gain);
            shot.gain->connect(engine_);
        }
        for (Scrape& scrape : scrapes_) {
            scrape.source = &graph.add<BufferSourceNode>(noise_);
            scrape.band = &graph.add<BiquadNode>(BiquadNode::Type::Bandpass);
            scrape.gain = &graph.add<GainNode>();
            scrape.source->connect(*scrape.band);
            scrape.band->connect(*scrape.gain);
            scrape.gain->connect(input_);
            scrape.thud = &graph.add<OscillatorNode>();
            scrape.thudGain = &graph.add<GainNode>();
            scrape.thud->connect(*scrape.thudGain);
            scrape.thudGain->connect(input_);
        }
    }

    /// Whose it is; none: free
    std::optional<int> car;
    /// Its place among the nearest
    std::size_t rank = kVoices;

    /// To a car, or to none: what the last one played fades out by itself
    void assign(std::optional<int> to, std::size_t place = kVoices) {
        car = to;
        rank = to ? place : kVoices;
        // (A free one keeps its revs, for what still fades)
        const double rpm = to ? 0.0 : now_.rpm;
        now_ = {};
        now_.rpm = rpm;
    }

    void bind(std::size_t sound) {
        if (sound_ == sound)
            return;
        if (sound_ && played_[*sound_])
            played_[*sound_]->renew();
        sound_ = sound;
        if (!played_[sound])
            return;
        const bool own = played_[sound]->sound.skid != nullptr;
        skidFilter_.setType(own ? BiquadNode::Type::Lowpass : BiquadNode::Type::Bandpass);
        skidFilter_.frequency.set(own ? 9000.0f : 950.0f);
        skidFilter_.q.set(own ? 0.5f : 2.2f);
    }

    void hearByHead(bool on) {
        const auto model = on ? PannerNode::Model::Head : PannerNode::Model::EqualPower;
        if (panner_.model() != model)
            panner_.setModel(model);
    }

    /// @param from where the car is, by the listener's own directions (m)
    /// @param pitch how much higher it is heard, as it comes or goes
    /// @param cut the listener was put somewhere else
    /// @param cone 0 from straight behind the car, 180 from ahead (degrees)
    void drive(const HeardCar& p, const Vector3& from, double distance, double pitch, bool cut, double now,
               double dt, double cone);

    /// What it plays fades out and stops
    void silence(double now, double dt) {
        if (!sound_ || !played_[*sound_])
            return;
        Played& played = *played_[*sound_];
        const double rpm = now_.rpm == 0.0 ? 1.0 : now_.rpm;
        for (LoopGrid* grid : {&played.on, &played.off, &played.frontOn, &played.frontOff})
            grid->update(rpm, 0.0, true, now, dt, 0.05, 0.02, now_.pitch);
        played.skid.set(0.0, 1.0, now, dt, 0.05);
    }

private:
    /// What it plays of one bank
    struct Played {
        Played(Voice& voice, const Sound& of)
            : sound(of), on(voice.graph_, voice.engine_, of.on, voice.random_),
              off(voice.graph_, voice.engine_, of.off, voice.random_),
              frontOn(voice.graph_, voice.engine_, of.frontOn, voice.random_),
              frontOff(voice.graph_, voice.engine_, of.frontOff, voice.random_),
              skid(voice.graph_, voice.skidFilter_, 0.0, voice.random_) {
            const auto fill = [&of](LoopGrid& grid, const Sound::Loops& loops) {
                for (const auto* loop : loops)
                    if (LoopVoice* v = grid.voiceFor(loop->key))
                        v->buffer = of.buffer(loop->file);
            };
            fill(on, of.on);
            fill(off, of.off);
            fill(frontOn, of.frontOn);
            fill(frontOff, of.frontOff);
            skid.buffer = of.skid ? of.skid : voice.noise_;
        }
        void renew() {
            for (LoopGrid* grid : {&on, &off, &frontOn, &frontOff})
                grid->renew();
            skid.renew();
        }

        const Sound& sound;
        LoopGrid on;
        LoopGrid off;
        LoopGrid frontOn;
        LoopGrid frontOff;
        LoopVoice skid;
    };
    /// One of a bank's short sounds, over the engine
    struct Shot {
        BufferSourceNode* source = nullptr;
        GainNode* gain = nullptr;
    };
    /// A burst of noise with a thud under it
    struct Scrape {
        BufferSourceNode* source = nullptr;
        BiquadNode* band = nullptr;
        GainNode* gain = nullptr;
        OscillatorNode* thud = nullptr;
        GainNode* thudGain = nullptr;
    };
    /// Of the car that it plays
    struct Now {
        double throttle = 0.0;
        double rpm = 0.0;
        int nominalGear = 1;
        int gear = 0;
        double shift = 0.0;
        /// Since an up-shift's cut, and since a down-shift's blip; below 0: none
        double cut = std::numeric_limits<double>::infinity();
        double blip = -1.0;
        bool backfires = false;
        double pitch = 1.0;
        double skid = 0.0;
        bool touched = false;
        double scrapeRest = 0.0;
        bool placed = false;
    };

    void playShot(const std::vector<Sound::Shot>& list, double gain, double now, double rate = 1.0);
    void scrape(double strength, double now);
    static double skidOf(const HeardCar& p, double speed);

    SoundGraph& graph_;
    SoundRandom& random_;
    std::shared_ptr<const SoundBuffer> noise_;
    GainNode& input_;
    GainNode& engine_;
    /// The noise of a skid is narrowed, a bank's own only dulled
    BiquadNode& skidFilter_;
    BiquadNode& air_;
    PannerNode& panner_;
    /// Of each sound; null for a silent one
    std::vector<std::unique_ptr<Played>> played_;
    std::optional<std::size_t> sound_;
    std::array<Shot, 6> shots_;
    // (A scrape rings for up to 0.73 s, and the next one comes after 0.35 s at the soonest)
    std::array<Scrape, 3> scrapes_;
    Now now_;
};

void OtherCarsSound::Voice::drive(const HeardCar& p, const Vector3& from, double distance, double pitch,
                                  bool cut, double now, double dt, double cone) {
    if (!sound_ || !played_[*sound_])
        return;
    Played& played = *played_[*sound_];
    const Sound& sound = played.sound;
    const SoundBankManifest& bank = *sound.bank;
    const auto& front = bank.front;

    const std::array<std::pair<Param*, double>, 3> places{
        {{&panner_.x, from.x}, {&panner_.y, from.y}, {&panner_.z, from.z}}};
    for (const auto& [param, to] : places) {
        if (cut || !now_.placed) {
            param->cancelFrom(now);
            param->setAt(static_cast<float>(to), now);
        } else {
            setTarget(*param, to, now, 0.015);
        }
    }
    // The air takes the high notes of a far car first
    const double coneHz = front && !front->lowpass.empty() ? lerpTable(front->lowpass, cone)
                                                           : std::numeric_limits<double>::infinity();
    setTarget(air_.frequency, js::min(coneHz, js::max(1400.0, 18000.0 / (1.0 + distance / 70.0))), now, 0.05);
    now_.pitch = cut || !now_.placed ? pitch : now_.pitch + (pitch - now_.pitch) * js::min(1.0, dt / 0.06);
    now_.placed = true;

    const double pedal = clamp(p.throttle, 0.0, 1.0);
    now_.throttle += (pedal - now_.throttle) * js::min(1.0, dt * (pedal > now_.throttle ? 18.0 : 10.0));

    const double speed = js::hypot(p.velocity.x, p.velocity.z);
    double wantedRpm = 0.0;
    int gear = 0;
    if (p.rpm > 0.0) {
        const auto& other = sound.source.physicsLimiterRpm;
        wantedRpm = p.rpm * (other && *other != 0.0 ? sound.source.limiterRpm / *other : 1.0);
        gear = p.gear;
    } else {
        // Spinning driven wheels rev it
        const double driven =
            0.5 * (std::abs(p.wheelRpms[2]) + std::abs(p.wheelRpms[3])) * kPerTurn * kWheelRadius;
        const NominalGear nominal =
            nominalGear(js::max(speed, driven), sound.source.limiterRpm, now_.nominalGear);
        now_.nominalGear = gear = nominal.gear;
        wantedRpm = nominal.rpm;
    }
    const bool direct = bank.throttleCut;
    if (gear != now_.gear) {
        const bool up = gear > now_.gear;
        if (direct && now_.gear > 0 && gear > 0) {
            playShot(up ? sound.gearUp : sound.gearDown, 1.0, now);
            (up ? now_.cut : now_.blip) = 0.0;
        } else if (!direct && now_.gear > 0 && up) {
            now_.shift = 0.06;
        }
        now_.gear = gear;
    }
    now_.shift = js::max(0.0, now_.shift - dt);
    wantedRpm = clamp(wantedRpm, sound.lowestRpm, sound.highestRpm);
    now_.rpm = now_.rpm == 0.0 ? wantedRpm : now_.rpm + (wantedRpm - now_.rpm) * js::min(1.0, dt / 0.03);

    double heard = now_.throttle;
    if (direct) {
        const double blip = shiftBlipLevel(bank.blip, now_.blip < 0.0 ? -1.0 : now_.blip + dt / 2.0);
        heard = now_.cut < bank.cutSeconds.value_or(0.0) ? 0.0 : js::max(pedal, blip);
        now_.cut += dt;
        if (now_.blip >= 0.0)
            now_.blip = now_.blip + dt > (bank.blip ? bank.blip->end : 0.0) ? -1.0 : now_.blip + dt;
    }
    const SoundTable& curve = bank.throttleCurve[kOutside];
    const double onness = curve.empty() ? heard : lerpTable(curve, heard);
    const bool shifts = !direct && now_.shift > 0.0;
    const bool near = rank < kHeadVoices;
    const auto& gains = bank.throttleGain[kOutside];
    const double onGain = gains ? lerpTable(gains->on, heard) : js::sin(onness * kPi * 0.5);
    const double offGain = gains ? lerpTable(gains->off, heard) : js::cos(onness * kPi * 0.5);
    // Of a far one only the loops on the throttle, never wholly gone as it lifts
    const double on = (near ? onGain : js::max(0.6, onGain)) * (shifts ? 0.55 : 1.0);
    const double off = near ? offGain * (shifts ? 0.75 : 1.0) : 0.0;
    const double tau = direct ? 0.006 : 0.03;
    const double behind = front ? lerpTable(front->rearGain, cone) : 1.0;
    played.on.update(now_.rpm, on * behind, true, now, dt, tau, 0.02, now_.pitch, heard);
    played.off.update(now_.rpm, off * behind, true, now, dt, tau, 0.02, now_.pitch, heard);
    if (front) {
        const double ahead = lerpTable(front->frontGain, cone);
        const double frontOn = lerpTable(front->throttle.on, heard);
        const double frontOff = lerpTable(front->throttle.off, heard);
        played.frontOn.update(now_.rpm, (near ? frontOn : js::max(0.6, frontOn)) * ahead, true, now, dt, tau,
                              0.02, now_.pitch);
        played.frontOff.update(now_.rpm, near ? frontOff * ahead : 0.0, true, now, dt, tau, 0.02, now_.pitch);
    }

    if (bank.backfire && !sound.backfires.empty() && near) {
        const SoundBankManifest::Backfire& spec = *bank.backfire;
        if (pedal >= spec.triggerGas) {
            now_.backfires = true;
        } else if (now_.backfires && pedal <= spec.maxGas) {
            now_.backfires = false;
            if (now_.rpm >= spec.minRpm && now_.rpm <= spec.maxRpm &&
                random_.next() < spec.chance[kOutside].value_or(1.0)) {
                const double jitter = spec.pitchJitter[kOutside].value_or(0.0);
                const double level = lerpTable(spec.throttleGain[kOutside], pedal);
                playShot(sound.backfires, level, now,
                         jitter > 0.0 ? js::pow(2.0, ((2.0 * random_.next() - 1.0) * jitter) / 12.0) : 1.0);
            }
        }
    }

    const double skid = skidOf(p, speed);
    now_.skid += (skid - now_.skid) * js::min(1.0, dt / (skid > now_.skid ? 0.04 : 0.12));
    const double level = (sound.skid ? 0.5 : 0.9) * std::sqrt(now_.skid);
    played.skid.set(near ? level : 0.0, (0.9 + 0.2 * now_.skid) * now_.pitch, now, dt, 0.05);

    now_.scrapeRest = js::max(0.0, now_.scrapeRest - dt);
    if (p.touched && !now_.touched && now_.scrapeRest == 0.0 && distance < 120.0) {
        scrape(js::min(1.0, 0.35 + speed / 70.0), now);
        now_.scrapeRest = kScrapeRest;
    }
    now_.touched = p.touched;
}

/// From 0 to 1: how far it slides across the way it points, and how far its wheels are from rolling
double OtherCarsSound::Voice::skidOf(const HeardCar& p, double speed) {
    if (!(speed > 6.0))
        return 0.0;
    const Quaternion& q = p.orientation;
    const double fx = 2.0 * (q.x * q.z + q.w * q.y);
    const double fz = 1.0 - 2.0 * (q.x * q.x + q.y * q.y);
    const double size = js::hypot(fx, fz);
    const double along = (fx * p.velocity.x + fz * p.velocity.z) / ((size == 0.0 ? 1.0 : size) * speed);
    const double angle = js::acos(clamp(std::abs(along), -1.0, 1.0));
    double slip = 0.0;
    for (const double rpm : p.wheelRpms)
        slip = js::max(slip, std::abs(wheelSpeed(rpm) - speed) / js::max(8.0, speed));
    return js::max(clamp((angle - 0.07) / 0.18, 0.0, 1.0), clamp((slip - 0.12) / 0.3, 0.0, 1.0)) *
           js::min(1.0, speed / 15.0);
}

void OtherCarsSound::Voice::playShot(const std::vector<Sound::Shot>& list, double gain, double now,
                                     double rate) {
    if (list.empty())
        return;
    const auto index =
        static_cast<std::size_t>(std::floor(random_.next() * static_cast<double>(list.size())));
    const Sound::Shot& shot = list[index];
    const auto free =
        std::find_if(shots_.begin(), shots_.end(), [](const Shot& s) { return !s.source->playing(); });
    if (free == shots_.end())
        return;
    free->source->renew(shot.buffer);
    free->source->playbackRate.reset(static_cast<float>(shot.rate * rate * now_.pitch));
    free->gain->gain.reset(static_cast<float>(shot.gain * gain));
    free->source->startAt(now);
}

void OtherCarsSound::Voice::scrape(double strength, double now) {
    const auto free =
        std::find_if(scrapes_.begin(), scrapes_.end(), [](const Scrape& s) { return !s.source->playing(); });
    if (free == scrapes_.end())
        return;
    const double length = 0.18 + 0.25 * strength;
    free->source->renew(noise_);
    free->source->playbackRate.reset(static_cast<float>(0.8 + random_.next() * 0.5));
    free->band->renew();
    free->band->frequency.reset(static_cast<float>(1400.0 + random_.next() * 900.0));
    free->band->q.reset(1.3f);
    Param& level = free->gain->gain;
    level.reset(1.0f);
    level.setAt(0.0f, now);
    level.rampTo(static_cast<float>(1.6 * strength), now + 0.008);
    level.setTarget(0.0f, now + 0.03, length / 3.0);
    free->source->startAt(now, random_.next() * (noise_->seconds() - 1.0));
    free->source->stop(now + length + 0.3);
    free->thud->renew();
    free->thud->frequency.setAt(95.0f, now);
    free->thud->frequency.rampByShareTo(45.0f, now + 0.12);
    Param& thud = free->thudGain->gain;
    thud.reset(1.0f);
    thud.setAt(static_cast<float>(0.9 * strength), now);
    thud.setTarget(0.0f, now + 0.01, 0.04);
    free->thud->start(now);
    free->thud->stop(now + 0.3);
}

OtherCarsSound::OtherCarsSound(SoundGraph& graph, SoundNode& destination, std::vector<ModelSound> sounds,
                               std::uint32_t seed)
    : graph_(graph), random_(seed) {
    auto& limiter = graph.add<CompressorNode>(CompressorNode::Settings{
        .threshold = -10.0f, .knee = 10.0f, .ratio = 4.0f, .attack = 0.004f, .release = 0.15f});
    limiter.connect(destination);
    cabin_ = &graph.add<BiquadNode>(BiquadNode::Type::Lowpass, 18000.0f, 0.6f);
    cabin_->connect(limiter);
    bus_ = &graph.add<GainNode>(0.85f);
    bus_->connect(*cabin_);
    const auto noise = pinkNoise(graph.sampleRate(), 3.0, random_);
    for (ModelSound& sound : sounds)
        sounds_.push_back(std::make_unique<Sound>(std::move(sound)));
    for (std::size_t i = 0; i < kVoices; i++)
        voices_.push_back(std::make_unique<Voice>(graph, *bus_, sounds_, noise, random_));
}

OtherCarsSound::~OtherCarsSound() = default;

void OtherCarsSound::frame(const HeardCars& in, double seconds) noexcept {
    const double now = graph_.now();
    const double dt = clamp(seconds, 1e-4, 0.1);

    bool cut = !ears_;
    if (cut) {
        earsMove_ = {};
    } else {
        const Vector3 move = (in.ears - *ears_) / dt;
        cut = lengthSquared(move) > kCut * kCut;
        earsMove_ = cut ? Vector3{} : lerp(earsMove_, move, js::min(1.0, dt / 0.12));
    }
    ears_ = in.ears;

    // Through the helmet and the bodywork
    inside_ += ((in.inside ? 1.0 : 0.0) - inside_) * js::min(1.0, dt / 0.12);
    setTarget(cabin_->frequency, 18000.0 - inside_ * 15000.0, now, 0.03);
    setTarget(bus_->gain, 0.85 - inside_ * 0.35, now, 0.03);

    // The nearest first
    struct Near {
        const HeardCar* car = nullptr;
        double distance = 0.0;
        bool taken = false;
    };
    std::array<Near, kVoices> nearest{};
    const std::size_t most = in.plain ? kPlainVoices : kVoices;
    std::size_t count = 0;
    for (std::size_t c = 0; in.on && c < std::min(in.count, HeardCars::kMost); c++) {
        const HeardCar& car = in.cars[c];
        const double d = distance(car.position, *ears_);
        if (!(d < kFarthest) || car.sound >= sounds_.size())
            continue;
        if (count < most)
            count++;
        else if (d >= nearest[count - 1].distance)
            continue;
        std::size_t i = count - 1;
        for (; i > 0 && nearest[i - 1].distance > d; i--)
            nearest[i] = nearest[i - 1];
        nearest[i] = {&car, d};
    }

    // A voice stays with its car while that is among them
    for (auto& voice : voices_) {
        if (!voice->car)
            continue;
        const auto found = std::find_if(nearest.begin(), nearest.begin() + static_cast<std::ptrdiff_t>(count),
                                        [&](const Near& n) { return !n.taken && n.car->id == *voice->car; });
        if (found == nearest.begin() + static_cast<std::ptrdiff_t>(count)) {
            voice->assign(std::nullopt);
        } else {
            found->taken = true;
            voice->rank = static_cast<std::size_t>(found - nearest.begin());
        }
    }
    for (std::size_t i = 0; i < count; i++) {
        if (nearest[i].taken)
            continue;
        const auto free = std::find_if(voices_.begin(), voices_.end(), [](const auto& v) { return !v->car; });
        if (free == voices_.end())
            break;
        (*free)->assign(nearest[i].car->id, i);
    }

    for (auto& voice : voices_) {
        if (!voice->car) {
            voice->silence(now, dt);
            continue;
        }
        const HeardCar& car = *nearest[voice->rank].car;
        const double away = nearest[voice->rank].distance;
        voice->bind(car.sound);
        voice->hearByHead(!in.plain && voice->rank < kHeadVoices);
        const Vector3 to = car.position - *ears_;
        // As it comes the notes are higher, as it goes lower
        double pitch = 1.0;
        if (away > 0.5) {
            const Vector3 way{to.x / away, to.y / away, to.z / away};
            const double comes = -dot(car.velocity, way);
            pitch =
                clamp((kSoundSpeed + dot(earsMove_, way)) / (kSoundSpeed - js::min(comes, kSoundSpeed * 0.8)),
                      0.6, 1.7);
        }
        const Quaternion& q = car.orientation;
        const Vector3 ahead{2.0 * (q.x * q.z + q.w * q.y), 2.0 * (q.y * q.z - q.w * q.x),
                            1.0 - 2.0 * (q.x * q.x + q.y * q.y)};
        const double cone =
            away > 0.01 ? (js::acos(clamp(dot(ahead, to) / away, -1.0, 1.0)) * 180.0) / kPi : 0.0;
        voice->drive(car, {dot(to, in.right), dot(to, in.up), dot(to, in.back)}, away, pitch, cut, now, dt,
                     cone);
    }
}

} // namespace lcd
