// Ground seen from nearby, laid in the world at its real size: the web's src/lib/render/surface-detail.ts and
// ground-detail.ts. So that no copy of a map can be told from the next, it is read twice, moved and turned by chance from
// one patch of ground to another, and the two are blended.

/// A pixel that covers more of a map than this (in copies of it) fades it out, against bands at a slant
const vec2 DETAIL_FADES = vec2(0.02, 0.06);
/// And so does a blur longer than this
const vec2 BLUR_FADES = vec2(0.25, 1.0);
/// The ground's closer picture: how strongly it changes the photo of the site, how far it is seen (m), and how much a
/// ground like it reflects
const float CLOSER_STRENGTH = 0.55;
const vec2 CLOSER_FADES = vec2(30.0, 160.0);
const float CLOSER_REFLECTION = 0.25;

vec2 chance2(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * vec3(0.1031, 0.1030, 0.0973));
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.xx + p3.yz) * p3.zy);
}

float smoothChance(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(chance2(i).x, chance2(i + vec2(1.0, 0.0)).x, u.x),
               mix(chance2(i + vec2(0.0, 1.0)).x, chance2(i + vec2(1.0, 1.0)).x, u.x), u.y);
}

/// A quarter turn or more, by chance
mat2 turnOf(float patchNumber) {
    float q = floor(chance2(vec2(patchNumber, 17.0)).x * 4.0);
    vec2 cs = q < 0.5 ? vec2(1.0, 0.0) : q < 1.5 ? vec2(0.0, 1.0) : q < 2.5 ? vec2(-1.0, 0.0) : vec2(0.0, -1.0);
    return mat2(cs.x, cs.y, -cs.y, cs.x);
}

vec2 moveOf(float patchNumber) {
    return chance2(vec2(patchNumber, 3.7)) * 8.0;
}

/// The number of the first of the two patches here, and the share of the second
vec2 patchesAt(vec2 at) {
    float l = smoothChance(at * 0.8) * 8.0;
    return vec2(floor(l), smoothstep(0.25, 0.75, fract(l)));
}

/// What blending two maps by this share takes of their contrast, given back
float contrast(float share) {
    return inversesqrt((1.0 - share) * (1.0 - share) + share * share);
}

/// @param at in copies of the map; stepX and stepY how it changes over the picture
/// @return the slopes along the map, and how much rougher than its average it is (-0.5 to 0.5)
vec3 detailTap(sampler2D map, vec2 at, vec2 stepX, vec2 stepY, float patchNumber) {
    mat2 turn = turnOf(patchNumber);
    vec3 t = textureGrad(map, turn * at + moveOf(patchNumber), turn * stepX, turn * stepY).xyz - 0.5;
    // The slopes turned back
    return vec3((t.xy * 2.0) * turn, t.z);
}

vec3 detailAt(sampler2D map, vec2 at, vec2 stepX, vec2 stepY) {
    vec2 patches = patchesAt(at);
    return mix(detailTap(map, at, stepX, stepY, patches.x), detailTap(map, at, stepX, stepY, patches.x + 1.0), patches.y) *
           contrast(patches.y);
}

/// The blur along the camera's way, given to the step closer to it, which the texture is then averaged over
void stretchAlong(vec2 way, inout vec2 stepX, inout vec2 stepY) {
    float alongX = dot(stepX, way);
    float alongY = dot(stepY, way);
    if (abs(alongX) >= abs(alongY))
        stepX += alongX < 0.0 ? -way : way;
    else
        stepY += alongY < 0.0 ? -way : way;
}

/// How strongly a map is seen, from the distance and from how much of it a pixel covers
/// @param blur of the ground, in copies of the map
float detailShown(float far, vec2 fades, vec2 blur, inout vec2 stepX, inout vec2 stepY) {
    float shown = (1.0 - smoothstep(fades.x, fades.y, far)) *
                  (1.0 - smoothstep(DETAIL_FADES.x, DETAIL_FADES.y, max(length(stepX), length(stepY))));
    if (shown > 0.0 && blur != vec2(0.0)) {
        stretchAlong(blur, stepX, stepY);
        shown *= 1.0 - smoothstep(BLUR_FADES.x, BLUR_FADES.y, length(blur));
    }
    return shown;
}

/// What a ground's closer picture makes of the colour of its photo
/// @param closer its average colour, and how wide it is
/// @param whole whether it is read by chance patches, or plainly
vec3 closerGround(sampler2D map, vec4 closer, vec2 ground, float far, vec2 blur, bool whole) {
    vec2 at = ground / closer.w;
    vec2 stepX = dFdx(at);
    vec2 stepY = dFdy(at);
    vec3 wide = texture(map, ground / (closer.w * 5.37) + 0.31).rgb;
    float shown = 1.0 - smoothstep(CLOSER_FADES.x, CLOSER_FADES.y, far);
    if (shown <= 0.0)
        return vec3(1.0);
    if (blur != vec2(0.0)) {
        stretchAlong(blur / closer.w, stepX, stepY);
        shown *= 1.0 - smoothstep(BLUR_FADES.x, BLUR_FADES.y, length(blur / closer.w));
    }
    vec3 near;
    if (whole) {
        vec2 patches = patchesAt(at);
        mat2 a = turnOf(patches.x);
        mat2 b = turnOf(patches.x + 1.0);
        vec3 first = textureGrad(map, a * at + moveOf(patches.x), a * stepX, a * stepY).rgb / closer.rgb - 1.0;
        vec3 second = textureGrad(map, b * at + moveOf(patches.x + 1.0), b * stepX, b * stepY).rgb / closer.rgb - 1.0;
        near = closer.rgb * (1.0 + mix(first, second, patches.y) * contrast(patches.y));
    } else {
        near = textureGrad(map, at, stepX, stepY).rgb;
    }
    vec3 change = clamp((near * 0.65 + wide * 0.35) / closer.rgb, 0.0, 2.5);
    return mix(vec3(1.0), change, CLOSER_STRENGTH * shown);
}
