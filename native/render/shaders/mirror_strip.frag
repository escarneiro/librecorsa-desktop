#version 460
#extension GL_GOOGLE_include_directive : require
#include "mirror.glsl"
#include "tone_curve.glsl"

// The HUD's mirror: the road behind the car in a strip with round corners, over the scene once that is fit for a screen
layout(set = 0, binding = 0) uniform sampler2D behind;
layout(push_constant) uniform Strip {
    // In the interface's units
    vec2 size;
    float radius;
    float exposure;
};
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 outColour;

void main() {
    float outside = outsideBox(at * size * 0.5, size * 0.5, radius);
    // The camera looks back, so the car's left is on its right: a mirror has it on the left
    vec3 light = textureLod(behind, vec2(0.5 - 0.5 * at.x, 0.5 + 0.5 * at.y), 0.0).rgb;
    float there = 1.0 - smoothstep(-0.5, 0.5, outside);
    outColour = vec4(toneMapped(framed(light, outside) * exposure) * there, there);
}
