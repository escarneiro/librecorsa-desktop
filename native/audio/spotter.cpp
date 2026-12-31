#include "audio/spotter.hpp"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace lcd {

namespace {

// A car this close along and across (m) is alongside, and until it is this far off
constexpr double kNearAlong = 5.4;
constexpr double kAwayAlong = 6.2;
constexpr double kNearAcross = 3.6;
constexpr double kAwayAcross = 4.3;
/// Between two calls; "clear" doesn't wait (s)
constexpr double kBetween = 1.6;
/// Alongside so long, it says "still there" once (s)
constexpr double kStillThere = 2.8;
/// The grid, a crawl, a spin (m/s)
constexpr double kLeastSpeed = 5.0;
/// (s)
constexpr double kAway = 0.5;

constexpr double kClickSeconds = 0.032;

} // namespace

Spotter::Said Spotter::update(double now, const Vector3& position, const Quaternion& orientation,
                              double forwards, std::span<const Vector3> others) {
    Said out;
    if (now - updatedAt_ > kAway) {
        reset();
        out.cut = true;
    }
    updatedAt_ = now;
    if (std::abs(forwards) < kLeastSpeed) {
        sides_ = Sides::Clear;
        return out;
    }
    const Quaternion back = inverted(orientation);
    const bool clear = sides_ == Sides::Clear;
    bool left = false;
    bool right = false;
    for (const Vector3& other : others) {
        // + ahead and to the left
        const Vector3 there = rotated(other - position, back);
        if (std::abs(there.z) <= (clear ? kNearAlong : kAwayAlong) &&
            std::abs(there.x) <= (clear ? kNearAcross : kAwayAcross))
            (there.x >= 0.0 ? left : right) = true;
    }
    const Sides next = left && right ? Sides::Both : left ? Sides::Left : right ? Sides::Right : Sides::Clear;
    if (next != sides_) {
        if (now - calledAt_ < kBetween && next != Sides::Clear)
            return out;
        const Sides before = std::exchange(sides_, next);
        calledAt_ = now;
        saidStillThere_ = false;
        alongsideSince_ = now;
        out.call = next == Sides::Both      ? SpotterCall::ThreeWide
                   : next == Sides::Left    ? SpotterCall::CarLeft
                   : next == Sides::Right   ? SpotterCall::CarRight
                   : before == Sides::Left  ? SpotterCall::ClearLeft
                   : before == Sides::Right ? SpotterCall::ClearRight
                                            : SpotterCall::Clear;
    } else if (next != Sides::Clear && !saidStillThere_ && now - alongsideSince_ >= kStillThere) {
        saidStillThere_ = true;
        calledAt_ = now;
        out.call = SpotterCall::StillThere;
    }
    return out;
}

void Spotter::reset() {
    sides_ = Sides::Clear;
    saidStillThere_ = false;
}

SpotterVoice::SpotterVoice(SoundGraph& graph, SoundNode& destination, const SpotterClips& clips,
                           std::uint32_t seed)
    : graph_(graph), clips_(clips), random_(seed), click_(std::make_shared<SoundBuffer>()) {
    click_->sampleRate = graph.sampleRate();
    click_->channels.assign(
        1, std::vector<float>(static_cast<std::size_t>(std::floor(graph.sampleRate() * kClickSeconds))));

    auto& low = graph.add<BiquadNode>(BiquadNode::Type::Highpass, 360.0f, 0.8f);
    auto& high = graph.add<BiquadNode>(BiquadNode::Type::Lowpass, 3100.0f, 0.9f);
    auto& presence = graph.add<BiquadNode>(BiquadNode::Type::Peaking, 1450.0f, 1.2f, 4.5f);
    auto& out = graph.add<GainNode>(1.0f);
    low.connect(high);
    high.connect(presence);
    presence.connect(out);
    out.connect(destination);

    clip_ = &graph.add<BufferSourceNode>(clips_[0][0]);
    throughRadio_ = &graph.add<GainNode>(0.0f);
    straight_ = &graph.add<GainNode>(0.0f);
    clip_->connect(*throughRadio_);
    clip_->connect(*straight_);
    throughRadio_->connect(low);
    straight_->connect(out);
    squelch_ = &graph.add<BufferSourceNode>(click_);
    squelchLevel_ = &graph.add<GainNode>(0.0f);
    squelch_->connect(*squelchLevel_);
    squelchLevel_->connect(out);
}

void SpotterVoice::take(const SpotterOrder& order) noexcept {
    const auto volume = static_cast<float>(std::clamp(order.volume, 0.0, 1.0));
    // Turned down to nothing it is not said, nor is the one before it cut
    if (order.call && volume <= 0.0f)
        return;
    clip_->renew(order.call ? clips_[order.voice][static_cast<std::size_t>(*order.call)] : clips_[0][0]);
    squelch_->renew(click_);
    if (!order.call)
        return;
    const double at = graph_.now() + std::max(0.0, order.delay);
    throughRadio_->gain.reset(order.radio ? volume : 0.0f);
    straight_->gain.reset(order.radio ? 0.0f : volume);
    if (order.radio) {
        // Fading noise
        std::vector<float>& noise = click_->channels[0];
        for (std::size_t i = 0; i < noise.size(); i++)
            noise[i] =
                static_cast<float>((random_.next() * 2.0 - 1.0) *
                                   (1.0 - static_cast<double>(i) / static_cast<double>(noise.size())) * 0.25);
        squelchLevel_->gain.reset(static_cast<float>(static_cast<double>(volume) * 0.35));
        squelch_->startAt(at);
    }
    clip_->startAt(at);
}

} // namespace lcd
