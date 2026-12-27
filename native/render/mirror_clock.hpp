#pragma once

namespace lcd {

/// When what the mirrors show is drawn anew: in every other frame while there are plenty, which looks as
/// smooth, and in each once there are fewer than about 42 a second (the web's src/lib/render/mirror-clock.ts)
class MirrorClock {
public:
    /// To be called in every frame
    /// @param ms since the last one; 0 if that isn't known
    bool next(double ms);

private:
    /// Of the last twenty or so
    double averageMs_ = 1000.0 / 60.0;
    bool everyFrame_ = false;
    bool drawnLast_ = false;
};

} // namespace lcd
