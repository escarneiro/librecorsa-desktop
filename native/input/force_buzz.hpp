#pragma once

#include <cstdint>

namespace lcd {

/// The vibrations' levels, 0 to 1, as the shaper gives them (`FfbShaped`)
struct ForceCues {
    double kerb = 0.0;
    /// Of the kerb buzz
    double kerbHz = 40.0;
    double abs = 0.0;
    double rough = 0.0;
    double slide = 0.0;
    double shift = 0.0;
};

/// The vibrations a wheel's force carries, made on the real clock: the kerb buzz on its own phase, so that a
/// change of rate doesn't jump it, the ABS pulse, the tyres' slide, the grass's rumble and the shift warning
/// (the web's playback to a wheel it drives itself, `wheel-ffb.ts`)
class ForceBuzz {
public:
    /// 2.5 times the web's 0.12, of which a geared wheel lets nothing through
    static constexpr double kKerbAmplitude = 0.3;
    static constexpr double kAbsHz = 25.0;
    static constexpr double kAbsAmplitude = 0.1;
    static constexpr double kSlideHz = 27.0;
    static constexpr double kSlideAmplitude = 0.08;
    static constexpr double kRoughHz = 18.0;
    static constexpr double kRoughAmplitude = 0.12;
    static constexpr double kShiftHz = 60.0;
    static constexpr double kShiftAmplitude = 0.1;

    /// @param now seconds by a steady clock
    /// @returns to add to the force
    double at(double now, const ForceCues& cues);

private:
    double random();

    double kerbPhase_ = 0.0;
    double kerbLast_ = 0.0;
    bool kerbStarted_ = false;
    double noise_ = 0.0;
    std::uint32_t seed_ = 0x2545f491u;
};

} // namespace lcd
