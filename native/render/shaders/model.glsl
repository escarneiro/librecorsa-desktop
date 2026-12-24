// What model.vert and model.frag share with model_view.cpp
#include "daylight.glsl"

layout(set = 0, binding = 0) uniform Frame {
    mat4 viewProjection;
    // The camera's axes and place
    vec4 right;
    vec4 up;
    vec4 back;
    vec4 eye;
    Daylight daylight;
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
};
