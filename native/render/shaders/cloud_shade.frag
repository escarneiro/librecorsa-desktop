#version 460
#extension GL_GOOGLE_include_directive : require

// The clouds' shadows on all that the scene shows, laid over it as black (three-atmosphere's aerialPerspectiveEffect)

#include "cloud_passes.glsl"
layout(set = 0, binding = 8) uniform sampler2D depths; // Nearest / distance; 0 for the sky
layout(set = 0, binding = 12) uniform sampler2D settledMaps;
layout(push_constant) uniform Shade {
    float strength; // 0 to 1
    float pixels; // That something 1 m tall takes up, 1 m away
};
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 outColour;

#define care eyeCare
vec4 sunMapAt(vec2 at, int which) {
    return textureLod(settledMaps, inMaps(at, which), 0.0);
}
#include "clouds.glsl"

const int SAMPLES = 4;
/// Of the nearest map's pixels, where one of them covers many of the picture's
const float SOFT = 4.0;

void main() {
    float depth = texelFetch(depths, ivec2(gl_FragCoord.xy), 0).r;
    if (depth <= 0.0)
        discard;
    vec3 way = at.x * eye.right.xyz - at.y * eye.up.xyz - eye.back.xyz;
    float ahead = eye.right.w / depth;
    vec3 place = eye.at.xyz + way * ahead;
    float covers = 2.0 * sunMaps.maps[0].place.z / float(MAP) * pixels / ahead;
    float chance = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
    float thick =
        cloudToSun(place, heightOf(place), 0.0, SOFT * share(covers, 10.0, 50.0), SAMPLES, chance, chance * TWO_PI);
    outColour = vec4(vec3(0.0), strength * (1.0 - exp(-thick)));
}
