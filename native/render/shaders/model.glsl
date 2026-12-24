// What model.vert and model.frag share with model_view.cpp
#include "daylight.glsl"

layout(set = 0, binding = 0) uniform Frame {
    mat4 viewProjection;
    // The camera's axes and place, and in eye.w a pixel's width at a distance of 1 m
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
    // x: a square's pixels
    vec4 roadSquare;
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
};
layout(set = 0, binding = 1, std430) readonly buffer Materials {
    Material materials[];
};

const uint kNoBones = 0xFFFFFFFFu;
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
};
