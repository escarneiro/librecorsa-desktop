// Where a vertex of model.vert or shadow.vert is, after model.glsl
#ifdef COPIES
mat4 placeNow() { return placeOfPart(); }
#else
// A vertex that follows bones: up to four, by how much
struct Skinned {
    uvec4 joints;
    vec4 weights;
};
layout(set = 0, binding = 4, std430) readonly buffer SkinnedVertices {
    Skinned skinned[];
};
// From each mesh as it was fitted to its bones, to the world with the bones where they are now
#ifndef FIELD
layout(set = 0, binding = 5, std430) readonly buffer Bones {
    mat4 bones[];
};
mat4 boneNow(uint bone) { return bones[bone]; }
#else
mat4 boneNow(uint bone) { return places[others[THIS_CAR].bones + bone]; }
#endif

mat4 placeNow() {
    if (firstBone == kNoBones)
        return placeOfPart();
    Skinned s = skinned[gl_VertexIndex + toSkinned];
    return boneNow(firstBone + s.joints.x) * s.weights.x + boneNow(firstBone + s.joints.y) * s.weights.y +
           boneNow(firstBone + s.joints.z) * s.weights.z + boneNow(firstBone + s.joints.w) * s.weights.w;
}
#endif
