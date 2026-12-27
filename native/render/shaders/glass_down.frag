#version 460
#extension GL_EXT_samplerless_texture_functions : require

// The scene's picture (tone_map.frag) at a quarter of its size: each texel the average of 4 by 4 pixels
layout(set = 0, binding = 0) uniform texture2D graded;
layout(location = 0) out vec4 outColour;

void main() {
    ivec2 last = textureSize(graded, 0) - 1;
    ivec2 first = ivec2(gl_FragCoord.xy) * 4;
    vec3 sum = vec3(0.0);
    for (int y = 0; y < 4; y++)
        for (int x = 0; x < 4; x++)
            sum += texelFetch(graded, min(first + ivec2(x, y), last), 0).rgb;
    outColour = vec4(sum / 16.0, 1.0);
}
