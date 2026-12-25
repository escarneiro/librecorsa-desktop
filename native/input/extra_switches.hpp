#pragma once

#include <array>
#include <cstddef>
#include <optional>

namespace lcd {

/// A car's extra switches, A to H, which each mod uses for its own: a light, the bonnet, the doors (the web's
/// `extra-switches.ts`). Those that open a part of the body open only at rest, and shut as the car drives
/// off.
class ExtraSwitches {
public:
    using Set = std::array<bool, 8>;

    /// None
    ExtraSwitches() = default;
    /// @param there those the car has something on
    /// @param opens those that open a door, the bonnet or the boot
    /// @param on as the car begins
    ExtraSwitches(const Set& there, const Set& opens, const Set& on)
        : there_(there), opens_(opens), on_(on) {}

    /// @returns how it is now, or nothing where it did nothing
    std::optional<bool> press(std::size_t which, double speedKmh);
    /// Each frame of a drive
    void move(double speedKmh);
    /// As a run begins again
    void shut();

    const Set& on() const { return on_; }

private:
    Set there_{};
    Set opens_{};
    Set on_{};
};

} // namespace lcd
