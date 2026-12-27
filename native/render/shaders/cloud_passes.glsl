// What the clouds' compute shaders share (cloud_view.hpp)
#include "atmosphere_tables.glsl"
#include "cloud_field.glsl"

layout(set = 0, binding = 3) uniform sampler3D shapes;
layout(set = 0, binding = 4) uniform sampler3D details;
layout(set = 0, binding = 5) uniform sampler2D cellPattern;
layout(set = 0, binding = 6) uniform sampler2D chances;

struct CloudEye {
    // From the eye to what each point of the picture shows, as in haze.frag
    vec4 right; // w: the nearest distance (m)
    vec4 up; // w: how far the sky counts as, where there are no clouds (m)
    vec4 back;
    vec4 at; // w: 1 if it is in use, for the last frame's
};
layout(set = 0, binding = 7, std140) uniform Clouds {
    CloudField field;
    CloudCare eyeCare;
    CloudCare sunCare;
    CloudMaps sunMaps;
    CloudMaps sunMapsBefore; // Of the last frame; right.w: 0 if there was none
    CloudEye eye;
    CloudEye eyeBefore;
    ivec4 size; // Of the clouds' picture, and of a quarter of it
    ivec4 turn; // The pixel of each 4 x 4 that this frame finds, and the frame's number among 64
};

const int MAP = 256;
const float MAPS = 3.0;
/// What a half float can hold
const float FARTHEST = 65504.0;

vec4 cellsAt(vec2 at, float blur) {
    return textureLod(cellPattern, at, blur);
}
float shapeAt(vec3 at) {
    return textureLod(shapes, at, 0.0).r;
}
float detailAt(vec3 at) {
    return textureLod(details, at, 0.0).r;
}

/// A number from 0 to 1 for a pixel in this frame, spread evenly over its neighbours and the frames
float chanceAt(ivec2 pixel) {
    float even = texelFetch(chances, pixel & 127, 0).r * 255.0;
    return floor(fract((even + 0.5) / 256.0 + float(turn.z) * 0.6180339887498949) * 256.0) / 255.0;
}

/// A place in one of the maps from the sun, which lie one under the other in their picture
vec2 inMaps(vec2 at, int which) {
    const float edge = 0.5 / float(MAP);
    return vec2(clamp(at.x, edge, 1.0 - edge), (clamp(at.y, edge, 1.0 - edge) + float(which)) / MAPS);
}
