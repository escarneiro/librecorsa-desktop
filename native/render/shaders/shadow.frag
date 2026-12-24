#version 460
#extension GL_GOOGLE_include_directive : require
#include "model.glsl"

// Leaves holes in the shadow of what has holes: leaves, fences, nets
layout(set = 1, binding = 0) uniform sampler2D baseColour;
layout(location = 0) in vec2 uv;

void main() {
    if (texture(baseColour, uv).a < materials[material].shadowCutoff)
        discard;
}
