#version 460
#extension GL_GOOGLE_include_directive : require
#include "glass_water.glsl"

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
/// In the car's model
layout(location = 0) out vec3 outPlace;
layout(location = 1) out vec3 outNormal;

void main() {
    outPlace = position;
    outNormal = normal;
    gl_Position = toPicture * vec4(position, 1.0);
}
