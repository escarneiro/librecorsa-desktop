#version 460
#extension GL_GOOGLE_include_directive : require
#include "atmosphere_tables.glsl"
#include "air.glsl"
#include "night_sky.glsl"

layout(push_constant) uniform View {
    // The camera's axes; the first two as long as from the picture's middle to its edge, one metre away
    vec4 right;
    vec4 up;
    vec4 back;
    AirLook look;
};
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 outColour;

void main() {
    vec3 direction = normalize(at.x * right.xyz - at.y * up.xyz - back.xyz);
    float pixel = length(dFdx(direction) + dFdy(direction));
    vec3 light = dayLight(direction, look);
    if (look.sunDisc > 0.0 && !meetsGround(look.height, direction.y)) {
        float away = length(direction - look.toSun.xyz);
        float disc = 1.0 - smoothstep(SUN_RADIUS - pixel, SUN_RADIUS, away);
        if (disc > 0.0)
            light += leftFromTop(look.height, direction.y) * SUNLIGHT * SUN_SEEN *
                     (ONE_OVER_PI / (SUN_RADIUS * SUN_RADIUS) * disc * look.sunDisc * look.toSun.w);
    }
    light += nightGlow(direction) * look.night;
    if (look.stars > 0.002)
        light += starLight(direction, pixel) * look.stars;
    outColour = vec4(min(light, vec3(MOST)), 1.0);
}
