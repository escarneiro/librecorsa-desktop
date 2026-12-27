#version 460

#extension GL_GOOGLE_include_directive : require
#include "flare_glow.glsl"

layout(push_constant) uniform Flare {
    vec4 middle;
    vec4 right;
    vec4 up;
    vec4 light;
};
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 outColour;

void main() {
    outColour = vec4(light.rgb * flareGlow(length(at)), 0.0);
}
