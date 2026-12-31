#pragma once

#include "core/vector3.hpp"
#include "sim/surface.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <string>
#include <vector>

/// A circuit as its `track_data.json` gives it. `content/track_file.hpp` reads one; `Track` makes the shape
/// of it.
namespace lcd {

/// Where across the road its height is given: metres from the centreline, + right
inline constexpr std::array<double, 9> kProfileOffsets = {-12.0, -8.0, -5.0, -2.5, 0.0, 2.5, 5.0, 8.0, 12.0};
using HeightProfile = std::array<double, kProfileOffsets.size()>;

/// One value for each side of the road
template <typename T> struct Sides {
    T left{};
    T right{};
};

/// The centreline at one place, about every 5 m
struct TrackDataSample {
    /// Metres from the start line
    double s = 0.0;
    Vector3 position;
    /// Heights at `kProfileOffsets`; without it the road is a plane tilted by `banking`
    std::optional<HeightProfile> heights;
    double width = 0.0;
    /// rad, + when the right side is lower
    double banking = 0.0;
    double grip = 1.0;
    int sector = 1;
    /// 0 on a straight
    int turn = 0;
    /// What the run-off looks like
    std::string zone;
    /// The fastest line of the F1 cars, metres right of the centreline
    double racingLine = 0.0;
    /// The GT3 cars' and the road cars', where the circuit has them
    std::optional<double> racingLineGt3;
    std::optional<double> racingLineRoad;
    Sides<bool> kerb;
    /// Metres of paved run-off past the road's edge, and of gravel past that
    Sides<double> runoff;
    Sides<double> gravel;
    /// Metres from the centreline to the barrier
    Sides<double> wall;
};

/// Places are shares of the lap, 0 to 1. A zone whose start is past its end goes over the start line.
struct DrsZone {
    std::string id;
    double detection = 0.0;
    double start = 0.0;
    double end = 0.0;
};

struct TracksideCamera {
    std::string name;
    Vector3 position;
    Vector3 forward;
    Vector3 up;
    /// Degrees
    double minFov = 0.0;
    double maxFov = 0.0;
    /// The share of the lap it films, 0 to 1
    double inPoint = 0.0;
    double outPoint = 0.0;
};

struct GridSlot {
    int slot = 0;
    /// Metres along the lap, so just short of its length
    double s = 0.0;
    /// Metres right of the centreline
    double lateral = 0.0;
    Vector3 position;
    double yaw = 0.0;
    Vector3 forward;
};

struct Turn {
    int number = 0;
    std::string name;
    bool left = false;
    /// Metres from the start line
    double s = 0.0;
    double apexSpeedKmh = 0.0;
};

/// A hill climb: a run from the start line to a finish line elsewhere. There is no road from `endS` to
/// `startS`, where a line closes the loop.
struct PointToPoint {
    double finishS = 0.0;
    double endS = 0.0;
    double startS = 0.0;

    bool hasNoRoad(double s) const { return s > endS && s < startS; }
};

/// A circuit's pit lane as its file gives it (`pitLane`), what the web reads of it kept: `sim/pit_lane` places it
/// against the lap. Numbers only where the file has numbers
struct PitLaneData {
    /// The layout has none (`none`, any true value)
    bool none = false;
    /// The lap position the lane starts near, a hint for placing it
    std::optional<double> entryS;
    /// The export script's version: 2 gives the fields below
    std::optional<double> version;
    std::optional<double> leaveM, rejoinM;
    std::optional<double> limitStartM, limitEndM;
    std::optional<double> limitKmh;
    /// The centreline's points with at least x, y, z, all numbers
    std::vector<std::vector<double>> centreline;
    /// Whether the file lists boxes at all, and those of at least x, y, z, heading, all numbers
    bool listsBoxes = false;
    std::vector<std::vector<double>> boxes;
};

/// A box of the world (min x, y, z, then max x, y, z): a circuit model's scenery standing on the racing line, left out
using SceneryCutBox = std::array<double, 6>;

/// Drawn barriers made walls within part of a circuit only (the web's `DrawnBarrierArea`): meshes drawn round the whole
/// circuit, without a collider in one place
struct DrawnBarrierArea {
    /// Mesh names, matched as `barrierMeshes` are
    std::vector<std::string> meshes;
    /// The area's outline, [x, z] in the world: a face is a wall when its middle lies inside
    std::vector<std::array<double, 2>> within;
};

/// The circuit's own model, as its metadata describes it (the web's `metadata.mesh`)
struct TrackMesh {
    /// The model's file, from the package's folder
    std::string url;
    /// The scan's racing-surface materials, drawn as the road
    std::vector<std::string> roadMaterials;
    std::vector<SceneryCutBox> cutBoxes;
    /// Materials whose meshes are left out
    std::vector<std::string> cutMaterials;
    /// The off-road surfaces and the drawn road are fitted to the road collider as the circuit loads
    bool conformSurfaces = false;
    /// The off-road bands already lie on the mod's own heights (`scanRunoff`): only the road collider is fitted
    bool scanRunoff = false;
    /// The model's ground was made for its road (`ownGround`): nothing of it is cut away over the road
    bool ownGround = false;
    /// Scenery files drawn with the circuit
    std::vector<std::string> scenery;
    /// Drawn barriers without colliders, by mesh name: the cars hit them as walls
    std::vector<std::string> barrierMeshes;
    std::vector<DrawnBarrierArea> barrierAreas;
    std::vector<std::string> noShadowMeshes;
    std::vector<std::string> noShadowMaterials;
};

/// Where a free-roam map ends across a street (`streets.closed`): the middle of the line at the road's height, which way
/// is out, and how wide the street is (m)
struct ClosedStreet {
    Vector3 middle;
    double outX = 0.0;
    double outZ = 0.0;
    double width = 0.0;
};

struct TrackData {
    std::string id;
    std::string name;
    /// Where it is, for the menus; may be empty
    std::string city;
    double length = 0.0;
    /// Metres above the sea at y = 0, for the air's density
    double baseAltitude = 0.0;
    /// The usual ones, but for what the circuit says of its own
    SurfaceTable surfaces = kUsualSurfaces;
    std::optional<PointToPoint> pointToPoint;
    /// None: the circuit is drawn from its samples
    std::optional<TrackMesh> mesh;
    std::vector<TrackDataSample> samples;
    /// With the corrections of `correctDrsZones` made
    std::vector<DrsZone> drsZones;
    std::vector<TracksideCamera> cameras;
    std::vector<Turn> turns;
    std::vector<GridSlot> grid;
    /// None when the file has no `pitLane` object
    std::optional<PitLaneData> pitLane;
    /// How many boxes the pits have (`metadata.pitboxes`), as JavaScript reads it as a number (NaN for what isn't one)
    std::optional<double> pitBoxes;
    std::vector<ClosedStreet> closedStreets;
};

/// Moves the zones of the circuits whose published ones are wrong (the web's `drs-zone-fixes.ts`)
void correctDrsZones(TrackData& track);

} // namespace lcd
