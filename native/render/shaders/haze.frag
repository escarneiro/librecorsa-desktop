#version 460
#extension GL_GOOGLE_include_directive : require
#include "atmosphere_tables.glsl"
#include "air.glsl"

// The air between the eye and what it sees, over the finished scene: the web's AerialPerspectiveEffect as
// physical-sky.ts has it

layout(set = 0, binding = 3) uniform sampler2D depths; // Nearest / distance; 0 for the sky
layout(push_constant) uniform View {
    // As in air.frag; `right` also has the nearest distance (m)
    vec4 right;
    vec4 up;
    vec4 back;
    HazeLook look;
};
layout(location = 0) in vec2 at;
// Added to what is there, once that is multiplied by the second
layout(location = 0, index = 0) out vec4 outLight;
layout(location = 0, index = 1) out vec4 outLeft;

void main() {
    float depth = texelFetch(depths, ivec2(gl_FragCoord.xy), 0).r;
    if (depth <= 0.0)
        discard;
    vec3 way = at.x * right.xyz - at.y * up.xyz - back.xyz;
    float far = length(way) * right.w / depth * 0.001;
    if (far <= 0.01)
        discard;
    vec3 direction = normalize(way);
    HazeLook from = look;
    from.height = overGround(look.height, direction, far);
    Air air = hazeBefore(direction, far, from);
    outLight = vec4(air.light, 0.0);
    outLeft = vec4(air.left, 1.0);
}
