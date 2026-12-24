#version 460
#extension GL_GOOGLE_include_directive : require
#include "model.glsl"
#include "skin.glsl"

// What throws a shadow, as the sun sees it
layout(location = 0) in vec3 position;
layout(location = 2) in vec2 uv;
layout(location = 0) out vec2 outUv;

void main() {
    outUv = uv;
    vec3 at = position;
    if (tyre != kNoTyre)
        at = shapedTyre(tyres[tyre], position, vec3(0.0, 1.0, 0.0)).place;
    gl_Position = shadowDraw[cascade] * (placeNow() * vec4(at, 1.0));
}
