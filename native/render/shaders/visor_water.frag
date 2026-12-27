#version 460
#extension GL_GOOGLE_include_directive : require
#define SHADES_WATER
#include "glass_water.glsl"

// The drops on a helmet's visor, all over the picture and out of focus
layout(location = 0) in vec2 at;

void main() {
    vec2 share = vec2(at.x, -at.y) * 0.5 + 0.5;
    vec3 water = waterAt(share);
    if (water.x < 0.01)
        discard;
    vec4 drop = shadeDrop(water, vec2(1.0, 0.0), vec2(0.0, 1.0), 0.05, vec2(0.02, 0.35), 0.5, share);
    float alpha = drop.a * 0.85;
    if (alpha < 0.02)
        discard;
    outColour = vec4(mix(drop.rgb, drop.rgb * 0.9 + sky.rgb * 0.06, 0.5) * alpha, alpha);
}
