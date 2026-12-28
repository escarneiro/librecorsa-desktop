#include "hud/run_book.hpp"

#include <algorithm>

namespace lcd::hud {

void RunBook::update(const Frame& f) {
    if (run_ != f.runId) {
        run_ = f.runId;
        lap_ = f.lap;
        done_ = 0;
        sectors_ = f.sectors;
        startBests_ = f.bestSectors;
        laps_.clear();
        startFuel_ = f.fuel;
        topSpeed_ = f.speed;
        return;
    }
    if (f.lap > lap_ && f.last && *f.last > 0.0) {
        DrivenLap lap{.lap = ++done_, .ms = *f.last, .valid = f.lastCounts};
        for (std::size_t i = 0; i < 2; i++)
            if (sectors_[i] > 0.0)
                lap.sectors[i] = sectors_[i];
        // The third is what the lap leaves over
        if (lap.sectors[0] && lap.sectors[1] && lap.ms - *lap.sectors[0] - *lap.sectors[1] > 0.0)
            lap.sectors[2] = lap.ms - *lap.sectors[0] - *lap.sectors[1];
        laps_.insert(laps_.begin(), lap);
        laps_.resize(std::min(laps_.size(), kLaps));
    }
    if (f.lap != lap_)
        startBests_ = f.bestSectors;
    lap_ = f.lap;
    sectors_ = f.sectors;
    startFuel_ = std::max(startFuel_, f.fuel);
    topSpeed_ = std::max(topSpeed_, f.speed);
}

} // namespace lcd::hud
