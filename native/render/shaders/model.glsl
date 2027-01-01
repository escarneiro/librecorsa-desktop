// What model.vert and model.frag share with model_view.cpp
#include "daylight.glsl"
#include "headlamp.glsl"
#include "wet_lamp.glsl"
#include "tyre_shape.glsl"

layout(set = 0, binding = 0) uniform Frame {
    mat4 viewProjection;
    // The camera's axes and place, and in eye.w a pixel's width at a distance of 1 m; up.w is -1 for a picture that shows
    // the world as a mirror does, else 1
    vec4 right;
    vec4 up;
    vec4 back;
    vec4 eye;
    Daylight daylight;
    // The sun's shadow maps, the nearest first (sun_cascades.hpp): from the world to each map as it is drawn, and to its
    // place in both maps' picture; then how far into the view it is used from and to, and from where it fades out
    mat4 shadowDraw[2];
    mat4 shadowLook[2];
    vec4 shadowDepths[2];
    // How wide a shadow's edge may be (pixels of the map), and 1 if that grows with the distance to what throws it. Width 0
    // for no shadows.
    vec4 shadowEdge;
    // x: 1 if there are several samples for each pixel; y: 1 if the ground has its scanned detail; zw: how far along x
    // and z that is blurred (m), 0 for not at all
    vec4 several;
    // RoadSurface::Constants. The rubber line's corner, 1 over its side, and 1 if there are marks on the road
    vec4 roadRubber;
    // The marks' first square's corner, squares for each metre, metres for each pixel of the marks
    vec4 roadSquares;
    // How many squares along x and z, and 1 over the size of the marks' picture
    vec4 roadPicture;
    // x: a square's pixels; y: how strongly the rubber line shows
    vec4 roadSquare;
    // The water on the road (WetRoad): how wet it is, off the racing line and on it, and how high its puddles stand there
    vec4 roadWater;
    // How hard it rains; the clock of the drops' rings (s); 0 for a road without puddles, 1 for one with, 2 for finer ones;
    // and 1 if the marks' alpha is where tyres dried the road, not marbles
    vec4 roadRain;
    // Where `carSurroundings` were seen from, and 1 if there are any
    vec4 roadAround;
    // The lamps that the wet road mirrors, and the beams that light it: how many there are of each in roadLamps.xy. How
    // many of the other cars' beams there are in z, and in w 1 if they have a dipped beam's shape
    vec4 roadLamps;
    WetLamp wetLamps[8];
    WetBeam wetBeams[4];
    WetBeam othersBeams[8];
    // x: how dirty the car is, y: how wet, and z: how fast (SHEET_SPEED), each 0 to 1; w: 1 if a car's surfaces have their
    // detail (CarFinish)
    vec4 carGrime;
    // The ground under it: a place's height over it is dot(xyz, place) + w
    vec4 carGround;
    // Where no rain gets in (DryCabin): under the windscreen dot(xyz, place) + w is negative, and between the doors it is
    // from -1 to 1
    vec4 dryGlass;
    vec4 dryDoors;
    // The car's
    TyreShape tyres[4];
    // tyre_look.glsl's `look` and `fit`
    vec4 tyreLooks[4];
    vec4 tyreFits[4];
    // The car's, those that are on first
    Headlamp headlamps[2];
};

struct Material {
    vec4 baseColour;
    vec4 emissive;
    vec4 specular; // A non-metal's reflection: its colour, and how much of it
    float metallic;
    float roughness;
    float clearcoat;
    float clearcoatRoughness;
    float normalScale; // 0 for materials without a normal map
    float occlusionStrength;
    float alphaCutoff; // Less alpha than this is a hole; negative for materials without any
    float blend;       // 1 if alpha shows what is behind, 0 if it means nothing
    float coverage;    // 1 if alpha says how many of a pixel's samples are covered (a circuit's cut-outs), 2 for fences
    float leaf;        // 1 for leaves and the like on cards
    float shadowCutoff; // As alphaCutoff, for its shadow
    float singleCutoff; // As both, where each pixel has one sample
    // The ground's detail (SurfaceLook): how wide its map is (0 for none), how strong its slopes, its roughness and its
    // colour are
    vec4 surface;
    // From where on it fades and where it is gone (m), 1 for the road, and a cable's radius (m), 0 for all else
    vec4 ground;
    // The average colour of a ground's closer picture, which lies in the emissive one's place, and how wide it is; 0 for
    // none
    vec4 closer;
    // A car's (CarFinish), and 1 for leaves on cards that thin out edge-on: that, its lacquer's bumps, 1 if it is brushed, and 1 for a body, 2 for one that gets
    // dirty, 3 for glass
    vec4 finish;
    // The nap's colour, and 1 if it has one
    vec4 nap;
    // How much of what is around it reflects; whether the picture says how rough and how metallic it is, 0 or 1; and what
    // each halving of its picture adds to a leaf's alpha, in a circuit's scenery
    vec4 shows;
    // Where three of its pictures lie: rows of (across, up) for each, then what is added: `plus` for the first two
    vec4 metalRoughAt;
    vec4 specularAt;
    vec4 coatAt;
    vec4 plus;
    // Its bumps' rows, whose place is moved by coatPlus.zw
    vec4 bumpAt;
    vec4 coatPlus;
    // Beside the road (WetKind): its colour once soaked against dry, 0 for what stays dry; its roughness then; and 2 for
    // grass and soil, 1 for what may be, by its colour
    vec4 wet;
};
layout(set = 0, binding = 1, std430) readonly buffer Materials {
    Material materials[];
};

