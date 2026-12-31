#include "audio/panner.hpp"

#include "core/jsmath.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

// Ported from Chromium 157.0.8103.38's panner_handler.cc (Copyright 2022 The Chromium Authors),
// equal_power_panner.cc, hrtf_panner.cc, fft_convolver.cc, delay.cc and distance_effect.cc (Copyright (C)
// 2010 Google Inc.), all BSD-style: the notices are in LICENSE.chromium. The names in comments are
// Chromium's.

namespace lcd {

namespace {

constexpr double kDegrees = 180.0 / std::numbers::pi;
constexpr auto kFrames = static_cast<std::size_t>(kQuantum);
/// The longest an ear's sound is held back (kMaxDelayTimeSeconds)
constexpr double kMostLag = 0.002;
/// Frames over which one direction fades into the next
constexpr float kFadeFrames = 2048.0f;

} // namespace

PannerNode::PannerNode(SoundGraph& graph, double full)
    : SoundNode(graph), x(graph.clock(), 0.0f), y(graph.clock(), 0.0f), z(graph.clock(), 0.0f), full_(full) {
    if (graph.sampleRate() == kHeadSampleRate)
        head_ = headResponses();
    out_.channels = 2;
}

void PannerNode::setModel(Model model) {
    if (model == model_)
        return;
    if (model == Model::Head && !head_)
        throw std::logic_error("A head's hearing is only known at 48 kHz");
    model_ = model;
    for (Pair& pair : pairs_) {
        pair.left.reset();
        pair.right.reset();
        pair.azimuth = -1;
        pair.elevation = 0.0;
    }
    second_ = false;
    fade_ = 0.0f;
    fadeStep_ = 0.0f;
    leftLag_.reset();
    rightLag_.reset();
}

double PannerNode::latency() const {
    return model_ == Model::Head ? static_cast<double>(kFold / 2) / kHeadSampleRate : 0.0;
}

double PannerNode::tail() const {
    return model_ == Model::Head ? kMostLag + static_cast<double>(kFold / 2) / kHeadSampleRate : 0.0;
}

bool PannerNode::moving() const {
    return x.changing() || y.changing() || z.changing();
}

PannerNode::Direction PannerNode::directionOf(float px, float py, float pz) {
    // CalculateAzimuthElevation, for a listener at the origin facing -Z
    const auto squared = [](float a, float b, float c) {
        return static_cast<double>(a) * static_cast<double>(a) +
               static_cast<double>(b) * static_cast<double>(b) +
               static_cast<double>(c) * static_cast<double>(c);
    };
    constexpr double kLeast = 1e-8 * 1e-8;
    const double length = squared(px, py, pz);
    if (length < kLeast)
        return {};
    const auto by = static_cast<float>(std::sqrt(length));
    px /= by;
    py /= by;
    pz /= by;
    // On the ground
    float right = px;
    float back = pz;
    if (const double flat = squared(right, 0.0f, back); flat >= kLeast) {
        const auto flatBy = static_cast<float>(std::sqrt(flat));
        right /= flatBy;
        back /= flatBy;
    }
    double azimuth = js::acos(static_cast<double>(std::clamp(right, -1.0f, 1.0f))) * kDegrees;
    if (back > 0.0f)
        azimuth = 360.0 - azimuth;
    azimuth = azimuth <= 270.0 ? 90.0 - azimuth : 450.0 - azimuth;
    const auto unit = static_cast<float>(std::sqrt(squared(px, py, pz)));
    const double elevation =
        90.0 - js::acos(static_cast<double>(std::clamp(py / unit, -1.0f, 1.0f))) * kDegrees;
    return {azimuth, elevation};
}

float PannerNode::loudnessAt(float px, float py, float pz) const {
    // DistanceEffect::InverseGain
    if (full_ == 0.0)
        return 0.0f;
    const double squared = static_cast<double>(px) * static_cast<double>(px) +
                           static_cast<double>(py) * static_cast<double>(py) +
                           static_cast<double>(pz) * static_cast<double>(pz);
    const double distance = std::max(static_cast<double>(static_cast<float>(std::sqrt(squared))), full_);
    return static_cast<float>(full_ / (full_ + (distance - full_)));
}

void PannerNode::process() {
    out_.channels = 2;
    if (moving()) {
        // ProcessSampleAccurateValues
        x.compute(xs_);
        y.compute(ys_);
        z.compute(zs_);
        if (model_ == Model::Head) {
            // A head hears the direction of the first frame only
            panByHead(directionOf(xs_[0], ys_[0], zs_[0]));
        } else {
            for (std::size_t i = 0; i < kFrames; i++)
                panByLoudness(i, 1, directionOf(xs_[i], ys_[i], zs_[i]).azimuth);
        }
        for (std::size_t i = 0; i < kFrames; i++) {
            loudness_ = loudnessAt(xs_[i], ys_[i], zs_[i]);
            out_.data[0][i] *= loudness_;
            out_.data[1][i] *= loudness_;
        }
        direction_ = directionOf(xs_.back(), ys_.back(), zs_.back());
        return;
    }
    if (const std::array<float, 3> place{x.finalValue(), y.finalValue(), z.finalValue()};
        !placed_ || place != last_) {
        placed_ = true;
        last_ = place;
        direction_ = directionOf(place[0], place[1], place[2]);
        loudness_ = loudnessAt(place[0], place[1], place[2]);
    }
    if (model_ == Model::Head)
        panByHead(direction_);
    else
        panByLoudness(0, kFrames, direction_.azimuth);
    for (auto& side : out_.data)
        for (float& v : side)
            v *= loudness_;
}

void PannerNode::processParamsOnly() {
    x.compute(xs_);
    y.compute(ys_);
    z.compute(zs_);
}

void PannerNode::panByLoudness(std::size_t from, std::size_t count, double azimuth) {
    // UpdateDesiredGain: behind sounds as ahead
    azimuth = std::clamp(azimuth, -180.0, 180.0);
    if (azimuth < -90.0)
        azimuth = -180.0 - azimuth;
    else if (azimuth > 90.0)
        azimuth = 180.0 - azimuth;
    const bool stereo = in_.channels > 1;
    if (azimuth != sideAzimuth_ || in_.channels != sideChannels_) {
        sideAzimuth_ = azimuth;
        sideChannels_ = in_.channels;
        const double turn = !stereo          ? (azimuth + 90.0) / 180.0
                            : azimuth <= 0.0 ? (azimuth + 90.0) / 90.0
                                             : azimuth / 90.0;
        leftShare_ = js::cos(std::numbers::pi / 2.0 * turn);
        rightShare_ = js::sin(std::numbers::pi / 2.0 * turn);
    }
    const auto& left = in_.data[0];
    const auto& right = in_.data[stereo ? 1 : 0];
    for (std::size_t i = from; i < from + count; i++) {
        const auto l = static_cast<double>(left[i]);
        const auto r = static_cast<double>(right[i]);
        double toLeft = l * leftShare_;
        double toRight = l * rightShare_;
        if (stereo && azimuth <= 0.0) {
            toLeft = l + r * leftShare_;
            toRight = r * rightShare_;
        } else if (stereo) {
            toRight = r + l * rightShare_;
        }
        out_.data[0][i] = static_cast<float>(toLeft);
        out_.data[1][i] = static_cast<float>(toRight);
    }
}

void PannerNode::panByHead(Direction direction) {
    // HRTFPanner::Pan. The responses' azimuths go the other way round
    double azimuth = -direction.azimuth;
    if (azimuth < 0.0)
        azimuth += 360.0;
    const double exact = azimuth / (360.0 / HeadResponses::kAzimuths);
    const auto whole = static_cast<int>(exact);
    const double blend = exact - whole;
    const int wanted = std::clamp(whole, 0, static_cast<int>(HeadResponses::kAzimuths) - 1);

    for (Pair& pair : pairs_)
        if (pair.azimuth < 0) {
            pair.azimuth = wanted;
            pair.elevation = direction.elevation;
        }
    // The way there is by the other pair, once the last one has been gone to
    const auto differs = [&](const Pair& pair) {
        return pair.azimuth != wanted || pair.elevation != direction.elevation;
    };
    if (fade_ == 0.0f && !second_ && differs(pairs_[0])) {
        fadeStep_ = 1.0f / kFadeFrames;
        pairs_[1].azimuth = wanted;
        pairs_[1].elevation = direction.elevation;
    }
    if (fade_ == 1.0f && second_ && differs(pairs_[1])) {
        fadeStep_ = -1.0f / kFadeFrames;
        pairs_[0].azimuth = wanted;
        pairs_[0].elevation = direction.elevation;
    }

    const auto ears = [&](const Pair& pair) {
        return head_->at(blend, static_cast<unsigned>(pair.azimuth), pair.elevation);
    };
    const HeadResponses::Ears first = ears(pairs_[0]);
    const HeadResponses::Ears second = ears(pairs_[1]);
    const auto fade = static_cast<double>(fade_);
    std::array<float, kQuantum> left;
    std::array<float, kQuantum> right;
    leftLag_.process(std::lerp(first.leftDelay, second.leftDelay, fade), in_.data[0], left);
    rightLag_.process(std::lerp(first.rightDelay, second.rightDelay, fade),
                      in_.data[in_.channels > 1 ? 1 : 0], right);

    if (fadeStep_ == 0.0f) {
        Pair& pair = pairs_[second_ ? 1 : 0];
        const HeadResponses::Ears& heard = second_ ? second : first;
        pair.left.process(*heard.left, left, out_.data[0]);
        pair.right.process(*heard.right, right, out_.data[1]);
        return;
    }
    std::array<std::array<float, kQuantum>, 4> parts;
    pairs_[0].left.process(*first.left, left, parts[0]);
    pairs_[0].right.process(*first.right, right, parts[1]);
    pairs_[1].left.process(*second.left, left, parts[2]);
    pairs_[1].right.process(*second.right, right, parts[3]);
    for (std::size_t i = 0; i < kFrames; i++) {
        out_.data[0][i] = (1.0f - fade_) * parts[0][i] + fade_ * parts[2][i];
        out_.data[1][i] = (1.0f - fade_) * parts[1][i] + fade_ * parts[3][i];
        fade_ += fadeStep_;
    }
    if (fadeStep_ > 0.0f && std::fabs(fade_ - 1.0f) < fadeStep_) {
        second_ = true;
        fade_ = 1.0f;
        fadeStep_ = 0.0f;
    } else if (fadeStep_ < 0.0f && std::fabs(fade_) < -fadeStep_) {
        second_ = false;
        fade_ = 0.0f;
        fadeStep_ = 0.0f;
    }
}

void PannerNode::Folder::process(const Spectrum& response, std::span<const float> in, std::span<float> out) {
    constexpr std::size_t kHalf = kFold / 2;
    // A quantum goes into half a fold whole
    static_assert(kHalf % kFrames == 0);
    std::copy(in.begin(), in.end(), input_.begin() + static_cast<std::ptrdiff_t>(at_));
    std::copy_n(output_.begin() + static_cast<std::ptrdiff_t>(at_), out.size(), out.begin());
    at_ += in.size();
    if (at_ < kHalf)
        return;
    at_ = 0;
    toSpectrum(input_, work_);
    const float lowest = work_.real[0] * response.real[0];
    const float highest = work_.imaginary[0] * response.imaginary[0];
    for (std::size_t i = 0; i < kHalf; i++) {
        const float a = work_.real[i];
        const float b = work_.imaginary[i];
        work_.real[i] = a * response.real[i] - b * response.imaginary[i];
        work_.imaginary[i] = a * response.imaginary[i] + b * response.real[i];
    }
    work_.real[0] = lowest;
    work_.imaginary[0] = highest;
    fromSpectrum(work_, output_);
    for (std::size_t i = 0; i < kHalf; i++) {
        output_[i] += overlap_[i];
        overlap_[i] = output_[kHalf + i];
    }
}

void PannerNode::Folder::reset() {
    input_.fill(0.0f);
    output_.fill(0.0f);
    overlap_.fill(0.0f);
    at_ = 0;
}

void PannerNode::Lag::process(double frames, std::span<const float> in, std::span<float> out) {
    // ProcessKRate
    const std::size_t size = ring_.size();
    frames = std::clamp(frames / kHeadSampleRate, 0.0, kMostLag) * kHeadSampleRate;
    double from = static_cast<double>(at_ + size) - frames;
    if (from >= static_cast<double>(size))
        from -= static_cast<double>(size);
    std::size_t read = static_cast<std::size_t>(from);
    const auto share = static_cast<float>(from - static_cast<double>(read));
    for (const float v : in) {
        ring_[at_] = v;
        at_ = at_ + 1 == size ? 0 : at_ + 1;
    }
    for (float& v : out) {
        const std::size_t next = read + 1 == size ? 0 : read + 1;
        v = ring_[read];
        if (share != 0.0f)
            v += share * (ring_[next] - v);
        read = next;
    }
}

void PannerNode::Lag::reset() {
    ring_.fill(0.0f);
    at_ = 0;
}

} // namespace lcd
