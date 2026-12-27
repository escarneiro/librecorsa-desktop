// atmosphere.bin on the card (atmosphere.hpp), and what is worked out with it
layout(set = 0, binding = 0) uniform sampler2D transmittanceTable;
layout(set = 0, binding = 1) uniform sampler2D irradianceTable;
layout(set = 0, binding = 2) uniform sampler3D scatteringTable;

vec3 transmittanceAt(vec2 at) {
    return textureLod(transmittanceTable, at, 0.0).rgb;
}

vec3 irradianceAt(vec2 at) {
    return textureLod(irradianceTable, at, 0.0).rgb;
}

vec4 scatteringAt(vec3 at) {
    return textureLod(scatteringTable, at, 0.0);
}

#include "atmosphere.glsl"
