#version 460
#extension GL_GOOGLE_include_directive : require
#include "model.glsl"

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;
layout(location = 0) out vec3 outNormal;
layout(location = 1) out vec2 outUv;
layout(location = 2) out vec3 outPlace;

// A vertex that follows bones: up to four, by how much
struct Skinned {
    uvec4 joints;
    vec4 weights;
};
layout(set = 0, binding = 4, std430) readonly buffer SkinnedVertices {
    Skinned skinned[];
};
// From each mesh as it was fitted to its bones, to the world with the bones where they are now
layout(set = 0, binding = 5, std430) readonly buffer Bones {
    mat4 bones[];
};

mat4 placeNow() {
    if (firstBone == kNoBones)
        return world;
    Skinned s = skinned[gl_VertexIndex + toSkinned];
    return bones[firstBone + s.joints.x] * s.weights.x + bones[firstBone + s.joints.y] * s.weights.y +
           bones[firstBone + s.joints.z] * s.weights.z + bones[firstBone + s.joints.w] * s.weights.w;
}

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
