#version 460
#extension GL_GOOGLE_include_directive : require
#ifdef FIELD
// Asks nothing about the car
#define THIS_CAR 0u
#endif
#ifdef COPIES
#define THIS_COPY 0
#endif
#include "model.glsl"

// Leaves holes in the shadow of what has holes: leaves, fences, nets
layout(set = 1, binding = 0) uniform sampler2D baseColour;
layout(location = 0) in vec2 uv;

void main() {
    Material m = materials[material];
    if (texture(baseColour, uv).a < (several.x > 0.0 ? m.shadowCutoff : m.singleCutoff))
        discard;
}
