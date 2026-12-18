#include "sim/track_data.hpp"

#include <cmath>
#include <cstdio>
#include <string_view>

namespace lcd {

namespace {

struct DrsFix {
    std::string_view track;
    /// The lap it was measured on, in metres: another length is another build of the circuit
    double length;
    std::string_view zone;
    /// Metres from the start line
    std::optional<double> start;
    std::optional<double> end;
};

constexpr DrsFix kDrsFixes[] = {
    // From Turn 1's exit through the Turn 2 kink to the braking point for Turn 3
    {"spielberg", 4314.25, "ZONE_2", 410.0, 1120.0},
    // Starts where the last corner opens out, not before its apex
    {"norisring", 2157.33, "ZONE_0", 1830.0, std::nullopt},
};
constexpr double kLengthTolerance = 1.0;

double shareOfLap(double metres, double length) {
    const double share = std::fmod(std::fmod(metres / length, 1.0) + 1.0, 1.0);
    return js::round(share * 1e4) / 1e4;
}

} // namespace

void correctDrsZones(TrackData& track) {
    for (const DrsFix& fix : kDrsFixes) {
        if (fix.track != track.id)
            continue;
        if (std::abs(fix.length - track.length) > kLengthTolerance) {
            std::fprintf(
                stderr,
                "%s: its DRS zones were corrected for a lap of %.2f m, not %.2f m: left as they are\n",
                track.id.c_str(), fix.length, track.length);
            continue;
        }
        for (DrsZone& zone : track.drsZones) {
            if (zone.id != fix.zone)
                continue;
            if (fix.start)
                zone.start = shareOfLap(*fix.start, track.length);
            if (fix.end)
                zone.end = shareOfLap(*fix.end, track.length);
        }
    }
}

} // namespace lcd
