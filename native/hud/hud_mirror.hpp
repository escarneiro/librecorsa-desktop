#pragma once

#include "sim/driving_view.hpp"

#include <optional>

/// The mirror at the top of the screen, which shows the road behind in the views that have none of the car's
/// own: when and where it is there (the web's src/lib/render/virtual-mirror-auto.ts and virtual-mirror.ts)
namespace lcd::hud {

/// The player's choice (`hud.virtualMirror`)
enum class MirrorChoice { Auto, Always, Off };

struct MirrorScene {
    HudMirror view = HudMirror::Never;
    MirrorChoice choice = MirrorChoice::Auto;
    /// The car's own show both its sides, and are in the picture
    bool carMirrorsCoverSides = false;
    /// A race is on
    bool racing = false;
    /// Others drive on the circuit
    bool othersAbout = false;
};
bool mirrorWanted(const MirrorScene& scene);

/// In the interface's units, from the window's top left
struct MirrorPlace {
    double x = 0.0;
    double y = 0.0;
    double width = 0.0;
    double height = 0.0;
};
/// None in a window too narrow for one
std::optional<MirrorPlace> mirrorPlace(double windowWidth);

/// The corners' radius
inline constexpr double kMirrorCorners = 14.0;

/// Whether the car's own mirrors are in the picture, for `carMirrorsCoverSides`: held for a second after each
/// change, so that a glance past their edge doesn't make the other one flash
class SeenMirrors {
public:
    bool update(bool seen, double nowMs);

private:
    bool held_ = false;
    std::optional<double> changedMs_;
};

} // namespace lcd::hud
