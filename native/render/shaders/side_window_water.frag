#version 460
#extension GL_GOOGLE_include_directive : require
#define SHADES_WATER
#include "glass_water.glsl"

// A side window's beads, from a pattern in the glass: at speed the air drives them back, each row at its own pace, and
// draws them out
layout(location = 0) in vec3 place;
layout(location = 1) in vec3 normal;

float hash(vec2 p) {
    vec3 q = fract(p.xyx * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}

/// @param at back along the car and up (m)
/// @param slides, stretches of the usual
vec3 beads(vec2 at, float cell, float salt, float share, float slides, float stretches, float height) {
    float row = floor(at.y / cell);
    float slid = sides.y * slides * (0.55 + 0.9 * hash(vec2(row, salt)));
    vec2 p = at + vec2(-slid, slid * 0.12 / (1.0 + 0.9 * sides.z));
    vec2 id = floor(p / cell);
    if (hash(id + salt) > share)
        return vec3(0.0);
    vec2 jitter = vec2(hash(id + salt + 3.1), hash(id + salt + 11.3)) - 0.5;
    float r = mix(0.14, 0.32, hash(id + salt + 7.7));
    vec2 d = (p / cell - id - 0.5 - jitter * (0.92 - 2.0 * r)) / r;
    float longer = 1.0 + sides.z * stretches;
    bool tail = d.x < 0.0;
    float x = d.x / (tail ? longer : 1.0);
    float y = d.y * (tail ? 1.0 + 0.65 * (-d.x / longer) : 1.0);
    float lobe = 1.0 + 0.07 * cos(2.0 * atan(y, x) + hash(id + salt + 19.7) * 6.283) / longer;
    float d2 = (x * x + y * y) / (lobe * lobe);
    if (d2 >= 1.0)
        return vec3(0.0);
    float dome = sqrt(1.0 - d2) * (1.0 - smoothstep(0.84, 1.0, d2));
    return vec3(dome * r * height, -0.82 / sqrt(max(0.16, 1.0 - d2)) * vec2(x, y));
}

void main() {
    if (sides.x <= 0.0 || abs(normalize(normal).x) < 0.7)
        discard;
    vec2 p = vec2(-place.z, place.y);
    vec3 water = beads(p, 0.044, 0.0, 0.38 * sides.x, 1.25, 1.35, 1.4);
    vec3 finer = beads(p + vec2(0.017, 0.011), 0.025, 37.3, 0.32 * sides.x, 0.72, 0.9, 1.0);
    water = water.x >= finer.x ? water : finer;
    if (sides.w > 0.5) {
        vec3 finest = beads(p + vec2(0.007, 0.005), 0.014, 83.1, 0.18 * sides.x, 0.35, 0.45, 0.65);
        water = finest.x > water.x ? finest : water;
    }
    if (water.x <= 0.0)
        discard;
    vec4 drop = shadeDrop(vec3(water.x * 2.4, water.yz), sideDirections.xy, sideDirections.zw, 0.15, vec2(0.01, 0.1),
                          1.0, vec2(0.5));
    if (drop.a < 0.1)
        discard;
    outColour = vec4(drop.rgb * drop.a, drop.a);
}
