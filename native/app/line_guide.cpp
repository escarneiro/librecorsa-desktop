#include "app/line_guide.hpp"

#include "core/jsmath.hpp"

#include <cmath>

namespace lcd {

void LineGuide::setContent(const CarData& car, const Track& track, Ground* ground) {
    clear();
    track_ = &track;
    ground_ = ground;
    guides_.emplace(car, track.samples());
    if (const auto& lane = track.data().pitLane)
        lane_ = PitLane::build(*lane, track, track.data().pitBoxes);
}

void LineGuide::clear() {
    hide();
    way_.clear();
    boxMarks_.reset();
    box_.reset();
    lane_.reset();
    edgeMarks_.reset();
    lineMarks_.reset();
    live_.reset();
    guides_.reset();
    ground_ = nullptr;
    track_ = nullptr;
}

void LineGuide::hide() {
    line_.clear();
    pits_.clear();
    edges_.clear();
    corner_ = {};
}

void LineGuide::advance(double seconds, const DriveState& state, const PlayerSettings& settings,
                        bool corner) {
    hide();
    showPits(seconds, state, settings.pitGuide);
    LineStyle style = lineStyle(settings.line);
    // In the lane the road's edges are in the way of its own lines
    if (state.place.pit && !settings.pitGuide)
        style.edges = false;
    if (track_ == nullptr || (!settings.racingLine && !style.edges && !corner))
        return;
    const BrakingGuide& guide =
        live_.update(guides_->at(state.guide.share), state.guide, seconds, style.followsGrip);
    const LineCar car{state.place.s, state.place.forwards, guide};
    if (corner) {
        const double length = track_->length();
        corner_ = {.target = js::round(plannedSpeed(guide, car.s, length) * 3.6),
                   .urgency =
                       brakingUrgency(guide, length, car.s, car.speed, std::fmod(car.s + 25.0, length))};
    }
    if (settings.racingLine) {
        if (!lineMarks_ || lineMarks_->shape() != style.shape)
            lineMarks_.emplace(*track_, guide.line, style.shape, ground_);
        lineMarks_->add(line_, car, style);
    }
    if (style.edges) {
        if (!edgeMarks_)
            edgeMarks_.emplace(*track_, lane_ ? &*lane_ : nullptr, ground_);
        edgeMarks_->add(edges_, car, style);
    }
}

void LineGuide::showPits(double seconds, const DriveState& state, bool guided) {
    seconds_ += seconds;
    if (!lane_ || !state.pit || state.pit->box >= lane_->boxes.size())
        return;
    const PitReading& pit = *state.pit;
    const PitBox& box = lane_->boxes[pit.box];
    if (box_ != pit.box) {
        box_ = pit.box;
        boxMarks_.emplace(box, ground_);
        way_.clear();
    }
    boxMarks_->add(pits_, pit, seconds_);
    if (!guided || !pitGuideShown(pit))
        return;
    if (way_.empty())
        way_ = pitGuidePieces(lcd::pitGuide(*track_, *lane_, box, guides_->at(state.guide.share).line), ground_);
    pits_.insert(pits_.end(), way_.begin(), way_.end());
}

} // namespace lcd
