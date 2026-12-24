#include "audio/ui_sound.hpp"

#include "audio/sound_file.hpp"
#include "core/jsmath.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <numbers>
#include <span>
#include <stdexcept>

namespace lcd {

namespace {

constexpr std::array<std::string_view, kUiCues> kCueNames{
    "move", "confirm", "back",  "refuse", "toggleOn", "toggleOff",    "tab",
    "tick", "open",    "close", "notify", "start",    "holdProgress", "holdDone"};
constexpr std::array<std::string_view, kUiSoundSets> kSetNames{"felt", "desk", "marimba"};

/// UI_SOUND_SETS, the recorded ones
struct SetData {
    /// Sent to the room
    float room;
    double warmth;
    /// Semitones along a value
    std::array<double, 5> tick;
    std::array<double, 4> hold;
};
constexpr std::array<SetData, kUiSoundSets> kSets{{
    {0.12f, 0.15, {-3, -1, 0, 2, 4}, {-3, 0, 2, 4}},
    {0.05f, 0.2, {-2, -1, 0, 1, 2}, {-1, 0, 1, 2}},
    {0.1f, 0.15, {-3, -1, 0, 2, 4}, {-3, 0, 2, 4}},
}};
const SetData& dataOf(UiSoundSet set) {
    return kSets[static_cast<std::size_t>(set)];
}

/// How often each may sound, how many at once, and over what time a new one cuts the last one's tail (0: it
/// doesn't)
struct Policy {
    double gapMs;
    std::size_t most;
    double cut = 0.0;
};
constexpr std::array<Policy, kUiCues> kPolicies{{
    {80, 2, 0.03},  // move
    {80, 2},        // confirm
    {80, 2},        // back
    {150, 1},       // refuse
    {60, 2},        // toggleOn
    {60, 2},        // toggleOff
    {70, 2},        // tab
    {35, 3, 0.045}, // tick
    {120, 1},       // open
    {120, 1},       // close
    {250, 2},       // notify
    {250, 1},       // start
    {40, 2, 0.045}, // holdProgress
    {250, 1},       // holdDone
}};
const Policy& policyOf(UiCue cue) {
    return kPolicies[static_cast<std::size_t>(cue)];
}

/// PRIORITY
constexpr std::array<int, kUiCues> kStrengths{10, 50, 70, 85, 60, 60, 55, 30, 80, 78, 0, 90, 35, 52};

constexpr std::size_t kMostVoices = 10;
constexpr double kRepeatDipDb = 0.75;
constexpr double kRepeatDipMostDb = 4.0;
constexpr double kRepeatRunMs = 160.0;
/// A cue starts this far ahead, so that its rise is never cut
constexpr double kLead = 0.008;
/// The files are this much louder than they are meant to be heard
constexpr double kTakeDb = -6.0;
constexpr double kTapCents = 12.0;
constexpr double kPhraseCents = 5.0;
constexpr double kLevelSpreadDb = 1.0;
/// The saturation's curve covers ± this
constexpr double kSaturation = 4.0;

constexpr double kSupersedeMs = 80.0;
constexpr double kHoverDb = -6.0;
constexpr double kHoverGapMs = 100.0;

bool isTap(UiCue cue) {
    switch (cue) {
    case UiCue::Move:
    case UiCue::Tick:
    case UiCue::HoldProgress:
    case UiCue::Refuse:
    case UiCue::ToggleOn:
    case UiCue::ToggleOff:
        return true;
    default:
        return false;
    }
}

double gainOf(double db) {
    return js::pow(10.0, db / 20.0);
}

float warmHz(double warmth) {
    return static_cast<float>(16000.0 * js::pow(3000.0 / 16000.0, std::min(1.0, std::max(0.0, warmth))));
}

double driveFor(double warmth) {
    return 1.0 + 1.5 * std::min(1.0, std::max(0.0, warmth));
}

/// walkNote: the step of a walk that a value 0 to 1 lands on
double along(double value, std::span<const double> walk) {
    const double v = std::isfinite(value) ? std::min(1.0, std::max(0.0, value)) : 0.0;
    return walk[static_cast<std::size_t>(js::round(v * static_cast<double>(walk.size() - 1)))];
}

constexpr std::size_t kCurve = 4097;

/// saturationCurve: tanh over ±kSaturation, so quiet sounds pass as they are
std::vector<float> saturation() {
    std::vector<float> curve(kCurve);
    for (std::size_t i = 0; i < kCurve; i++) {
        const double x =
            ((static_cast<double>(i) / static_cast<double>(kCurve - 1)) * 2.0 - 1.0) * kSaturation;
        curve[i] = static_cast<float>(js::tanh(x) / kSaturation);
    }
    return curve;
}

/// softLimitCurve: straight up to half, then a knee that never passes 0.95
std::vector<float> softLimit() {
    constexpr double knee = 0.5;
    std::vector<float> curve(kCurve);
    for (std::size_t i = 0; i < kCurve; i++) {
        const double x = (static_cast<double>(i) / static_cast<double>(kCurve - 1)) * 2.0 - 1.0;
        const double a = std::abs(x);
        const double y = a <= knee ? a : knee + (0.95 - knee) * js::tanh((a - knee) / (0.95 - knee));
        curve[i] = static_cast<float>(x < 0.0 ? -y : y);
    }
    return curve;
}

/// roomImpulse: a few early reflections, then noise that falls, its highs faster than its lows. The 20 ms
/// that pass before the room answers (the web's delay node) are part of it.
std::array<std::vector<float>, 2> room(double rate) {
    const auto wait = static_cast<std::size_t>(std::lround(0.02 * rate));
    const auto frames = static_cast<std::size_t>(std::ceil(2.2 * rate));
    SoundRandom random(0x900d);
    const double low = 1.0 - js::exp((-2.0 * std::numbers::pi * 1400.0) / rate);
    const double lowFall = js::pow(10.0, -3.0 / (2.1 * rate));
    const double highFall = js::pow(10.0, -3.0 / (0.6 * rate));
    const double rise = js::round(0.006 * rate);
    constexpr std::array<std::array<double, 5>, 2> taps{
        {{0.007, 0.013, 0.021, 0.031, 0.043}, {0.009, 0.016, 0.024, 0.035, 0.047}}};
    std::array<std::vector<float>, 2> sides;
    for (std::size_t s = 0; s < 2; s++) {
        std::vector<float> made(frames);
        double lows = 0.0;
        double lowGain = 2.2;
        double highGain = 0.5;
        for (std::size_t i = 0; i < frames; i++) {
            const double white = random.next() * 2.0 - 1.0;
            lows += low * (white - lows);
            const auto at = static_cast<double>(i);
            made[i] = static_cast<float>((at < rise ? at / rise : 1.0) *
                                         (lows * lowGain + (white - lows) * highGain));
            lowGain *= lowFall;
            highGain *= highFall;
        }
        for (std::size_t k = 0; k < taps[s].size(); k++) {
            const auto i = static_cast<std::size_t>(js::round(taps[s][k] * rate));
            if (i < frames)
                made[i] = static_cast<float>(static_cast<double>(made[i]) +
                                             (k % 2 != 0 ? -1.0 : 1.0) * 0.5 *
                                                 js::pow(0.8, static_cast<double>(k)));
        }
        double energy = 0.0;
        for (const float v : made)
            energy += static_cast<double>(v) * static_cast<double>(v);
        const double scale = 1.0 / std::sqrt(energy > 0.0 ? energy : 1.0);
        sides[s].assign(wait + frames, 0.0f);
        for (std::size_t i = 0; i < frames; i++)
            sides[s][wait + i] = static_cast<float>(static_cast<double>(made[i]) * scale);
    }
    return sides;
}

} // namespace

std::string_view nameOf(UiCue cue) {
    return kCueNames[static_cast<std::size_t>(cue)];
}

std::optional<UiCue> uiCueNamed(std::string_view name) {
    const auto found = std::ranges::find(kCueNames, name);
    if (found == kCueNames.end())
        return std::nullopt;
    return static_cast<UiCue>(found - kCueNames.begin());
}

std::string_view nameOf(UiSoundSet set) {
    return kSetNames[static_cast<std::size_t>(set)];
}

std::optional<UiSoundSet> uiSoundSetNamed(std::string_view name) {
    const auto found = std::ranges::find(kSetNames, name);
    if (found == kSetNames.end())
        return std::nullopt;
    return static_cast<UiSoundSet>(found - kSetNames.begin());
}

UiSoundTakes readUiSounds(const UiSoundFiles& files, double sampleRate) {
    UiSoundTakes all;
    for (std::size_t s = 0; s < kUiSoundSets; s++) {
        const std::string folder = std::string(kSetNames[s]) + "/";
        const std::vector<std::byte> text = files(folder + "manifest.json");
        const auto* from = reinterpret_cast<const char*>(text.data());
        const auto manifest = nlohmann::json::parse(from, from + text.size(), nullptr, false);
        if (!manifest.is_object() || !manifest.contains("cues") || !manifest["cues"].is_object())
            throw std::runtime_error("The menus' sounds: " + folder + "manifest.json is missing or damaged");
        bool any = false;
        for (std::size_t c = 0; c < kUiCues; c++) {
            const auto listed = manifest["cues"].find(std::string(kCueNames[c]));
            if (listed == manifest["cues"].end() || !listed->is_array())
                continue;
            for (const auto& take : *listed) {
                if (!take.is_object() || !take.contains("name") || !take["name"].is_string())
                    continue;
                const std::vector<std::byte> file = files(folder + take["name"].get<std::string>() + ".ogg");
                if (file.empty())
                    continue;
                try {
                    SoundBuffer sound = decodeSound(file, sampleRate);
                    // The voices are stereo
                    if (sound.channels.size() == 1)
                        sound.channels.push_back(sound.channels[0]);
                    all.takes[s][c].push_back(std::make_shared<const SoundBuffer>(std::move(sound)));
                    any = true;
                } catch (const std::runtime_error&) {
                    // Silent on its own, as in the web version
                }
            }
        }
        if (!any)
            throw std::runtime_error("The menus' sounds: none of the files of " + folder + " can be read");
    }
    return all;
}

// The sound

UiSound::UiSound(SoundGraph& graph, SoundNode& out, const UiSoundTakes& takes, UiSoundSet set, double level,
                 std::uint32_t seed)
    : graph_(graph), takes_(takes), set_(set), level_(level), random_(seed) {
    // buildChain: the sounds, a little saturated, and the room's answer to them; then no offset, the set's
    // warmth, and a limiter for when several sound at once
    const SetData& data = dataOf(set);
    const double d = driveFor(data.warmth);
    auto& input = graph.add<GainNode>();
    drive_ = &graph.add<GainNode>(static_cast<float>(d / kSaturation));
    auto& saturated = graph.add<WaveShaperNode>(saturation(), WaveShaperNode::Oversample::Twice);
    makeup_ = &graph.add<GainNode>(static_cast<float>(kSaturation / d));
    auto& sum = graph.add<GainNode>();
    auto& offset = graph.add<BiquadNode>(BiquadNode::Type::Highpass, 25.0f, 0.5f);
    warm_ = &graph.add<BiquadNode>(BiquadNode::Type::Lowpass, warmHz(data.warmth), 0.6f);
    auto& limiter = graph.add<WaveShaperNode>(softLimit(), WaveShaperNode::Oversample::None);
    out_ = &graph.add<GainNode>(static_cast<float>(level));
    input.connect(*drive_);
    drive_->connect(saturated);
    saturated.connect(*makeup_);
    makeup_->connect(sum);
    sum.connect(offset);
    offset.connect(*warm_);
    warm_->connect(limiter);
    limiter.connect(*out_);
    out_->connect(out);
    auto& toRoom = graph.add<GainNode>();
    auto& answer = graph.add<ConvolverNode>(room(graph.sampleRate()));
    auto& dark = graph.add<BiquadNode>(BiquadNode::Type::Lowpass, 5200.0f, 0.5f);
    toRoom.connect(answer);
    answer.connect(dark);
    dark.connect(sum);

    auto quiet = std::make_shared<SoundBuffer>();
    quiet->sampleRate = graph.sampleRate();
    quiet->channels.assign(2, std::vector<float>(1));
    for (std::size_t i = 0; i < kVoices; i++) {
        Voice& v = voices_[i];
        v.source = &graph.add<BufferSourceNode>(quiet);
        v.out = &graph.add<GainNode>();
        v.pan = &graph.add<PanNode>();
        v.send = &graph.add<GainNode>();
        v.source->connect(*v.out);
        v.out->connect(*v.pan);
        v.pan->connect(input);
        v.out->connect(*v.send);
        v.send->connect(toRoom);
        order_[i] = i;
    }
}

void UiSound::apply(UiSoundSet set, double level) {
    if (set == set_ && level == level_)
        return;
    set_ = set;
    level_ = level;
    const double now = graph_.now();
    const SetData& data = dataOf(set);
    const double d = driveFor(data.warmth);
    out_->gain.setTarget(static_cast<float>(level), now, 0.03);
    warm_->frequency.setTarget(warmHz(data.warmth), now, 0.03);
    drive_->gain.setTarget(static_cast<float>(d / kSaturation), now, 0.03);
    makeup_->gain.setTarget(static_cast<float>(kSaturation / d), now, 0.03);
}

void UiSound::tidy() {
    std::size_t kept = 0;
    for (std::size_t i = 0; i < count_; i++)
        if (!voices_[order_[i]].source->finished())
            std::swap(order_[kept++], order_[i]);
    count_ = kept;
}

bool UiSound::play(UiCue cue, const UiPlay& how) {
    return add(cue, graph_.now() + kLead + std::max(0.0, how.delay), how, true);
}

void UiSound::steal(UiCue cue, double within) {
    for (std::size_t i = 0; i < count_; i++) {
        Voice& v = voices_[order_[i]];
        if (v.cue == cue && graph_.now() - v.start < within)
            fade(v, graph_.now(), 0.006);
    }
}

void UiSound::fade(Voice& voice, double at, double tau) {
    const double stop = std::min(voice.end, at + tau * 7.0);
    voice.out->gain.cancelFrom(at);
    voice.out->gain.setTarget(0.0f, at, tau);
    voice.source->stop(stop);
    voice.end = stop;
}

bool UiSound::add(UiCue cue, double at, const UiPlay& how, bool live) {
    const auto& takes = takes_.takes[static_cast<std::size_t>(set_)][static_cast<std::size_t>(cue)];
    if (takes.empty())
        return false;
    const Policy& policy = policyOf(cue);
    Past& past = pastOf(cue);
    // plan: too soon after the last, or in a run of them, each a little quieter
    const double sinceMs = past.last ? std::abs(at - *past.last) * 1000.0 : 0.0;
    if (!how.force && past.last && sinceMs < how.gapMs.value_or(policy.gapMs))
        return false;
    past.run = past.last && sinceMs < kRepeatRunMs ? past.run + 1 : 0;
    past.last = at;
    const double dip = policy.cut > 0.0 ? -std::min(kRepeatDipMostDb, past.run * kRepeatDipDb) : 0.0;
    // duckBefore: a new tap cuts the tails of those before
    if (policy.cut > 0.0)
        for (std::size_t i = 0; i < count_; i++) {
            Voice& v = voices_[order_[i]];
            if (v.cue == cue && v.start < at - 0.005 && v.end > at)
                fade(v, at, policy.cut);
        }
    if (live) {
        // Room for this one: the oldest like it, then the oldest of all
        const auto giveWay = [&](std::size_t most, bool sameOnly) {
            const auto counts = [&](const Voice& v) {
                return v.start <= graph_.now() + kLead && v.end > at && (!sameOnly || v.cue == cue);
            };
            std::size_t now = 0;
            for (std::size_t i = 0; i < count_; i++)
                now += counts(voices_[order_[i]]) ? 1 : 0;
            for (std::size_t i = 0; i < count_ && now >= most; i++)
                if (Voice& v = voices_[order_[i]]; counts(v)) {
                    fade(v, graph_.now(), 0.006);
                    now--;
                }
        };
        giveWay(policy.most, true);
        giveWay(kMostVoices, false);
    }
    if (count_ == kVoices)
        return false;
    // pick: any take but the last one
    std::size_t take = 0;
    if (takes.size() > 1) {
        const bool again = past.take.has_value();
        take = static_cast<std::size_t>(
            std::floor(random_.next() * static_cast<double>(takes.size() - (again ? 1 : 0))));
        if (again && take >= *past.take)
            take++;
        past.take = take;
    }
    // buildSampleVoice
    const auto spread = [&](double amount) { return (random_.next() * 2.0 - 1.0) * amount; };
    const SetData& data = dataOf(set_);
    Voice& v = voices_[order_[count_++]];
    v.out->gain.reset(static_cast<float>(gainOf(kTakeDb + (how.db + dip) + spread(kLevelSpreadDb))));
    v.pan->set(static_cast<float>(std::clamp(how.pan, -1.0, 1.0)));
    v.send->gain.reset(data.room);
    double semitones = 0.0;
    if (how.value && cue == UiCue::Tick)
        semitones = along(*how.value, data.tick);
    else if (how.value && cue == UiCue::HoldProgress)
        semitones = along(*how.value, data.hold);
    const double cents = spread(isTap(cue) ? kTapCents : kPhraseCents);
    const double rate = js::pow(2.0, (semitones + cents / 100.0) / 12.0);
    v.source->renew(takes[take]);
    v.source->playbackRate.set(static_cast<float>(rate));
    v.cue = cue;
    v.start = at;
    v.end = at + takes[take]->seconds() / rate;
    v.source->startAt(at);
    v.source->stop(v.end + 0.005);
    return true;
}

// One cue for one gesture

UiCueGatherer::Result UiCueGatherer::take(double nowMs) {
    Result result;
    const auto strengthOf = [](const Candidate& c) { return kStrengths[static_cast<std::size_t>(c.cue)]; };
    std::optional<std::size_t> best;
    bool notify = false;
    for (std::size_t i = 0; i < gathered_.size(); i++) {
        if (gathered_[i].cue == UiCue::Notify)
            notify = true;
        else if (!best || strengthOf(gathered_[i]) > strengthOf(gathered_[*best]))
            best = i;
    }
    if (best && played_ && played_->cue != gathered_[*best].cue && nowMs - played_->at < kSupersedeMs) {
        if (strengthOf(gathered_[*best]) <= played_->strength)
            best.reset();
        else
            result.steals.push_back({played_->cue, kSupersedeMs / 1000.0});
    }
    if (best) {
        const Candidate& c = gathered_[*best];
        if (c.cue != UiCue::Move)
            result.steals.push_back({UiCue::Move, 0.04});
        result.played = best;
        result.cue = c.cue;
        result.how.value = c.value;
        if (c.hover) {
            result.how.db = kHoverDb;
            result.how.gapMs = kHoverGapMs;
        }
        played_ = Played{c.cue, strengthOf(c), nowMs};
    }
    if (notify)
        result.notify = UiPlay{.delay = best ? 0.09 : 0.0};
    gathered_.clear();
    return result;
}

} // namespace lcd
