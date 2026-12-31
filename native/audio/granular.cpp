#include "audio/granular.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>
#include <utility>

namespace lcd {

namespace {

/// Points of a cycle at which two are compared
constexpr int kComparePoints = 48;

/// Each cycle's revs by its length, then a running median of 7 and a mean of 5
std::vector<double> revsOf(const std::vector<double>& grains, double rate) {
    const auto count = static_cast<std::ptrdiff_t>(grains.size()) - 1;
    const auto at = [](std::vector<double>& of, std::ptrdiff_t i) -> double& {
        return of[static_cast<std::size_t>(i)];
    };
    std::vector<double> revs(grains.size() - 1);
    for (std::size_t c = 0; c + 1 < grains.size(); c++)
        revs[c] = (120.0 * rate) / js::max(1.0, grains[c + 1] - grains[c]);
    std::vector<double> middle(revs.size());
    std::vector<double> out(revs.size());
    std::vector<double> near;
    for (std::ptrdiff_t c = 0; c < count; c++) {
        near.assign(revs.begin() + std::max<std::ptrdiff_t>(0, c - 3),
                    revs.begin() + std::min(count - 1, c + 3) + 1);
        std::ranges::sort(near);
        at(middle, c) = near[near.size() / 2];
    }
    for (std::ptrdiff_t c = 0; c < count; c++) {
        double sum = 0.0;
        int of = 0;
        for (std::ptrdiff_t k = std::max<std::ptrdiff_t>(0, c - 2); k <= std::min(count - 1, c + 2); k++) {
            sum += at(middle, k);
            of++;
        }
        at(out, c) = sum / of;
    }
    return out;
}

} // namespace

SweepPlayer::SweepPlayer(std::shared_ptr<const SoundBuffer> sweep, std::vector<double> grains, double rate,
                         const GranularOptions& options, std::uint32_t seed)
    : sweep_(std::move(sweep)),
      grains_(std::move(grains)),
      count_(static_cast<std::ptrdiff_t>(grains_.size()) - 1),
      rate_(rate),
      options_(options),
      seed_(seed != 0 ? seed : 1),
      revs_(revsOf(grains_, sweep_->sampleRate)),
      order_(revs_.size()),
      sorted_(revs_.size()) {
    std::iota(order_.begin(), order_.end(), std::ptrdiff_t{0});
    const auto revsAt = [this](std::ptrdiff_t c) { return revs_[static_cast<std::size_t>(c)]; };
    std::ranges::stable_sort(order_, {}, revsAt);
    std::ranges::transform(order_, sorted_.begin(), revsAt);
}

double SweepPlayer::random() {
    seed_ ^= seed_ << 13;
    seed_ ^= seed_ >> 17;
    seed_ ^= seed_ << 5;
    return static_cast<double>(seed_) / 4294967296.0;
}

std::ptrdiff_t SweepPlayer::lower(double x) const {
    return std::ranges::lower_bound(sorted_, x) - sorted_.begin();
}

/// A cycle recorded near these revs, other than `other`: any within the window, else of the six nearest
std::ptrdiff_t SweepPlayer::pick(double rpm, std::ptrdiff_t other) {
    std::ptrdiff_t low = lower(rpm * (1.0 - options_.window));
    std::ptrdiff_t high = lower(rpm * (1.0 + options_.window));
    if (high - low < 4) {
        low = std::max<std::ptrdiff_t>(0, std::min(count_ - 6, lower(rpm) - 3));
        high = std::min(count_, low + 6);
    }
    const std::ptrdiff_t k =
        low + static_cast<std::ptrdiff_t>(std::floor(random() * static_cast<double>(high - low)));
    const std::ptrdiff_t cycle = order_[static_cast<std::size_t>(k)];
    if (cycle != other || high - low < 2)
        return cycle;
    return order_[static_cast<std::size_t>(k + 1 < high ? k + 1 : low)];
}

double SweepPlayer::read(std::ptrdiff_t cycle, double phase) const {
    const std::vector<float>& sound = sweep_->channels[0];
    const auto last = static_cast<std::ptrdiff_t>(sound.size()) - 1;
    const auto c = static_cast<std::size_t>(cycle);
    const double place = grains_[c] + phase * (grains_[c + 1] - grains_[c]);
    const std::ptrdiff_t i =
        std::min(last, std::max<std::ptrdiff_t>(0, static_cast<std::ptrdiff_t>(std::floor(place))));
    const auto at = [&](std::ptrdiff_t k) {
        return static_cast<double>(sound[static_cast<std::size_t>(std::clamp<std::ptrdiff_t>(k, 0, last))]);
    };
    const double t = place - static_cast<double>(i);
    const double y0 = at(i - 1);
    const double y1 = at(i);
    const double y2 = at(i + 1);
    const double y3 = at(i + 2);
    // Catmull-Rom
    return y1 + 0.5 * t *
                    (y2 - y0 +
                     t * (2.0 * y0 - 5.0 * y1 + 4.0 * y2 - y3 + t * (3.0 * (y1 - y2) + y3 - y0)));
}

double SweepPlayer::alike(std::ptrdiff_t one, std::ptrdiff_t other) const {
    double both = 0.0;
    double first = 0.0;
    double second = 0.0;
    for (int k = 0; k < kComparePoints; k++) {
        const double phase = (k + 0.5) / kComparePoints;
        const double x = read(one, phase);
        const double y = read(other, phase);
        both += x * y;
        first += x * x;
        second += y * y;
    }
    return js::max(0.0, js::min(1.0, both / (std::sqrt(first * second) + 1e-12)));
}

void SweepPlayer::next(double rpm) {
    if (to_ >= 0)
        from_ = std::exchange(to_, -1);
    const std::ptrdiff_t following = from_ + 1;
    if (following < count_ &&
        std::abs(revs_[static_cast<std::size_t>(following)] / rpm - 1.0) <= options_.trigger) {
        from_ = following;
        return;
    }
    const std::ptrdiff_t across = pick(rpm, following);
    // The one that fades plays on into its own next cycle, or its last again, so it never jumps
    if (following < count_)
        from_ = following;
    if (across != from_) {
        to_ = across;
        likeness_ = alike(from_, across);
    }
}

void SweepPlayer::turn(double rpm) {
    phase_ += rpm / (120.0 * rate_);
    if (phase_ >= 1.0) {
        phase_ -= 1.0;
        next(rpm);
    }
}

void SweepPlayer::advance(double rpm) {
    if (from_ < 0)
        from_ = pick(rpm, -1);
    turn(rpm);
}

double SweepPlayer::sample(double rpm) {
    if (from_ < 0)
        from_ = pick(rpm, -1);
    double y = read(from_, phase_);
    if (to_ >= 0) {
        // Gains of equal power, over what two sounds this alike add up to
        const double q = 0.5 * std::numbers::pi * phase_;
        const double out = js::cos(q);
        const double in = js::sin(q);
        y = (y * out + read(to_, phase_) * in) / std::sqrt(1.0 + 2.0 * likeness_ * in * out);
    }
    turn(rpm);
    return y;
}

/// Hands on the cockpit's sound of its engine
class GranularNode::Inside : public SoundNode {
public:
    Inside(SoundGraph& graph, const GranularNode& engine) : SoundNode(graph), engine_(engine) {}

private:
    void process() override { out_ = engine_.inside_; }
    bool silenceCarriesOn() const override { return false; }

