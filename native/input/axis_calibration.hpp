#pragma once

#include "content/bindings.hpp"
#include "input/devices.hpp"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <variant>
#include <vector>

/// Finds which axis is a wheel's rim, a pedal or a handbrake, and how far it goes, by asking the player to
/// move it (the web's `AxisCalibrator` in WheelStep.tsx)
namespace lcd {

class AxisCalibration {
public:
    enum class Stage {
        /// The player lets go of it, then says so
        Rest,
        /// The axis that moves is looked for
        Act,
        /// A pedal's was found, and is followed to its furthest and back
        Locked,
    };
    using Result = std::variant<WheelRim, WheelAxis>;

    /// @param own what the player's settings name: the axes of the other parts are left alone
    AxisCalibration(WheelPart part, const WheelAxes& own);

    WheelPart part() const { return part_; }
    Stage stage() const { return stage_; }
    /// How far it is moved now, 0 to 1
    double meter() const { return meter_; }

    /// It is let go: where the axes are at the next update() is their rest
    void proceed();
    /// Once a frame. A pedal is done once let go, the rim once it was held to the left for a moment.
    std::optional<Result> update(const std::vector<InputDevice>& devices, double nowMs);
    /// A pedal as it was pressed so far: one with a short way isn't done by itself
    std::optional<Result> save() const;

private:
    struct Change {
        std::uint32_t device = 0;
        std::string key;
        std::size_t axis = 0;
        double base = 0.0;
        double value = 0.0;
        double delta() const { return value - base; }
    };
    struct Rest {
        std::optional<double> value;
        /// It had said nothing when the player had let go: its rest is only its first word, and is put right
        /// when it comes back further
        bool late = false;
    };
    bool taken(const std::string& device, std::size_t axis) const;
    std::optional<Change> strongest(const std::vector<InputDevice>& devices);
    std::optional<Result> steer(const std::optional<Change>& best, double nowMs);
    bool isPedal(const Change& found, double nowMs);
    std::optional<Result> follow(const std::vector<InputDevice>& devices, double nowMs);

    WheelPart part_;
    /// The other parts' axes, by device
    std::vector<std::pair<std::string, int>> taken_;
    Stage stage_ = Stage::Rest;
    double meter_ = 0.0;
    bool rested_ = false;
    std::map<std::uint32_t, std::vector<Rest>> rests_;

    std::optional<double> heldSince_;
    /// An axis that moved a little, and since when
    struct Hold {
        std::uint32_t device;
        std::size_t axis;
        double since;
    };
    std::optional<Hold> hold_;

    Change locked_;
    double peak_ = 0.0;
    bool late_ = false;
    /// Where it stands still, and since when
    double still_ = 0.0;
    double stillSince_ = 0.0;
};

} // namespace lcd
