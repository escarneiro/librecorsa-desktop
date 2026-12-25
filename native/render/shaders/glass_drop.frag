#version 460
#extension GL_GOOGLE_include_directive : require
#define WRITES_WATER
#include "glass_drop.glsl"

layout(push_constant) uniform Map {
    vec2 extent;
    float largest;
    float soft;
};
layout(location = 0) in vec2 at;
layout(location = 1) in vec2 way;
layout(location = 2) in vec3 shape;

void main() {
    // A plump cap in front, and a tapering tail behind a running drop
    bool tail = at.y < 0.0;
    float longer = tail ? shape.y : 1.0;
    float thinner = tail ? 1.0 / (1.0 + 0.72 * (-at.y / shape.y)) : 1.0;
    float a = at.y / longer;
    float b = at.x / thinner;
    float angle = atan(b, a);
    float lobe = 1.0 + (0.065 * cos(2.0 * angle + shape.z) + 0.045 * sin(3.0 * angle - 1.7 * shape.z)) / shape.y;
    float d = (a * a + b * b) / (lobe * lobe);
    if (d >= 1.0)
        discard;
    float cap = 1.0 - d;
    float dome = sqrt(cap) * (1.0 - smoothstep(0.86, 1.0, d));
    float height = shape.x * 0.76 * mix(dome, cap * cap, soft);
    float steep = mix(-0.78 / sqrt(max(0.16, cap)), -2.4 * cap, soft);
    vec2 slope = steep * vec2(b / thinner, a / longer);
    writeWater(height, vec2(way.y, -way.x) * slope.x + way * slope.y);
}
