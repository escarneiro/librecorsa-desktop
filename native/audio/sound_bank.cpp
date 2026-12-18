#include "audio/sound_bank.hpp"

#include "core/jsmath.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <set>
#include <stdexcept>

// Ported from the web version's src/lib/sim/lc26-audio.ts: LoopVoice, LoopGrid, lerpTable and Lc26SoundBank (its
// constructor, load and update), in the same order of operations, so that each parameter gets the same events

namespace lcd {

namespace {

using Json = nlohmann::json;

constexpr double kPi = std::numbers::pi;
/// Length of the upshift's ignition-cut envelope (s)
constexpr double kUpshiftSeconds = 0.06;

// The web's DEFAULT_POP_TUNING: a bank here has no one-shots, so its pops are silent (their gains left out), but
// they draw on the chance as the web's do
constexpr std::array<double, 2> kGainJitter{0.88, 1.08};
constexpr std::array<double, 2> kPitchRange{0.95, 1.05};
constexpr std::array<double, 2> kDownshiftDelay{0.04, 0.08};
constexpr std::array<double, 2> kCooldown{0.12, 0.18};
constexpr double kLiftCooldown = 0.25;
constexpr int kMaxLiftBurst = 3;
constexpr std::array<double, 2> kLiftBurstGap{0.06, 0.15};
constexpr double kCracklePerSecond = 3.5;
constexpr double kLiftTimerOnDownshift = 0.65;

double sampleRange(const std::array<double, 2>& range, SoundRandom& random) {
    return range[0] + random.next() * std::max(0.0, range[1] - range[0]);
}

/// Collects a manifest's problems, by where they are
class Reader {
public:
    std::vector<std::string> problems;

    void problem(const std::string& where, const std::string& what) { problems.push_back(where + ": " + what); }

    std::optional<double> number(const Json& from, const std::string& key, const std::string& where) {
        if (!from.contains(key))
            return std::nullopt;
        const Json& value = from.at(key);
        if (!value.is_number() || !std::isfinite(value.get<double>())) {
            problem(where + "." + key, "not a number");
            return std::nullopt;
        }
        return value.get<double>();
    }

    SoundTable table(const Json& from, const std::string& key, const std::string& where) {
        SoundTable out;
        if (!from.contains(key))
            return out;
        const Json& value = from.at(key);
        const std::string at = where + "." + key;
        if (!value.is_array()) {
            problem(at, "not a table of [x, y] points");
            return out;
        }
        for (const Json& point : value) {
            if (!point.is_array() || point.size() != 2 || !point[0].is_number() || !point[1].is_number() ||
                !std::isfinite(point[0].get<double>()) || !std::isfinite(point[1].get<double>())) {
                problem(at, "not a table of [x, y] points");
                return {};
            }
            out.push_back({point[0].get<double>(), point[1].get<double>()});
        }
        return out;
    }

