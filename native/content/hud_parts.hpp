#pragma once

#include <array>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

/// Where the player has moved and resized the HUD's groups, for each layout (the web's hud-parts.ts), and how
/// the editor moves them (HudEditor.tsx)

namespace lcd {

/// Every layout puts its panels in these. "center-right" is a start's checklist, "center" the radar
inline constexpr std::array<const char*, 9> kHudParts{"top-left",     "top-center",    "top-right",
                                                      "center-right", "center-left",   "center",
                                                      "bottom-left",  "bottom-center", "bottom-right"};
/// As far as a part can move, either way (% of the window), and its size
inline constexpr double kHudPartFarthest = 100.0;
inline constexpr double kHudPartSmallest = 0.5;
inline constexpr double kHudPartBiggest = 2.0;

struct HudPart {
    /// From where its layout puts it, right and down (% of the window)
    double x = 0.0;
    double y = 0.0;
    /// Times the HUD's size
    double scale = 1.0;
    bool hidden = false;

    bool operator==(const HudPart&) const = default;
};

/// By part, only the changed ones
using HudLayoutParts = std::map<std::string, HudPart>;
/// By layout ("phone" is the web's on a phone)
using HudParts = std::map<std::string, HudLayoutParts>;

bool isHudPart(std::string_view id);
bool isHudLayoutKey(std::string_view id);
/// Within its limits and in hundredths; nothing for one that is where its layout puts it. A number that isn't
/// one is the usual (`cleanHudPart`)
std::optional<HudPart> keptHudPart(const HudPart& part);

/// A panel on the screen (px)
struct HudBox {
    double left = 0.0;
    double top = 0.0;
    double width = 0.0;
    double height = 0.0;
};
/// Which way a part's handle pulls it bigger: on the corner away from its own
struct HudHandle {
    int x = 1;
    int y = 1;
};
HudHandle hudHandle(std::string_view part);
/// Just outside the panel
HudBox hudHandleBox(const HudBox& panel, HudHandle handle);

/// `part`, whose panel was at `box` as the drag began, moved by so much: the panel stays on the screen
HudPart draggedHudPart(const HudPart& part, const HudBox& box, double dx, double dy, double width,
                       double height);
/// And resized by its handle, which stays about under the pointer
HudPart pulledHudPart(const HudPart& part, const HudBox& box, HudHandle handle, double dx, double dy);

/// Where the editor's bar goes: over no panel and not the chosen one's handle, as near as it can to its usual
/// place; where every place covers one, the one that covers least (`barPlaceFor`)
struct HudReach {
    HudBox box;
    double weight = 1.0;
};
struct HudPlace {
    double x = 0.0;
    double y = 0.0;
};
HudPlace hudBarPlace(const std::vector<HudReach>& reach, double barWidth, double barHeight, double width,
                     double height);

} // namespace lcd
