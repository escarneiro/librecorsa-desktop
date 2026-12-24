#version 460
#extension GL_GOOGLE_include_directive : require
#include "mirror_glass.glsl"
#include "mirror.glsl"

// A mirror's glass: what it reflects of the road behind the car, from the driver's eye
layout(set = 0, binding = 0) uniform sampler2D behind;
layout(location = 0) in vec3 place;
layout(location = 1) in vec3 normal;
layout(location = 0) out vec4 outColour;

/// Of glass that is seen edge-on, and so reflects nothing
const float NOTHING = 0.03;

void main() {
    // Outside the branch, as the picture's size on the screen is told from its neighbours
    vec3 light = texture(behind, seenInMirror(place, normal, eye, camera.xyz, window)).rgb;
    outColour = vec4(dot(normal, normal) < 0.25 ? vec3(NOTHING) : light, 1.0);
}
