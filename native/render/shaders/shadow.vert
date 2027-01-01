#version 460
#extension GL_GOOGLE_include_directive : require
#ifdef FIELD
#define THIS_CAR seen[gl_InstanceIndex]
#endif
#ifdef COPIES
#define THIS_COPY gl_InstanceIndex
#endif
#include "model.glsl"
#include "skin.glsl"

// What throws a shadow, as the sun sees it
layout(location = 0) in vec3 position;
layout(location = 2) in vec2 uv;
layout(location = 0) out vec2 outUv;

void main() {
    outUv = uv;
#ifdef FIELD
    if (shareOfPart() == 0.0) {
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }
#endif
    vec3 at = position;
    if (tyreOfPart() != kNoTyre)
        at = shapedTyre(shapeOfTyre(), position, vec3(0.0, 1.0, 0.0)).place;
    gl_Position = shadowDraw[cascade] * (placeNow() * vec4(at, 1.0));
}
