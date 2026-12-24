#version 460
#extension GL_GOOGLE_include_directive : require
#include "sky.glsl"

layout(push_constant) uniform View {
    // The camera's axes; the first two as long as from the picture's middle to its edge, one metre away. `right` also
    // has 1 with the sun itself, 0 with only the glow around it.
    vec4 right;
    vec4 up;
    vec4 back;
    SkyLook look;
};
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 outColour;

void main() {
    vec3 direction = normalize(at.x * right.xyz - at.y * up.xyz - back.xyz);
    outColour = vec4(skyLight(direction, look, right.w, length(fwidth(direction))), 1.0);
}
