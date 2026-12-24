#version 460
#extension GL_GOOGLE_include_directive : require
#include "model.glsl"
#include "skin.glsl"

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;
layout(location = 0) out vec3 outNormal;
layout(location = 1) out vec2 outUv;
layout(location = 2) out vec3 outPlace;

void main() {
    mat4 now = placeNow();
    // Directions on a surface keep at right angles to it even where the world matrix stretches it
    mat3 w = mat3(now);
    outNormal = mat3(cross(w[1], w[2]), cross(w[2], w[0]), cross(w[0], w[1])) * normal;
    outUv = uv;
    vec4 place = now * vec4(position, 1.0);
    outPlace = place.xyz;
    gl_Position = viewProjection * place;
}
