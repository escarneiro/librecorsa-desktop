#include "audio/music_director.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace lcd {

namespace {

/// Above this a car without a race before it is under way (m/s; the web's PRACTICE_START_MS)
constexpr double kUnderWay = 2.0;

} // namespace

MusicCue MusicDirector::cue(const MusicInputs& in) {
    MusicCue out;
    if (in.phase != MusicInputs::Phase::Driving) {
        practice_ = false;
        if (in.phase == MusicInputs::Phase::Menus)
            out.pool = MusicPool::Menu;
        return out;
    }
    if (in.show && !in.replaying) {
        // The show waits in a pause, and its music with it
        if (!in.frozen) {
            out.pool = MusicPool::Show;
            out.from = in.showFrom;
        }
        return out;
    }
    if (in.replaying || in.race == MusicInputs::Race::Finished) {
        out.pool = MusicPool::Results;
    } else if (in.race == MusicInputs::Race::Racing) {
        out.pool = MusicPool::Race;
    } else if (in.race == MusicInputs::Race::None) {
        if (!in.frozen && std::abs(in.speed) > kUnderWay)
            practice_ = true;
        if (practice_)
            out.pool = MusicPool::Race;
    }
    if (!out.pool)
        out.arm = MusicPool::Race;
    out.duck = in.frozen;
    out.carve = out.pool == MusicPool::Race && !out.duck;
    if (out.carve && std::isfinite(in.load))
        out.load = std::clamp(in.load, 0.0, 1.0);
    return out;
}

std::optional<std::string> MusicBag::next(const std::vector<std::string>& ids,
                                          std::span<const std::string> first) {
    if (ids.empty())
        return std::nullopt;
    std::erase_if(queue_, [&](const std::string& id) { return std::ranges::find(ids, id) == ids.end(); });
    if (queue_.empty()) {
        queue_ = ids;
        for (std::size_t i = queue_.size() - 1; i > 0; i--)
            std::swap(queue_[i],
                      queue_[static_cast<std::size_t>(std::floor(random_() * static_cast<double>(i + 1)))]);
        if (queue_.size() > 1 && queue_.front() == last_)
            std::ranges::rotate(queue_, queue_.begin() + 1);
    }
    auto taken = std::ranges::find_if(
        queue_, [&](const std::string& id) { return std::ranges::find(first, id) != first.end(); });
    if (taken == queue_.end())
        taken = queue_.begin();
    last_ = *taken;
    queue_.erase(taken);
    return last_;
}

} // namespace lcd
