// What the water on the driver's glass shows (src/lib/render/windscreen-water.ts)
#include "glass_drop.glsl"

layout(set = 0, binding = 0) uniform Look { // GlassWaterLook
    mat4 toPicture;
    vec4 origin;
    vec4 acrossGlass;
    vec4 upGlass;
    vec4 outOfGlass;
    vec4 rect;
    vec4 extent;
    vec4 directions;
    vec4 sideDirections;
    vec4 mapToScreen;
    vec4 screenToMap;
    vec4 sides;
    vec4 sky;
    vec4 bladeAt[4];
    vec4 bladeShape[4];
    vec4 blades;
};

#ifdef SHADES_WATER
layout(set = 0, binding = 1) uniform sampler2D waterMap;
/// The picture without the water, and smaller
layout(set = 0, binding = 2) uniform sampler2D behind;
layout(location = 0) out vec4 outColour;

/// Height (x), slope across (y) and up (z) of the water there
vec3 waterAt(vec2 share) {
    vec3 water = textureLod(waterMap, share, 0.0).rgb;
    return vec3(water.r, (water.gb - 0.5) * SLOPES);
}

/// What is behind the glass, this share of the screen away: to the right and up
vec3 seenAt(vec2 away) {
    vec2 at = gl_FragCoord.xy / extent.zw + vec2(away.x, -away.y);
    return textureLod(behind, clamp(at, vec2(0.001), vec2(0.999)), 0.0).rgb;
}

/// Shortened so as to stay on the windscreen: a drop shows the world outside, not the cabin round the glass. The roof's
/// edge hides the top of it from the driver.
vec2 keptOnGlass(vec2 away, vec2 share) {
    if (sky.w < 0.5)
        return away;
    vec2 there = clamp(share + mat2(screenToMap.xy, screenToMap.zw) * away, vec2(0.04, 0.0), vec2(0.96, 0.85));
    return mat2(mapToScreen.xy, mapToScreen.zw) * (there - share);
}

/// What is seen through a drop: turned round, with a thin dark rim, bright below and with a glint
/// @param across, up the glass's own directions on the screen
/// @param edges the heights between which it begins to cover what is behind
/// @param down how much of the way it bends downwards, where the dashboard is
/// @param share where on the windscreen
vec4 shadeDrop(vec3 water, vec2 across, vec2 up, float refracts, vec2 edges, float down, vec2 share) {
    vec3 n = normalize(vec3(-water.yz, 1.0));
    vec2 away = (across * -n.x + up * -n.y) * refracts * clamp(water.x * 2.8, 0.45, 1.0);
    away.y = away.y < 0.0 ? away.y * down : away.y;
    vec3 seen = seenAt(keptOnGlass(away, share));
    vec3 above = seenAt(keptOnGlass(up * refracts * 1.6, share));
    float slope = clamp(length(n.xy), 0.0, 1.0);
    vec3 light = max(above, sky.rgb * 1.35);
    float below = pow(clamp(-n.y * 1.18 + 0.12, 0.0, 1.0), 2.4) * smoothstep(0.18, 0.65, slope);
    float rim = pow(1.0 - clamp(n.z, 0.0, 1.0), 3.0);
    float glint = 1.35 * pow(clamp(dot(n, normalize(vec3(0.22, 0.64, 0.74))), 0.0, 1.0), 64.0) +
                  0.2 * pow(clamp(dot(n, normalize(vec3(-0.35, 0.55, 0.76))), 0.0, 1.0), 18.0);
    vec3 colour = mix(seen * (0.98 - 0.34 * smoothstep(0.62, 0.92, slope)), light, 0.54 * below);
    return vec4(colour + light * (0.32 * rim + glint), smoothstep(edges.x, edges.y, water.x));
}
#endif
