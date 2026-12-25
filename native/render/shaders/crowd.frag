#version 460
#extension GL_GOOGLE_include_directive : require
#include "model.glsl"
#include "sun_shadow.glsl"

// Someone in the stands: cloth and skin alike, in the light that model.frag gives a rough surface
layout(set = 0, binding = 2) uniform samplerCube surroundings;  // Environment::surroundings
layout(set = 0, binding = 3) uniform sampler2D reflectionTable; // Environment::reflectionTable
layout(location = 0) in vec3 normal;
layout(location = 1) in vec3 place;
layout(location = 2) flat in vec3 colour;
layout(location = 3) flat in float flash;
layout(location = 0) out vec4 outColour;

const float PI = 3.141592653589793;
#include "lighting.glsl"

const float ROUGHNESS = 0.85;
const vec3 REFLECTION = vec3(0.04);
const vec3 FLASH = vec3(40.0, 38.0, 35.0);

void main() {
    vec3 n = normalize(normal);
    vec3 toEye = normalize(eye.xyz - place);
    float into = dot(back.xyz, eye.xyz - place);
    vec2 table = texture(reflectionTable, vec2(ROUGHNESS, clamp(dot(n, toEye), 0.0, 1.0))).rg;
    Scattered s = scatter(table, REFLECTION, 1.0);
    vec3 matt = colour / PI;

    // The sun, and then the headlamps
    vec3 light = vec3(0.0);
    for (int i = 0; i < 3; i++) {
        vec3 toLight = daylight.toSun.xyz;
        vec3 lightHere = daylight.sun.rgb;
        if (i > 0) {
            Headlamp lamp = headlamps[i - 1];
            if (lamp.at.w == 0.0)
                break;
            toLight = lamp.at.xyz - place;
            float way = length(toLight);
            if (way >= lamp.at.w)
                continue;
            lightHere = lamp.light.rgb * headlampShare(lamp, toLight, way);
            toLight /= way;
        }
        float nl = clamp(dot(n, toLight), 0.0, 1.0);
        if (nl == 0.0 || lightHere == vec3(0.0))
            continue;
        if (i == 0)
            lightHere *= sunLight(place, n, into);
        float halfCosine = clamp(dot(toEye, normalize(toLight + toEye)), 0.0, 1.0);
        light += nl * lightHere *
                 (matt * (1.0 - fresnel(REFLECTION, 1.0, halfCosine)) +
                  highlight(n, toEye, toLight, REFLECTION, 1.0, ROUGHNESS) *
                      (1.0 + REFLECTION * (1.0 / (table.x + table.y) - 1.0)));
    }

    // Everything else around
    vec3 around = textureLod(surroundings, n, float(textureQueryLevels(surroundings) - 1)).rgb * daylight.surroundings;
    vec3 fill = mix(daylight.fromBelow.rgb, daylight.fromAbove.rgb, 0.5 * n.y + 0.5);
    light += matt * (1.0 - s.once - s.more) * (fill + around * PI);
    light += reflected(n, toEye, ROUGHNESS) * daylight.surroundings * s.once + around * s.more;
    light += flash * FLASH;

    float hazy = into * daylight.haze.a;
    outColour = vec4(mix(daylight.haze.rgb, light, exp(-hazy * hazy)), 1.0);
}
