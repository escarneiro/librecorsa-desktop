// What wear, heat and dirt do to a tyre's tread (the web's src/lib/render/tyre-look.ts). In the tyre's own space, so the
// marks roll with it.

struct TyreMarks {
    // 1 on a worn, hot tread, which has no sheen left and is dusty
    float matte;
    // What is left of its light
    float light;
    // Dirt and rubber that it picked up
    float speck;
};

const float WORN_ROUGHNESS = 0.96;
const float WORN_DUST = 0.18;
const vec3 PICKED_UP = vec3(0.05, 0.043, 0.035);
// Ridges per metre round the tyre and across it, and how much of the tread they cover at most
const vec2 GRAINING_RIDGES = vec2(70.0, 9.0);
const float GRAINING_COVER = 0.55;
const float GRAINING_DARK = 0.3;
// Per metre, one in some of the cells
const float BLISTER_CELLS = 30.0;
const float BLISTER_SHARE = 0.5;
const float BLISTER_RADIUS = 0.32;
const float BLISTER_DARK = 0.45;
const float SPECK_CELLS = 220.0;
const float SPECK_SHARE = 0.3;
const float SPECK_RADIUS = 0.32;
// The marks go where a pixel covers this much of the tread (m)
const vec2 MARKS_GO = vec2(0.006, 0.016);

float tyreHash(vec2 p) {
    p = fract(p * vec2(123.34, 456.21));
    p += dot(p, p + 45.32);
    return fract(p.x * p.y);
}

float tyreNoise(vec2 p) {
    vec2 i = floor(p);
    vec2 u = fract(p);
    u = u * u * (3.0 - 2.0 * u);
    return mix(mix(tyreHash(i), tyreHash(i + vec2(1.0, 0.0)), u.x),
               mix(tyreHash(i + vec2(0.0, 1.0)), tyreHash(i + vec2(1.0, 1.0)), u.x), u.y);
}

/// @param look worn, hot, grained and blistered, 0 to 1 each
/// @param fit the tyre's radius and half its tread's width (m), and how much dirt it picked up
/// @param pixel how much of the tyre a pixel covers (m)
TyreMarks tyreMarks(vec4 look, vec3 fit, vec3 at, float pixel) {
    float tread = smoothstep(0.86 * fit.x, 0.92 * fit.x, length(at.yz)) *
                  (1.0 - smoothstep(0.86 * fit.y, 0.98 * fit.y, abs(at.x)));
    TyreMarks marks = TyreMarks(clamp(0.8 * look.x + 0.5 * look.y, 0.0, 1.0) * tread, 1.0, 0.0);
    float near = tread * (1.0 - smoothstep(MARKS_GO.x, MARKS_GO.y, pixel));
    if (near <= 0.0)
        return marks;
    // Round the tyre and across it
    vec2 place = vec2(atan(at.z, at.y) * fit.x, at.x);

    float edge = 1.0 - GRAINING_COVER * look.z;
    float grain = smoothstep(edge, edge + 0.05, tyreNoise(place * GRAINING_RIDGES)) * step(0.02, look.z);

    vec2 cell = floor(place * BLISTER_CELLS);
    float has = step(tyreHash(cell + 7.1), BLISTER_SHARE * look.w);
    vec2 middle = vec2(tyreHash(cell + 1.3), tyreHash(cell + 4.7)) * 0.4 + 0.3;
    float away = length(fract(place * BLISTER_CELLS) - middle) / BLISTER_RADIUS;
    float pit = has * (1.0 - smoothstep(0.55, 1.0, away));
    float lip = has * smoothstep(0.7, 1.0, away) * (1.0 - smoothstep(1.0, 1.25, away));
    marks.light = 1.0 - near * (GRAINING_DARK * grain + BLISTER_DARK * pit - 0.25 * lip);

    cell = floor(place * SPECK_CELLS);
    middle = vec2(tyreHash(cell + 2.9), tyreHash(cell + 8.3)) * 0.4 + 0.3;
    marks.speck = near * step(tyreHash(cell), SPECK_SHARE * fit.z) *
                  (1.0 - smoothstep(0.6 * SPECK_RADIUS, SPECK_RADIUS, length(fract(place * SPECK_CELLS) - middle)));
    return marks;
}
