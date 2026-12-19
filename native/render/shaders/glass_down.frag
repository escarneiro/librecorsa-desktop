#version 460
#extension GL_EXT_samplerless_texture_functions : require
#extension GL_GOOGLE_include_directive : require

// The scene as the screen shows it, at a quarter of its size: each texel the average of 4 by 4 pixels
#include "tone_curve.glsl"

layout(set = 0, binding = 0) uniform texture2D scene;
layout(push_constant) uniform Settings {
    float exposure;
};
layout(location = 0) out vec4 outColour;

void main() {
    ivec2 size = textureSize(scene, 0);
    ivec2 first = ivec2(gl_FragCoord.xy) * 4;
    vec3 sum = vec3(0.0);
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            sum += toneMapped(texelFetch(scene, min(first + ivec2(x, y), size - 1), 0).rgb * exposure);
    outColour = vec4(sum / 16.0, 1.0);
}
