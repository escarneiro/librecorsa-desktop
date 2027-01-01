#pragma once

#include "sim/drive_state.hpp"

#include <optional>
#include <string>

/// A single-seater's flaps, overtake mode and boost in the HUD's words (the web's `aero-label.ts` and
/// `ers-buttons.ts`): every layout reads them, each has its own place for them
namespace lcd::hud {

struct FlapReadout {
    /// As the car's era names it: "DRS ARMED", "X-MODE"
    std::string label;
    bool open = false;
    /// Shut, but it may be opened here
    bool armed = false;
    /// Shut, and the driver's press is kept for the stretch ahead
    bool queued = false;
    /// 2026: both flaps, on every straight
    bool onStraights = false;

    bool operator==(const FlapReadout&) const = default;
};
FlapReadout flapReadout(const DriveState::FlapReading& flaps);

/// What race control or the car says of them at the top centre
struct FlapNotice {
    std::string badge;
    std::string text;
    enum class Look {
        /// It is so now
        Solid,
        /// It will be
        Outline,
        /// It isn't
        Soft
    };
    Look look = Look::Solid;
    enum class Icon { Open, Shut, Overtake };
    Icon icon = Icon::Open;

    bool operator==(const FlapNotice&) const = default;
};
FlapNotice flapNotice(const DrivenCar::FlapWord& word);
FlapNotice queuedNotice(bool onStraights);

/// Shows each word for a moment, and a kept press for as long as it is kept
class FlapNotices {
public:
    std::optional<FlapNotice> update(const std::optional<DriveState::FlapReading>& flaps,
                                     double milliseconds);

private:
    std::uint64_t told_ = 0;
    double ends_ = 0.0;
};

/// "Attack": how a single-seater uses its battery
std::string energyModeName(EnergyMode mode);

} // namespace lcd::hud
