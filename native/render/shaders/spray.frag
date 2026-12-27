#version 460

layout(set = 0, binding = 0) uniform Spray { // SprayFrame: only this of it
    layout(offset = 80) vec4 up;
};
layout(set = 0, binding = 1) uniform sampler2D wisps;
layout(location = 0) in vec2 at;
layout(location = 1) in vec4 colour;
layout(location = 2) in float height;
layout(location = 3) in vec2 drift;
layout(location = 0) out vec4 outColour;

void main() {
    float r = length(at) * 2.0;
    if (r >= 1.0 || colour.a < 0.003)
        discard;
    float body = 1.0 - r * r;
    float wisp = textureLod(wisps, at * 0.8 + drift, 0.0).r;
    if (up.w > 0.5)
        wisp = 0.6 * wisp + 0.4 * textureLod(wisps, at * 2.1 - drift.yx, 0.0).r;
    // It thins out towards the road, which would cut it off
    float alpha = body * sqrt(body) * (0.3 + 0.95 * wisp) * colour.a * smoothstep(0.0, 1.0, height);
    if (alpha < 0.003)
        discard;
    outColour = vec4(colour.rgb * alpha, alpha);
}
