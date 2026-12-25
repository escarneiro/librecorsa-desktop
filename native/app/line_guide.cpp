#include "app/line_guide.hpp"

namespace lcd {

void LineGuide::setContent(const CarData& car, const Track& track, Ground* ground) {
    clear();
    track_ = &track;
    ground_ = ground;
    guides_.emplace(car, track.samples());
}

void LineGuide::clear() {
    hide();
    edgeMarks_.reset();
    lineMarks_.reset();
    live_.reset();
    guides_.reset();
    ground_ = nullptr;
    track_ = nullptr;
}

void LineGuide::hide() {
    line_.clear();
    edges_.clear();
}

void LineGuide::advance(double seconds, const DriveState& state, const PlayerSettings& settings) {
    hide();
    const LineStyle style = lineStyle(settings.line);
    if (track_ == nullptr || (!settings.racingLine && !style.edges))
        return;
    const BrakingGuide& guide =
        live_.update(guides_->at(state.guide.share), state.guide, seconds, style.followsGrip);
    const LineCar car{state.place.s, state.place.forwards, guide};
    if (settings.racingLine) {
        if (!lineMarks_ || lineMarks_->shape() != style.shape)
            lineMarks_.emplace(*track_, guide.line, style.shape, ground_);
        lineMarks_->add(line_, car, style);
    }
    if (style.edges) {
        if (!edgeMarks_) {
            const TrackData& data = track_->data();
            std::optional<PitLane> pits;
            if (data.pitLane)
                pits = PitLane::build(*data.pitLane, *track_, data.pitBoxes);
            edgeMarks_.emplace(*track_, pits ? &*pits : nullptr, ground_);
        }
        edgeMarks_->add(edges_, car, style);
    }
}

} // namespace lcd
