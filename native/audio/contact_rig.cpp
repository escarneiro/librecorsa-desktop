#include "audio/contact_rig.hpp"

#include "audio/car_sound.hpp"
#include "core/jsmath.hpp"

#include <cmath>

// Ported from the web version's src/lib/sim/contact-acoustics.ts (ContactAcousticsRig), in the same order of
// operations

namespace lcd {

namespace {

/// The squeal's pitch by wheel: the front discs are larger, and ring lower
constexpr std::array<double, 4> kBrakePitch{0.49, 0.49, 0.54, 0.54};

/// 0 at `a`, 1 at `b`, and no further; 0 for no number
double ramp(double x, double a, double b) {
    const double u = (x - a) / (b - a);
    return u > 0.0 ? (u < 1.0 ? u : 1.0) : 0.0;
}

double number(double x, double otherwise = 0.0) {
    return std::isfinite(x) ? x : otherwise;
}

void setTarget(Param& param, double value, double at, double tau) {
    if (std::isfinite(value))
        param.setTarget(static_cast<float>(value), at, tau);
}

} // namespace

ContactRig::ContactRig(SoundGraph& graph, SoundNode& destination,
                       const std::shared_ptr<const SoundBuffer>& noise)
    : graph_(graph) {
    const auto filter = [&graph](BiquadNode::Type type, float hertz) -> BiquadNode& {
        auto& node = graph.add<BiquadNode>(type);
        node.frequency.set(hertz);
        return node;
    };
    const auto gain = [&graph](float value) -> GainNode& {
        auto& node = graph.add<GainNode>();
        node.gain.set(value);
        return node;
    };
    const auto tone = [&graph](float hertz, OscillatorNode::Shape shape) -> OscillatorNode& {
        auto& node = graph.add<OscillatorNode>(440.0f, shape);
        node.frequency.set(hertz);
        return node;
    };
    using Type = BiquadNode::Type;
    using Shape = OscillatorNode::Shape;

    out_ = &filter(Type::Lowpass, 14000.0f);
    out_->q.set(0.7f);
    out_->connect(destination);

    // Each from another place in the noise: copies that run together add up
    roar_ = noiseVoice(noise, 230.0f, 1.1f, 0.25);
    rattle_ = noiseVoice(noise, 2150.0f, 3.6f, 0.5);
    stones_ = noiseVoice(noise, 3400.0f, 4.5f, 0.75);

    thumpOsc_ = &tone(64.0f, Shape::Sine);
    auto& thumpFilter = filter(Type::Lowpass, 125.0f);
    thumpGain_ = &gain(0.0f);
    thumpOsc_->connect(thumpFilter);
    thumpFilter.connect(*thumpGain_);
    thumpGain_->connect(*out_);
    thumpOsc_->start(0.0);

    // The ring of a disc: a sine and another, out of tune with it, through a narrow band
    brakeOsc_ = &tone(3650.0f, Shape::Sine);
    brakeRing_ = &tone(5180.0f, Shape::Triangle);
    auto& ringGain = gain(0.39f);
    brakeFilter_ = &filter(Type::Bandpass, 3800.0f);
    brakeFilter_->q.set(11.0f);
    brakeGain_ = &gain(0.0f);
    brakeOsc_->connect(*brakeFilter_);
    brakeRing_->connect(ringGain);
    ringGain.connect(*brakeFilter_);
    brakeFilter_->connect(*brakeGain_);
    brakeGain_->connect(*out_);
    brakeOsc_->start(0.0);
    brakeRing_->start(0.0);
}

ContactRig::Voice ContactRig::noiseVoice(const std::shared_ptr<const SoundBuffer>& noise, float hertz,
                                         float q, double from) {
    auto& source = graph_.add<BufferSourceNode>(noise);
    source.loop = true;
    auto& filter = graph_.add<BiquadNode>(BiquadNode::Type::Bandpass);
    filter.frequency.set(hertz);
    filter.q.set(q);
    auto& gain = graph_.add<GainNode>();
    gain.gain.set(0.0f);
    source.connect(filter);
    filter.connect(gain);
    gain.connect(*out_);
    source.startAt(0.0, from * noise->seconds());
    return {&filter, &gain};
}

void ContactRig::update(const CarSoundInputs& in, bool closed, double roarShare, double seconds) {
    const double now = graph_.now();
    const double dt = number(seconds);
    const double speed = js::max(0.0, number(in.speedKmh) / 3.6);
    const double pedal = js::min(1.0, js::max(0.0, number(in.brake)));
    const double frontShare = js::min(0.8, js::max(0.3, number(in.brakeBiasPct, 56.0) / 100.0));

    // After a gap, or a jump along the track, what came before is another moment's
    const bool fresh =
        fresh_ || now - lastTime_ > dt + 0.1 || std::abs(in.along - lastPlace_) > 5.0 + 2.0 * speed * dt;
    fresh_ = false;
    lastTime_ = now;
    lastPlace_ = in.along;
    const auto per60 = [dt](double k) { return 1.0 - js::pow(1.0 - k, dt * 60.0); };
    const auto ease = [&](double k) { return fresh ? 1.0 : per60(k); };

    double roar = 0.0;
    double roarTone = 0.0;
    double thump = 0.0;
    std::size_t thumpWheel = 0;
    double rattle = 0.0;
    double brake = 0.0;
    std::size_t brakeWheel = 0;

    for (std::size_t i = 0; i < wheels_.size(); i++) {
        Wheel& wheel = wheels_[i];
        // The tread's own speed
        const double tread = speed * std::abs(1.0 + number(in.slipRatios[i]));

        const bool onAsphalt = in.wheelSurfaces[i] == CarSoundInputs::Surface::Asphalt;
        wheel.onAsphalt +=
            ((onAsphalt ? 1.0 : 0.0) - wheel.onAsphalt) * ease(onAsphalt ? 1.0 / 6.0 : 1.0 / 3.0);
        const double roll = js::pow(js::max(speed, tread) * 0.015, 1.1);
        const double slide = ramp(number(in.combinedSlips[i]), 0.0, 5.0);
        const double load = 0.2 + 0.2 * ramp(number(in.loadsN[i]), 0.0, 13000.0);
        roar += load * (1.0 - 0.33 * slide * slide) * roll * wheel.onAsphalt;
        roarTone += js::min(1.0, js::pow(roll, 1.2));

        // The dampers and the chassis
        const double shockSpeed = number(in.suspensionMs[i]);
        const double damper = js::pow(js::min(1.0, std::abs(shockSpeed) / 10.0), 0.7);
        if (damper > thump) {
            thump = damper;
            thumpWheel = i;
        }
        if (fresh) {
            wheel.shockAcceleration = 0.0;
        } else if (dt > 1e-6) {
            const double acceleration = std::abs((shockSpeed - wheel.shockSpeed) / dt);
            wheel.shockAcceleration += (acceleration - wheel.shockAcceleration) *
                                       per60(acceleration > wheel.shockAcceleration ? 0.5 : 0.06);
        }
        wheel.shockSpeed = shockSpeed;
        rattle = js::max(rattle, js::pow(js::min(1.0, wheel.shockAcceleration / 80.0), 2.0));

        // A disc rings under a light pedal, within a band of heat
        const double heat = number(in.brakeTempsC[i]);
        const double heatGate = heat > 180.0 && heat < 750.0 ? js::min(0.25 + 0.75 * ramp(heat, 180.0, 250.0),
                                                                       1.0 - 0.75 * ramp(heat, 650.0, 750.0))
                                                             : 0.0;
        const double rolling = ramp(tread, 0.0, 2.4);
        const double window = js::pow((closed ? 2.0 : 0.8) * rolling * (1.0 - ramp(pedal, 0.2, 0.6)), 0.8) *
                              ramp(pedal, 0.05, 0.2);
        const double share = i < 2 ? frontShare : 1.0 - frontShare;
        const double target = pedal * share * window * heatGate;
        wheel.brake = js::min(1.0, js::max(0.0, wheel.brake + (target - wheel.brake) * ease(1.0 / 6.0)));
        const double squeal = 0.6 * rolling * heatGate * wheel.brake *
                              (wheel.brake + (1.0 - wheel.brake) * ramp(pedal, 0.0, 0.05));
        if (squeal >= brake) {
            brake = squeal;
            brakeWheel = i;
        }

        // The stones that a tyre picked up
        const double dirt = js::min(1.0, js::max(0.0, number(in.tyreDirt[i])));
        if (dirt > 0.05 && speed > 1.0) {
            const double peak = js::min(
                0.05, js::max(0.004, ramp(dirt, 0.05, 1.0) * (0.15 + 0.85 * ramp(speed, 1.0, 55.0)) * 0.045));
            const double each = (3.0 + 35.0 * ramp(dirt, 0.05, 1.0)) * (0.2 + 0.8 * ramp(speed, 1.0, 60.0));
            double phase = (fresh ? 0.0 : wheel.stone) + each * dt;
            // Each at its own moment, a frame late
            while (phase >= 1.0) {
                phase -= 1.0;
                const double at = now + dt - phase / each;
                stones_.gain->gain.setAt(static_cast<float>(peak), at);
                stones_.gain->gain.setTarget(0.0f, at + 0.004, 0.008);
            }
            wheel.stone = phase;
        } else {
            wheel.stone = 0.0;
        }
    }

    setTarget(out_->frequency, !in.inside ? 14000.0 : closed ? 3800.0 : 11960.0, now, 0.03);

    setTarget(roar_.filter->frequency, 244.0 + 70.0 * (roarTone / 4.0), now, 0.03);
    setTarget(roar_.gain->gain, 0.25 * roar * (in.inside ? 0.65 : 1.0) * 0.042 * roarShare, now, 0.025);

    // Each corner's its own, so that they are told apart
    setTarget(thumpOsc_->frequency, 52.0 * (1.1 + 0.1 * static_cast<double>(thumpWheel)), now, 0.018);
    setTarget(thumpGain_->gain, thump * 0.055, now, 0.018);
    setTarget(rattle_.gain->gain, rattle * 0.048, now, 0.015);

    const double pedalPitch = 0.015 * ramp(pedal, 0.2, 0.8);
    const double brakeHz =
        js::min(5200.0, js::max(2600.0, 3400.0 + (kBrakePitch[brakeWheel] + pedalPitch) * 1200.0));
    setTarget(brakeOsc_->frequency, brakeHz, now, 0.022);
    setTarget(brakeRing_->frequency, brakeHz * 1.414, now, 0.022);
    setTarget(brakeFilter_->frequency, brakeHz, now, 0.022);
    setTarget(brakeGain_->gain, brake * (in.inside ? 0.8 : 1.0) * 0.026, now, 0.022);
}

} // namespace lcd
