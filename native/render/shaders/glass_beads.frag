#version 460
#extension GL_GOOGLE_include_directive : require
#define WRITES_WATER
#include "glass_drop.glsl"

// The beads between the drops that are too fine to be followed: as many as the film is wet
layout(push_constant) uniform Map {
    vec2 extent;
    float largest;
    float soft;
    uvec2 patches;
};
layout(set = 0, binding = 0) readonly buffer Film {
    /// How wet, 0 to 255, and over that how often it was wiped
    uint film[];
};
layout(location = 0) in vec2 across;

float hash(vec2 p) {
    vec3 q = fract(p.xyx * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

uint patchAt(ivec2 at) {
    at = clamp(at, ivec2(0), ivec2(patches) - 1);
    return film[uint(at.y) * patches.x + uint(at.x)];
}
float wetAt(ivec2 at) {
    return float(patchAt(at) & 255u) / 255.0;
}
/// Between the patches
float wetness(vec2 share) {
    vec2 at = share * vec2(patches) - 0.5;
    ivec2 low = ivec2(floor(at));
    vec2 part = at - vec2(low);
    return mix(mix(wetAt(low), wetAt(low + ivec2(1, 0)), part.x),
               mix(wetAt(low + ivec2(0, 1)), wetAt(low + ivec2(1, 1)), part.x), part.y);
}

/// The height (x) and slope (yz) of the bead here, if there is one
vec3 bead(vec2 p, float cell, float salt, float share) {
    vec2 id = floor(p / cell);
    uint there = patchAt(ivec2(floor((id + 0.5) * cell / extent * vec2(patches))));
    float wiped = float(there >> 8);
    vec2 seed = id + vec2(wiped * 17.13 + salt, wiped * 31.71 - salt);
    float r = cell * (0.16 + 0.22 * hash(seed + 7.7)) * (0.7 + 0.3 * float(there & 255u) / 255.0);
    vec2 jitter = vec2(hash(seed + 3.1), hash(seed + 11.3)) - 0.5;
    vec2 middle = (id + 0.5 + jitter * (1.0 - 2.0 * r / cell)) * cell;
    if (hash(seed) > wetness(middle / extent) * share)
        return vec3(0.0);
    vec2 d = (p - middle) / r;
    float d2 = dot(d, d);
    if (d2 >= 1.0)
        return vec3(0.0);
    float dome = sqrt(1.0 - d2) * (1.0 - smoothstep(0.84, 1.0, d2));
    return vec3(r / largest * 0.72 * dome, -0.76 / sqrt(max(0.18, 1.0 - d2)) * d);
}

void main() {
    vec2 p = (across * 0.5 + 0.5) * extent;
    vec3 a = bead(p, 0.016, 0.0, 0.36);
    vec3 b = bead(p + 0.0063, 0.028, 51.7, 0.28);
    vec3 water = a.x >= b.x ? a : b;
    if (water.x <= 0.0)
        discard;
    writeWater(water.x, water.yz);
}