    /// Keys it has that aren't among `known`
    void onlyKnown(const Json& from, const std::set<std::string>& known, const std::string& where,
                   const std::string& why) {
        for (const auto& [key, value] : from.items())
            if (!known.contains(key))
                problem(where.empty() ? key : where + "." + key, why);
    }
};

/// A file name the bank's folder holds: nothing that leads out of it
bool plainName(const std::string& name) {
    return !name.empty() && name.find('/') == std::string::npos && name.find('\\') == std::string::npos &&
           name != "." && name != ".." && name.find('\0') == std::string::npos;
}

} // namespace

double lerpTable(const SoundTable& table, double x) {
    if (table.empty())
        return x;
    if (x <= table[0][0])
        return table[0][1];
    for (std::size_t i = 1; i < table.size(); i++) {
        if (x <= table[i][0]) {
            const auto [x0, y0] = table[i - 1];
            const auto [x1, y1] = table[i];
            return y0 + ((y1 - y0) * (x - x0)) / js::max(1e-6, x1 - x0);
        }
    }
    return table.back()[1];
}

SoundBankManifest readBankManifest(std::string_view text) {
    const Json json = Json::parse(text, nullptr, false);
    if (json.is_discarded() || !json.is_object())
        throw std::runtime_error("Sound bank: manifest.json is not a JSON object");
    Reader read;
    SoundBankManifest out;
    const std::string notHere = "not played here yet";
    read.onlyKnown(json,
                   {"source", "sampleRate", "loopSeconds", "engine", "turbo", "transmission", "oneshots",
                    "silentEvents", "shift", "throttleCurve", "throttleGain", "flatEngine", "rpmFloor", "lift",
                    "limiterRetriggerS", "limiterParamEffect"},
                   "", notHere);
    if (const auto rate = read.number(json, "sampleRate", "manifest"))
        out.sampleRate = *rate;
    // Sections a bank here leaves empty
    for (const char* key : {"turbo", "transmission", "oneshots"})
        if (json.contains(key) && !(json.at(key).is_array() && json.at(key).empty()))
            read.problem(key, notHere);

    const std::array<const char*, 2> views{"ext", "int"};
    if (!json.contains("engine") || !json.at("engine").is_object()) {
        read.problem("engine", "missing");
    } else {
        const Json& engine = json.at("engine");
        read.onlyKnown(engine, {"ext", "int"}, "engine", "not a view");
        for (std::size_t v = 0; v < 2; v++) {
            const std::string where = std::string("engine.") + views[v];
            if (!engine.contains(views[v]) || !engine.at(views[v]).is_array() || engine.at(views[v]).empty()) {
                read.problem(where, "no loops");
                continue;
            }
            std::size_t index = 0;
            for (const Json& entry : engine.at(views[v])) {
                const std::string at = where + "[" + std::to_string(index++) + "]";
                if (!entry.is_object()) {
                    read.problem(at, "not an object");
                    continue;
                }
                read.onlyKnown(entry, {"file", "fsbName", "layer", "rpm", "channels", "rms", "gain", "throttle", "rate"},
                               at, notHere);
                SoundBankManifest::Loop loop;
                if (!entry.contains("file") || !entry.at("file").is_string() ||
                    !plainName(entry.at("file").get<std::string>()))
                    read.problem(at + ".file", "not a file name in the bank's folder");
                else
                    loop.file = entry.at("file").get<std::string>();
                const Json layer = entry.value("layer", Json());
                if (layer != "on" && layer != "off")
                    read.problem(at + ".layer", "neither \"on\" nor \"off\"");
                loop.on = layer == "on";
                const auto rpm = read.number(entry, "rpm", at);
                if (!rpm || *rpm <= 0.0)
                    read.problem(at + ".rpm", "missing, or not above 0");
                else
                    loop.rpm = *rpm;
                loop.gain = read.table(entry, "gain", at);
                loop.throttle = read.table(entry, "throttle", at);
                loop.rate = read.table(entry, "rate", at);
                out.engine[v].push_back(std::move(loop));
            }
        }
    }

    if (json.contains("throttleCurve")) {
        const Json& curve = json.at("throttleCurve");
        if (!curve.is_object()) {
            read.problem("throttleCurve", "not an object");
        } else {
            read.onlyKnown(curve, {"ext", "int"}, "throttleCurve", "not a view");
            for (std::size_t v = 0; v < 2; v++)
                out.throttleCurve[v] = read.table(curve, views[v], "throttleCurve");
        }
    }
    if (json.contains("throttleGain")) {
        const Json& gains = json.at("throttleGain");
        if (!gains.is_object()) {
            read.problem("throttleGain", "not an object");
        } else {
            read.onlyKnown(gains, {"ext", "int"}, "throttleGain", "not a view");
            for (std::size_t v = 0; v < 2; v++) {
                if (!gains.contains(views[v]))
                    continue;
                const Json& layers = gains.at(views[v]);
                const std::string where = std::string("throttleGain.") + views[v];
                if (!layers.is_object() || !layers.contains("on") || !layers.contains("off")) {
                    read.problem(where, "wants an \"on\" and an \"off\" table");
                    continue;
                }
                read.onlyKnown(layers, {"on", "off"}, where, "not a layer");
                out.throttleGain[v] = {read.table(layers, "on", where), read.table(layers, "off", where)};
            }
        }
    }
    if (json.contains("flatEngine")) {
        if (!json.at("flatEngine").is_boolean())
            read.problem("flatEngine", "not true or false");
        else
            out.flatEngine = json.at("flatEngine").get<bool>();
    }
    out.rpmFloor = read.number(json, "rpmFloor", "manifest");
    if (json.contains("shift")) {
        const Json& shift = json.at("shift");
        if (!shift.is_object()) {
            read.problem("shift", "not an object");
        } else {
            read.onlyKnown(shift, {"style", "clutchS", "cutS"}, "shift", notHere);
            const Json style = shift.value("style", Json("sequential"));
            if (style != "sequential" && style != "manual")
                read.problem("shift.style", "neither \"sequential\" nor \"manual\"");
            out.manualShift = style == "manual";
            out.clutchSeconds = read.number(shift, "clutchS", "shift");
            out.cutSeconds = read.number(shift, "cutS", "shift");
        }
    }
    if (json.contains("lift")) {
        const Json& lift = json.at("lift");
        if (!lift.is_object()) {
            read.problem("lift", "not an object");
        } else {
            read.onlyKnown(lift, {"popMinRpm", "crackleMinRpm", "downshiftPopChance"}, "lift", notHere);
            out.popMinRpm = read.number(lift, "popMinRpm", "lift");
            out.crackleMinRpm = read.number(lift, "crackleMinRpm", "lift");
            out.downshiftPopChance = read.number(lift, "downshiftPopChance", "lift");
        }
    }
    if (!read.problems.empty()) {
        std::string message = "Sound bank: manifest.json can't be played:";
        for (const std::string& problem : read.problems)
            message += "\n  " + problem;
        throw std::runtime_error(message);
    }
    return out;
}

LoopVoice::LoopVoice(SoundGraph& graph, SoundNode& destination, double keyIn, SoundRandom& random)
    : key(keyIn),
      source_(graph.add<BufferSourceNode>(nullptr)),
      gain_(graph.add<GainNode>()),
      random_(random) {
    gain_.gain.set(0.0f);
    source_.connect(gain_);
    gain_.connect(destination);
}

void LoopVoice::set(double target, double rate, double now, double dt, double tau, double pitchTau,
                    double wakeRate) {
    if (!buffer)
        return;
    if (wakeRate < 0.0)
        wakeRate = rate;
    const bool active = target > 1e-4;
    if (active) {
        silentFor_ = 0.0;
        if (!playing_) {
            source_.renew(buffer);
            source_.loop = true;
            source_.playbackRate.set(static_cast<float>(wakeRate));
            // A random start decorrelates neighbouring loops
            source_.startAt(now, random_.next() * buffer->seconds());
            playing_ = true;
        } else if (!wasActive_) {
            // Waking from silence: the pitch at once, never a glide from stale revs
            source_.playbackRate.cancelFrom(now);
            source_.playbackRate.setAt(static_cast<float>(wakeRate), now);
        }
    } else if (playing_) {
        silentFor_ += dt;
        if (silentFor_ > 0.4) {
            stop();
            return;
        }
    }
    wasActive_ = active;
    if (playing_) {
        source_.playbackRate.setTarget(static_cast<float>(rate), now, pitchTau);
        gain_.gain.setTarget(static_cast<float>(target), now, tau);
    }
}

void LoopVoice::stop() {
    if (playing_) {
        source_.stop(0.0);
        playing_ = false;
    }
    gain_.gain.set(0.0f);
    wasActive_ = false;
}

LoopGrid::LoopGrid(SoundGraph& graph, SoundNode& destination,
                   const std::vector<const SoundBankManifest::Loop*>& loops, SoundRandom& random) {
    std::vector<const SoundBankManifest::Loop*> order = loops;
    std::stable_sort(order.begin(), order.end(), [](const auto* a, const auto* b) { return a->rpm < b->rpm; });
    hasGains_ = !order.empty();
    for (const auto* loop : order) {
        voices_.push_back(std::make_unique<LoopVoice>(graph, destination, loop->rpm, random));
        gains_.push_back(&loop->gain);
        throttles_.push_back(&loop->throttle);
        rates_.push_back(&loop->rate);
        hasGains_ = hasGains_ && !loop->gain.empty();
        hasThrottles_ = hasThrottles_ || !loop->throttle.empty();
        hasRates_ = hasRates_ || !loop->rate.empty();
    }
    hasThrottles_ = hasThrottles_ && hasGains_;
}

LoopVoice* LoopGrid::voiceFor(double key) {
    for (auto& voice : voices_)
        if (voice->key == key)
            return voice.get();
    return nullptr;
}

void LoopGrid::update(double x, double level, bool pitched, double now, double dt, double tau, double pitchTau,
                      double rateScale, double throttle) {
    if (voices_.empty())
        return;
    const bool silent = level <= 1e-4;
    if (glideT_ < 0.0 || silent)
        glideX_ = x;
    else
        glideX_ = glideTarget_ + (glideX_ - glideTarget_) * js::exp(-js::max(0.0, now - glideT_) / glideTau_);
    glideT_ = silent ? -1.0 : now;
    glideTarget_ = x;
    glideTau_ = pitchTau;
    const std::size_t count = voices_.size();
    std::size_t i = 0;
    while (count >= 2 && i < count - 2 && x >= voices_[i + 1]->key)
        i++;
    LoopVoice* lo = voices_[i].get();
    LoopVoice* hi = voices_[std::min(i + 1, count - 1)].get();
    const double rawF = hi == lo ? 0.0 : js::min(1.0, js::max(0.0, (x - lo->key) / (hi->key - lo->key)));
    // Wide-anchor pitched grids blend over the middle 80 % of an interval
    const double f = pitched && count > 1 && count <= 6 ? js::min(1.0, js::max(0.0, (rawF - 0.1) / 0.8)) : rawF;
    for (std::size_t vi = 0; vi < count; vi++) {
        LoopVoice& v = *voices_[vi];
        double w = 0.0;
        if (hasGains_)
            w = lerpTable(*gains_[vi], x);
        else if (&v == lo)
            w = js::cos(f * kPi * 0.5);
        else if (&v == hi)
            w = js::sin(f * kPi * 0.5);
        if (hasThrottles_ && !throttles_[vi]->empty() && throttle >= 0.0)
            w *= lerpTable(*throttles_[vi], throttle);
        const SoundTable* own = hasRates_ && !rates_[vi]->empty() ? rates_[vi] : nullptr;
        const double rate =
            (own ? lerpTable(*own, x) : pitched ? js::min(4.0, js::max(0.25, x / v.key)) : 1.0) * rateScale;
        const double wake =
            (own ? lerpTable(*own, glideX_) : pitched ? js::min(4.0, js::max(0.25, glideX_ / v.key)) : 1.0) *
            rateScale;
        v.set(w * level, rate, now, dt, tau, pitchTau, wake);
    }
}

SoundBank::SoundBank(SoundGraph& graph, SoundNode& destination, const SoundBankManifest& manifest,
                     const std::map<std::string, std::shared_ptr<const SoundBuffer>>& files, SoundRandom& random)
    : graph_(graph),
      manifest_(manifest),
      random_(random),
      bus_(graph.add<GainNode>()),
      engineFilter_(graph.add<BiquadNode>(BiquadNode::Type::Lowpass)),
      engineShelf_(graph.add<BiquadNode>(BiquadNode::Type::Highshelf)) {
    bus_.gain.set(1.0f);
    bus_.connect(destination);
    // The exhaust's low-pass and a high shelf for presence, opening up with the revs and the load
    engineFilter_.frequency.set(9000.0f);
    engineFilter_.q.set(0.65f);
    engineShelf_.frequency.set(1650.0f);
    engineShelf_.gain.set(0.0f);
    engineFilter_.connect(engineShelf_);
    engineShelf_.connect(bus_);
    for (std::size_t v = 0; v < 2; v++) {
        viewBus_[v] = &graph.add<GainNode>();
        viewBus_[v]->connect(engineFilter_);
    }
    viewBus_[kInside]->gain.set(0.0f);

    // The loops play from 0.75 of the lowest anchor's revs to 1.35 of the highest's
    double lowest = HUGE_VAL;
    double highest = -HUGE_VAL;
    for (const auto& view : manifest_.engine)
        for (const auto& loop : view) {
            lowest = js::min(lowest, loop.rpm);
            highest = js::max(highest, loop.rpm);
        }
    rpmLow_ = manifest_.rpmFloor ? *manifest_.rpmFloor : lowest * 0.75;
    rpmHigh_ = highest * 1.35;
    for (std::size_t v = 0; v < 2; v++) {
        std::vector<const SoundBankManifest::Loop*> on;
        std::vector<const SoundBankManifest::Loop*> off;
        for (const auto& loop : manifest_.engine[v])
            (loop.on ? on : off).push_back(&loop);
        on_[v] = std::make_unique<LoopGrid>(graph, *viewBus_[v], on, random);
        off_[v] = std::make_unique<LoopGrid>(graph, *viewBus_[v], off, random);
        for (const auto& loop : manifest_.engine[v]) {
            const auto file = files.find(loop.file);
            if (file == files.end() || !file->second)
                throw std::runtime_error("Sound bank: " + loop.file + " is missing");
            if (LoopVoice* voice = (loop.on ? on_[v] : off_[v])->voiceFor(loop.rpm))
                voice->buffer = file->second;
        }
    }
}

void SoundBank::exhaustPop(double when) {
    // The gain and pitch it would play at: no bank here has the one-shots, but the chance is drawn on as the web's is
    (void)when;
    (void)sampleRange(kGainJitter, random_);
    (void)sampleRange(kPitchRange, random_);
}

void SoundBank::update(const BankInputs& in, double dt) {
    const double now = graph_.now();
    const double tau = 0.03;
    const SoundBankManifest& m = manifest_;

    // Crossing over between the outside and the cockpit
    const double targetView = in.inside ? 1.0 : 0.0;
    viewMix_ += (targetView - viewMix_) * js::min(1.0, dt / 0.12);
    viewBus_[kOutside]->gain.setTarget(static_cast<float>(js::cos(viewMix_ * kPi * 0.5)), now, 0.02);
    viewBus_[kInside]->gain.setTarget(static_cast<float>(js::sin(viewMix_ * kPi * 0.5)), now, 0.02);

    // The pedal smoothed: a fast attack, a slower release
    const double thr = js::min(1.0, js::max(0.0, in.throttle));
    const double k = thr > smoothThrottle_ ? 18.0 : 10.0;
    smoothThrottle_ += (thr - smoothThrottle_) * js::min(1.0, dt * k);

    // The first frame, or the first after a gap: the gear and pedal as they are
    const double foot = js::min(1.0, js::max(0.0, in.pedal));
    if (!primed_) {
        primed_ = true;
        prevGear_ = in.gear;
        prevThrottle_ = foot;
    }

    // A change between forward gears: an up-shift's cut (a manual's clutch), a down-shift's blip
    const bool manual = m.manualShift;
    if (in.gear != prevGear_) {
        if (prevGear_ > 0 && in.gear > 0) {
            if (in.gear > prevGear_) {
                upshiftLength_ = manual ? m.clutchSeconds.value_or(0.25) : m.cutSeconds.value_or(kUpshiftSeconds);
                upshiftTimer_ = upshiftLength_;
                downshiftTimer_ = 0.0;
            } else {
                downshiftTimer_ = 0.085;
                upshiftTimer_ = 0.0;
                const double blipPop = m.downshiftPopChance.value_or(0.5);
                if (blipPop > 0.0 && in.throttle < 0.2 && in.rpm > m.popMinRpm.value_or(8200.0)) {
                    liftTimer_ = js::max(liftTimer_, kLiftTimerOnDownshift);
                    if (popCooldown_ == 0.0 && random_.next() < blipPop) {
                        exhaustPop(sampleRange(kDownshiftDelay, random_));
                        popCooldown_ = sampleRange(kCooldown, random_);
                    }
                }
            }
        }
        prevGear_ = in.gear;
    }
    upshiftTimer_ = js::max(0.0, upshiftTimer_ - dt);
    downshiftTimer_ = js::max(0.0, downshiftTimer_ - dt);

    // The revs heard: snapping down through a sequential up-shift, else smoothed over ~25 ms
    const double rpmTop = js::max(rpmHigh_, in.limiterRpm * 1.05);
    const double targetRpm = js::min(rpmTop, js::max(rpmLow_, in.rpm));
    const bool shifting = upshiftTimer_ > 0.0 || downshiftTimer_ > 0.0;
    if (audioRpm_ == 0.0) {
        audioRpm_ = targetRpm;
    } else if (shifting && !manual) {
        const double span = js::max(4000.0, rpmTop - rpmLow_);
        const double maxSlew = span * 12.0 * dt;
        const double diff = targetRpm - audioRpm_;
        audioRpm_ += js::sign(diff) * js::min(std::abs(diff), maxSlew);
    } else {
        audioRpm_ += (targetRpm - audioRpm_) * js::min(1.0, dt / 0.025);
    }
    const double rpm = audioRpm_;
    const double pitchTau = shifting ? 0.006 : 0.02;

    double shiftOnScale = 1.0;
    double shiftOffScale = 1.0;
    double clutchLoad = 1.0;
    if (upshiftTimer_ > 0.0 && manual) {
        // Foot off and clutch in, then the throttle back over the last third as the clutch bites
        const double p = 1.0 - upshiftTimer_ / upshiftLength_;
        clutchLoad = p < 0.65 ? 0.0 : (p - 0.65) / 0.35;
    } else if (upshiftTimer_ > 0.0) {
        // The ignition cut: a short dip, then onto the next gear with a slight punch
        const double p = 1.0 - upshiftTimer_ / upshiftLength_;
        if (p < 0.4) {
            shiftOnScale = 0.55;
            shiftOffScale = 0.75;
        } else {
            const double reg = (p - 0.4) / 0.6;
            shiftOnScale = 0.55 + 0.5 * js::sin(reg * kPi * 0.5);
            shiftOffScale = 0.75 + 0.25 * reg;
        }
    }
    const double blipThrottle =
        downshiftTimer_ > 0.0 ? js::sin((1.0 - downshiftTimer_ / 0.085) * kPi) * 0.78 : 0.0;
    const double effThrottle = js::max(smoothThrottle_, blipThrottle) * clutchLoad;

    // The exhaust's filter opens with the revs and the load
    const double rpmNorm = js::min(1.0, js::max(0.0, (rpm - rpmLow_) / js::max(1000.0, rpmTop - rpmLow_)));
    const double cutoffHz = m.flatEngine ? graph_.sampleRate() / 2.0 : 3200.0 + rpmNorm * 6800.0 + effThrottle * 3800.0;
    const double shelfDb = m.flatEngine ? 0.0 : -1.5 + rpmNorm * 5.0 * (0.4 + 0.6 * effThrottle);
    engineFilter_.frequency.setTarget(static_cast<float>(cutoffHz), now, 0.018);
    engineShelf_.gain.setTarget(static_cast<float>(shelfDb), now, 0.018);

    const double engineAlive = in.stalled ? 0.0 : 1.0;
    const double engineTau = shifting ? 0.012 : tau;
    for (std::size_t view = 0; view < 2; view++) {
        const double onness = lerpTable(m.throttleCurve[view], effThrottle);
        const auto& gains = m.throttleGain[view];
        const double wOn = (gains ? lerpTable(gains->on, effThrottle) : js::sin(onness * kPi * 0.5)) * shiftOnScale *
                           engineAlive;
        const double wOff = (gains ? lerpTable(gains->off, effThrottle) : js::cos(onness * kPi * 0.5)) *
                            shiftOffScale * engineAlive;
        const double viewLevel = view == kInside ? viewMix_ : 1.0 - viewMix_;
        const bool active = viewLevel > 0.002 && engineAlive > 0.0;
        on_[view]->update(rpm, active ? wOn : 0.0, true, now, dt, engineTau, pitchTau, 1.0, effThrottle);
        off_[view]->update(rpm, active ? wOff : 0.0, true, now, dt, engineTau, pitchTau, 1.0, effThrottle);
    }

    // A lift: pops in a burst above the bank's revs for them, then crackle on the overrun (silent here, see
    // exhaustPop)
    popCooldown_ = js::max(0.0, popCooldown_ - dt);
    const bool lifted = prevThrottle_ > 0.55 && foot < 0.15;
    if (lifted) {
        liftTimer_ = 0.9;
        if (rpm > m.popMinRpm.value_or(8500.0) && popCooldown_ == 0.0) {
            if (!in.inside)
                (void)random_.next();
            const int count = 1 + static_cast<int>(std::floor(random_.next() * kMaxLiftBurst));
            double delay = 0.0;
            for (int i = 0; i < count; i++) {
                exhaustPop(delay);
                delay += sampleRange(kLiftBurstGap, random_);
            }
            popCooldown_ = kLiftCooldown;
        }
    }
    liftTimer_ = js::max(0.0, liftTimer_ - dt);
    if (liftTimer_ > 0.0 && foot < 0.1 && rpm > m.crackleMinRpm.value_or(9000.0) && popCooldown_ == 0.0 &&
        random_.next() < dt * kCracklePerSecond) {
        exhaustPop(0.0);
        popCooldown_ = sampleRange(kCooldown, random_);
    }
    prevThrottle_ = foot;
}

void SoundBank::resync() {
    primed_ = false;
    upshiftTimer_ = 0.0;
    downshiftTimer_ = 0.0;
    liftTimer_ = 0.0;
}

} // namespace lcd
