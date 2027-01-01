#pragma once

#include "content/car_wheels.hpp"
#include "content/model.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <vector>

/// A converted car's own mirrors: each point of their glass shows what it reflects of the road behind, as
/// seen from the driver's eye, out of one picture drawn looking backwards (the web's
/// src/lib/render/mirror-reflection.ts and wing-mirrors.ts). Places are in the model.
///
/// Not ported: the mirrors of the web's own cars, whose models we don't have, and a mod's screen in place of
/// a mirror (`isMonitor` in `extFx.mirrors`), which no car here has.
namespace lcd {

/// A flat piece of a mirror's glass
struct GlassIsland {
    /// In the list it was made of
    std::vector<std::size_t> triangles;
    /// Towards the driver's eye, and turned as a driver would set the mirror; none for glass that is seen
    /// edge-on, which reflects nothing
    std::optional<Vector3> normal;
    /// The middle of its surface
    Vector3 centre;
    /// Square metres
    double area = 0.0;
    /// From the centre to its farthest corner
    double radius = 0.0;
};

/// The pieces of a list of triangles, joined where they share a corner
/// @param corners three for each triangle
std::vector<GlassIsland> glassIslands(std::span<const Vector3> corners, const Vector3& eye);

/// The picture that the mirrors look into: its camera looks straight back, and it shows from `left` to
/// `right` and from `bottom` to `top`, a metre behind it. `right` is the car's left.
struct RearWindow {
    Vector3 camera;
    double left = 0.0;
    double right = 0.0;
    double bottom = 0.0;
    double top = 0.0;
    /// In pixels
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

/// How far behind a mirror shows things exactly where they are: a car close behind (m)
inline constexpr double kMirrorFocus = 12.0;

/// What glass at `place` reflects, a metre behind the rear picture's camera; none if that isn't behind. The
/// shader's twin (mirror_glass.frag).
std::optional<std::array<double, 2>> mirrorLookup(const Vector3& place, const Vector3& normal,
                                                  const Vector3& eye, const Vector3& camera);

/// A mirror's glass
struct MirrorPane {
    /// Three for each triangle
    std::vector<Vector3> corners;
    std::vector<GlassIsland> islands;
};
/// The window that has all they reflect, and no more
std::optional<RearWindow> fitRearWindow(std::span<const MirrorPane> panes, const Vector3& eye);

/// Where a picture of the car is taken from, in the world
struct Onlooker {
    Vector3 place;
    Vector3 right;
    Vector3 up;
    Vector3 back;
    /// From the picture's bottom to its top (rad), and its width over its height
    double fieldOfView = 1.0;
    double aspect = 1.0;
    double pixelsTall = 1.0;
    double nearest = 0.05;
};

/// A part drawn with another of the model's materials than its own
struct PartMaterial {
    PartPlace at;
    std::size_t material = 0;
};

class CarMirrors {
public:
    CarMirrors() = default;
    /// Adds to the model's materials that of glass switched off
    /// @param eye the driver's
    CarMirrors(Model& model, const Vector3& eye);

    /// Whether they can show the road behind: the converter marked them (`mirror`), or they are the AMG
    /// GT3's, and the driver sees some
    bool live() const { return window_.has_value(); }
    const RearWindow& window() const { return *window_; }
    const Vector3& eye() const { return eye_; }

    struct Corner {
        std::array<float, 3> place;
        /// Its island's; 0 where it reflects nothing
        std::array<float, 3> normal;
    };
    /// Three for each triangle, for all of the glass
    std::span<const Corner> corners() const { return corners_; }
    /// Some of them, one after another
    struct Sheet {
        std::uint32_t first = 0;
        std::uint32_t count = 0;
        bool doubleSided = false;
    };
    std::span<const Sheet> sheets() const { return sheets_; }

    /// The model's own parts, which live glass takes the place of
    std::span<const PartPlace> parts() const { return parts_; }
    /// Those as they look when the player has switched the mirrors off, from inside the car: a polished
    /// mirror would be one flat bright surface there
    std::span<const PartMaterial> dark() const { return dark_; }

    /// Whether they show the car's sides, and not only what is seen through its rear window
    bool coverSides() const;
    /// Whether a picture has any of the live glass, not too small to be worth it
    /// @param body from the model to the world
    /// @param framed only glass whose middle is in the picture
    bool inView(const Matrix& body, const Onlooker& from, bool framed) const;

private:
    Vector3 eye_;
    std::optional<RearWindow> window_;
    std::vector<Corner> corners_;
    std::vector<Sheet> sheets_;
    /// Those that reflect
    std::vector<GlassIsland> islands_;
    std::vector<PartPlace> parts_;
    std::vector<PartMaterial> dark_;
};

} // namespace lcd
