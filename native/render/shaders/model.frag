#version 460
#extension GL_GOOGLE_include_directive : require
#include "model.glsl"

layout(set = 1, binding = 0) uniform sampler2D baseColour;
layout(location = 0) in vec3 normal;
layout(location = 1) in vec2 uv;
layout(location = 0) out vec4 outColour;

// Plain light for now: every surface is matt. Step 2.2's second part brings the real materials and sky.
const vec3 TO_SUN = normalize(vec3(0.5, 0.8, 0.35));
const vec3 SUN = vec3(0.85, 0.82, 0.75);
const vec3 SKY = vec3(0.32, 0.36, 0.42);
const vec3 GROUND = vec3(0.12, 0.11, 0.10);

void main() {
    Material m = materials[material];
    vec4 colour = texture(baseColour, uv) * m.baseColour;
    if (colour.a < m.alphaCutoff)
        discard;
    float alpha = mix(1.0, colour.a, m.blend);
    vec3 n = normalize(gl_FrontFacing ? normal : -normal);
    vec3 light = SUN * max(dot(n, TO_SUN), 0.0) + mix(GROUND, SKY, n.y * 0.5 + 0.5);
    outColour = vec4(colour.rgb * light * alpha, alpha);
}
