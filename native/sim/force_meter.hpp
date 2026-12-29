#pragma once

#include <array>
#include <cstddef>
#include <optional>

/// How much of the wheel's force is in use, and the strength that would use it well (the web's
/// `WheelFfbClient`'s meter in `wheel-ffb.ts`)
namespace lcd {

struct ForceReading {
    /// Of the wheel's full force, + to the right; past 1 the wheel clips it
    double force = 0.0;
    bool clips = false;
    /// The latest peak of |force|, which fades
    double peak = 0.0;
    /// Would put 98 % of the forces under 90 %: nothing while the strength is fine, or for too little driven
    std::optional<double> suggested;

    bool operator==(const ForceReading&) const = default;
};

class ForceMeter {
public:
    /// @param shaped the physics' part of the force
    /// @param seconds since the last
    /// @param now in ms, of any clock
    void add(double force, double shaped, double gain, double curve, double seconds, double now);
    const ForceReading& reading() const { return reading_; }
    /// Another car, or another strength
    void reset();
    /// Only the suggestion starts over
    void forget();

private:
    void suggest(double gain);

    /// About a lap at 60 a second
    static constexpr std::size_t kMost = 4800;
    ForceReading reading_;
    std::array<float, kMost> forces_{};
    std::size_t next_ = 0;
    std::size_t count_ = 0;
    double suggestedAt_ = 0.0;
};

} // namespace lcd
