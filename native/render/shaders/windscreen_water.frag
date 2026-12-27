#version 460
#extension GL_GOOGLE_include_directive : require
#define SHADES_WATER
#include "glass_water.glsl"

// The windscreen: its drops, the blades of a car whose model has none, and the film that the rubber leaves behind
layout(location = 0) in vec3 place;
layout(location = 1) in vec3 normal;

/// Half the rubber's width, and half the arm's (m)
const float RUBBER = 0.011;
const float ARM = 0.008;

float bladeCover(int i, vec2 p, float soft) {
    vec2 way = vec2(cos(bladeAt[i].z), sin(bladeAt[i].z));
    vec2 from = p - bladeAt[i].xy;
    float along = dot(from, way);
    float beside = way.x * from.y - way.y * from.x - bladeShape[i].z;
    float rubber = (1.0 - smoothstep(RUBBER - soft, RUBBER + soft, abs(beside))) * step(bladeShape[i].x, along) *
                   step(along, bladeShape[i].y);
    float reach = 0.6 * bladeShape[i].y;
    float share = clamp(along / max(0.01, reach), 0.0, 1.0);
    float arm = (1.0 - smoothstep(ARM - soft, ARM + soft, abs(beside + ARM * 1.6 * share))) * step(0.0, along) *
                step(along, reach);
    return max(rubber, arm);
}

/// It beads up again within a fraction of a second, in faint streaks along the blade's way
float bladeFilm(int i, vec2 p) {
    vec2 from = p - bladeAt[i].xy;
    float far = length(from);
    if (far < bladeShape[i].x || far > bladeShape[i].y)
        return 0.0;
    float angle = atan(from.y, from.x);
    if (angle < -1.5707963)
        angle += 6.2831853;
    angle -= asin(clamp(bladeShape[i].z / far, -1.0, 1.0));
    float stroke = bladeAt[i].z - bladeAt[i].w;
    float gone = (bladeAt[i].z - angle) * sign(stroke);
    if (gone <= 0.0 || gone > abs(stroke))
        return 0.0;
    float streak = 0.55 + 0.45 * fract(sin(floor(far * 160.0) * 91.7) * 43758.5);
    return exp(-gone / max(bladeShape[i].w, 0.05) / 0.2) * streak;
}

void main() {
    vec3 from = place - origin.xyz;
    vec2 share = (vec2(dot(from, acrossGlass.xyz), dot(from, upGlass.xyz)) - rect.xy) * rect.zw;
    vec2 p = share * extent.xy;
    float soft = max(fwidth(p.x), fwidth(p.y)) * 0.75;
    if (abs(dot(normalize(normal), outOfGlass.xyz)) < 0.5 || abs(dot(from, outOfGlass.xyz)) > 0.16 ||
        any(lessThan(share, vec2(0.0))) || any(greaterThan(share, vec2(1.0))))
        discard;
    float blade = 0.0;
    float film = 0.0;
    for (int i = 0; i < int(blades.x); i++) {
        if (blades.y > 0.5)
            blade = max(blade, bladeCover(i, p, soft));
        film = max(film, bladeFilm(i, p));
    }
    vec3 water = waterAt(share);
    if (water.x < 0.004 && blade < 0.01) {
        if (film < 0.05)
            discard;
        // What is behind is a touch smeared, with a faint sheen of the sky
        vec3 smeared = seenAt(directions.zw * 0.004 * film) * 0.96 + sky.rgb * 0.04;
        float alpha = film * 0.28;
        outColour = vec4(smeared * alpha, alpha);
        return;
    }
    vec4 drop = shadeDrop(water, directions.xy, directions.zw, 0.2, vec2(0.008, 0.045),
                          mix(0.25, 1.0, smoothstep(0.3, 0.6, share.y)), share);
    float alpha = max(drop.a, blade);
    if (alpha < 0.12)
        discard;
    outColour = vec4(mix(drop.rgb, vec3(0.012, 0.012, 0.013), blade) * alpha, alpha);
}