const uint kNoBones = 0xFFFFFFFFu;
const uint kNoTyre = 0xFFFFFFFFu;
#ifdef COPIES
// For a circuit's scenery (scenery_view.cpp), whose copies stand still. The shader says before this which of `seen` it is
// at, THIS_COPY.
layout(push_constant) uniform Part {
    // Where the scene is seen from, and what a distance from there is multiplied by to compare it with a range
    vec4 view;
    uint material;
    uint cascade;
    int toColours;
};
struct Copy {
    // From the mesh to the world, row by row
    vec4 rows[3];
    vec4 colour;
};
layout(set = 2, binding = 0, std430) readonly buffer CopiesOfAll { Copy copies[]; };
// From where to where a copy comes in, and goes (m)
layout(set = 2, binding = 1, std430) readonly buffer Ranges { vec4 ranges[]; };
// The copies in a picture, by instance, and which range each has
layout(set = 2, binding = 2, std430) readonly buffer SeenCopies { uvec2 seen[]; };

mat4 placeOfPart() {
    Copy c = copies[seen[THIS_COPY].x];
    return transpose(mat4(c.rows[0], c.rows[1], c.rows[2], vec4(0.0, 0.0, 0.0, 1.0)));
}
uint tyreOfPart() { return kNoTyre; }
TyreShape shapeOfTyre() { return tyres[0]; }
vec4 lookOfTyre() { return vec4(0.0); }
vec4 fitOfTyre() { return vec4(0.0); }
float shareOfPart() { return 1.0; }
uint glowsOfPart() { return 0; }
vec3 glowOfPart() { return vec3(0.0); }
vec4 grimeOfCar() { return vec4(0.0); }
vec4 groundUnderCar() { return vec4(0.0); }
float ghostOfCar() { return 0.0; }
bool keptDry(vec3 place) { return false; }
#elif !defined(FIELD)
layout(push_constant) uniform Part {
    mat4 world;
    uint material;
    // Where its skin's bones start in `bones`, or kNoBones for a part that follows its node
    uint firstBone;
    // From a vertex's number to its place in `skinned`
    int toSkinned;
    // Which light it gives off: its material's own (0), or `glow` through the emissive texture (1) or the colour's (2)
    // or through none (3); or the part is nothing but `glow` through the colour texture (4)
    uint glows;
    vec3 glow;
    // Which of the sun's shadow maps is drawn
    uint cascade;
    // How much of the part is there: 1 but for a rim that blurs
    float share;
    // Which of `tyres` it is, or kNoTyre
    uint tyre;
#ifdef COLOURS
    // From a vertex's number to its place in `colours`, or NO_COLOURS
    int toColours;
#endif
};

mat4 placeOfPart() { return world; }
uint tyreOfPart() { return tyre; }
TyreShape shapeOfTyre() { return tyres[tyre]; }
vec4 lookOfTyre() { return tyreLooks[tyre]; }
vec4 fitOfTyre() { return tyreFits[tyre]; }
float shareOfPart() { return share; }
uint glowsOfPart() { return glows; }
vec3 glowOfPart() { return glow; }
vec4 grimeOfCar() { return carGrime; }
vec4 groundUnderCar() { return carGround; }
float ghostOfCar() { return 0.0; }
/// Whether the car keeps the rain off this place
bool keptDry(vec3 place) {
    return dot(dryGlass.xyz, place) + dryGlass.w < 0.0 && abs(dot(dryDoors.xyz, place) + dryDoors.w) < 1.0;
}
#else
// For many cars at once (car_field.cpp): what differs from car to car isn't pushed, but looked up. The shader says before
// this which car it is at, THIS_CAR, in `others`.
layout(push_constant) uniform Part {
    uint material;
    // In the car's own
    uint node;
    uint part;
    uint firstBone;
    int toSkinned;
    uint cascade;
#ifdef COLOURS
    int toColours;
#endif
};
struct OtherCar {
    // As carGrime and carGround
    vec4 grime;
    vec4 ground;
    // Where its own begin in `places`, for its nodes and then its bones, and in `states`
    uint nodes;
    uint bones;
    uint parts;
    // How much is seen of a ghost; 0 for a car that is there
    float ghost;
};
struct PartState {
    // As in the other `Part`
    vec3 glow;
    uint glows;
    float share;
    // In `otherTyres`, or kNoTyre
    uint tyre;
    vec2 unused;
};
struct OtherTyre {
    TyreShape shape;
    vec4 look;
    vec4 fit;
};
layout(set = 2, binding = 0, std430) readonly buffer Others { OtherCar others[]; };
layout(set = 2, binding = 1, std430) readonly buffer Places { mat4 places[]; };
layout(set = 2, binding = 2, std430) readonly buffer States { PartState states[]; };
layout(set = 2, binding = 3, std430) readonly buffer Tyres { OtherTyre otherTyres[]; };
// The cars in a picture, by instance
layout(set = 2, binding = 4, std430) readonly buffer Seen { uint seen[]; };

PartState stateOfPart() { return states[others[THIS_CAR].parts + part]; }
mat4 placeOfPart() { return places[others[THIS_CAR].nodes + node]; }
uint tyreOfPart() { return states[others[THIS_CAR].parts + part].tyre; }
TyreShape shapeOfTyre() { return otherTyres[tyreOfPart()].shape; }
vec4 lookOfTyre() { return otherTyres[tyreOfPart()].look; }
vec4 fitOfTyre() { return otherTyres[tyreOfPart()].fit; }
float shareOfPart() { return stateOfPart().share; }
uint glowsOfPart() { return stateOfPart().glows; }
vec3 glowOfPart() { return stateOfPart().glow; }
vec4 grimeOfCar() { return others[THIS_CAR].grime; }
vec4 groundUnderCar() { return others[THIS_CAR].ground; }
float ghostOfCar() { return others[THIS_CAR].ghost; }
bool keptDry(vec3 place) { return false; }
#endif
