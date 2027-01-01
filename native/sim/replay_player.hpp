#pragma once

namespace lcd {

/// Where a replay is played, and how fast (the transport of the web's `drive-session.ts`)
class ReplayPlayer {
public:
    /// One opened as something happens shows it from here on (s before its end)
    static constexpr double kOpensBefore = 3.0;

    /// @param start, end of what is recorded (s), at least a second of it
    /// @param fromStart otherwise it opens a little before the end
    ReplayPlayer(double start, double end, bool fromStart, bool plays);

    /// Goes on, or stops. At its end it goes on from the other one
    void toggle();
    void seek(double time);
    /// On from another time, forwards at its own speed
    void playFrom(double time);
    void stop() { playing_ = false; }
    /// How many seconds of it in one, below 0 backwards. It goes on if there is something left that way
    void setSpeed(double speed);
    /// Stops, one recorded moment further, or back
    void step(int by);
    /// @param seconds since the last picture
    void advance(double seconds);

    double start() const { return start_; }
    double end() const { return end_; }
    double time() const { return time_; }
    double speed() const { return speed_; }
    bool playing() const { return playing_; }
    /// From the picture before the last `advance` to it (s), below 0 backwards. A jump counts too
    double moved() const { return moved_; }
    /// How fast the wheels are seen to turn, as a share of their own speed: at most four times, below 0
    /// backwards
    double wheels() const;
    /// Whether it is heard: not backwards, nor while it stands still
    bool sounds() const { return playing_ && speed_ > 0.0; }

private:
    double start_;
    double end_;
    double time_;
    double before_;
    double moved_ = 0.0;
    double speed_ = 1.0;
    bool playing_;
};

} // namespace lcd
