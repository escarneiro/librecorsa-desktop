#version 460
#extension GL_EXT_samplerless_texture_functions : require

// One direction of a Gaussian blur; the edges repeat outwards
layout(set = 0, binding = 0) uniform texture2D source;
layout(push_constant) uniform Settings {
    /// (1, 0) across or (0, 1) down
    ivec2 direction;
    /// Standard deviation, in texels
    float sigma;
    /// Texels taken on each side
    int reach;
};
layout(location = 0) out vec4 outColour;

void main() {
    ivec2 last = textureSize(source, 0) - 1;
    ivec2 at = ivec2(gl_FragCoord.xy);
    float spread = -0.5 / (sigma * sigma);
    vec3 sum = texelFetch(source, at, 0).rgb;
    float weights = 1.0;
    for (int i = 1; i <= reach; i++) {
        float w = exp(float(i * i) * spread);
        sum += w * (texelFetch(source, clamp(at + i * direction, ivec2(0), last), 0).rgb +
                    texelFetch(source, clamp(at - i * direction, ivec2(0), last), 0).rgb);
        weights += 2.0 * w;
    }
    outColour = vec4(sum / weights, 1.0);
}