    const GranularNode& engine_;
};

GranularNode::GranularNode(SoundGraph& graph, std::vector<Track> tracks, const GranularOptions& options,
                           SoundNode& outside, SoundNode& inside)
    : SoundNode(graph),
      lockstep_(options.lockstep),
      rpm_(clock(), 6000.0f, Param::Rate::Audio, 100.0f, 30'000.0f),
      on_{Param(clock(), 0.0f, Param::Rate::Audio, 0.0f, 8.0f),
          Param(clock(), 0.0f, Param::Rate::Audio, 0.0f, 8.0f)},
      off_{Param(clock(), 0.0f, Param::Rate::Audio, 0.0f, 8.0f),
           Param(clock(), 0.0f, Param::Rate::Audio, 0.0f, 8.0f)} {
    std::uint32_t seed = 0;
    for (Track& track : tracks) {
        seed += 2654435761u;
        tracks_.push_back({SweepPlayer(std::move(track.sweep), std::move(track.grains), graph.sampleRate(),
                                       options, 0x9e3779b9u ^ seed),
                           track.on, track.levels});
    }
    connect(outside);
    // After this node, as it reads its work
    auto& cockpit = graph.add<Inside>(*this);
    connect(cockpit);
    cockpit.connect(inside);
}

void GranularNode::set(double rpm, const Weights& weights, double now, double pitchTau, double tau) {
    rpm_.setTarget(static_cast<float>(rpm), now, pitchTau);
    for (std::size_t view = 0; view < 2; view++) {
        on_[view].setTarget(static_cast<float>(weights.on[view]), now, tau);
        off_[view].setTarget(static_cast<float>(weights.off[view]), now, tau);
    }
}

void GranularNode::compute(Param& param, Values& into) {
    if (!param.changing()) {
        into.each[0] = param.finalValue();
        into.one = true;
        return;
    }
    param.compute(into.each);
    // Chromium's worklets get one value where all are the same
    into.one = std::ranges::all_of(into.each, [&](float value) { return value == into.each[0]; });
}

void GranularNode::process() {
    compute(rpm_, revs_);
    for (std::size_t view = 0; view < 2; view++) {
        compute(on_[view], onValues_[view]);
        compute(off_[view], offValues_[view]);
    }
    for (Bus* bus : {&out_, &inside_}) {
        bus->channels = 1;
        bus->silent = false;
        bus->data[0].fill(0.0f);
    }
    std::array<float, kQuantum>& outside = out_.data[0];
    std::array<float, kQuantum>& cockpit = inside_.data[0];
    for (Playing& track : tracks_) {
        const std::array<Values, 2>& weights = track.on ? onValues_ : offValues_;
        // Unheard through the whole quantum: it waits, or in lockstep turns on with the others
        if (weights[0].one && weights[1].one && weights[0].at(0) * track.levels[0] < 1e-6 &&
            weights[1].at(0) * track.levels[1] < 1e-6) {
            if (lockstep_)
                for (std::size_t k = 0; k < outside.size(); k++)
                    track.player.advance(revs_.at(k));
            continue;
        }
        for (std::size_t k = 0; k < outside.size(); k++) {
            const double y = track.player.sample(revs_.at(k));
            outside[k] = static_cast<float>(static_cast<double>(outside[k]) +
                                            y * track.levels[0] * weights[0].at(k));
            cockpit[k] = static_cast<float>(static_cast<double>(cockpit[k]) +
                                            y * track.levels[1] * weights[1].at(k));
        }
    }
}

} // namespace lcd
