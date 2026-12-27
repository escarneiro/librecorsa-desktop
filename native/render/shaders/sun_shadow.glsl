// How much of the sun reaches a place, after model.glsl. As Three.js's cascaded sun shadow (MIT, three.js authors) and the
// web version's soft edge for it (src/lib/render/soft-sun-shadow.ts): an edge gets wider the farther away what throws the
// shadow is, as the sun isn't a point.
layout(set = 0, binding = 6) uniform sampler2DShadow sunShadowMap;

/// Moves what is asked for off its own surface, towards the sun (in depth) and outwards (m)
const float SHADOW_BIAS = 0.0004;
const float SHADOW_NORMAL_BIAS = 0.04;
/// How far around a pixel to look for what throws a shadow (pixels of the map)
const float SHADOW_SEARCH = 6.0;
/// What still throws one from this much nearer the sun (m) is at least that far away...
const vec3 SHADOW_PROBES = vec3(0.6, 3.0, 12.0);
/// ...so that it is about this far: below the first, between two, and beyond the last
const vec4 SHADOW_BANDS = vec4(0.3, 1.6, 6.5, 22.0);
/// The sun's width as seen from here, a little more than the real one's: the tangent of 0.53 x 2.2 degrees
const float SUN_WIDTH = 0.0204;

/// One of `count` places spread evenly over a disc, turned by `phi`
vec2 onDisc(int i, int count, float phi) {
    float r = sqrt((float(i) + 0.5) / float(count));
    float angle = float(i) * 2.399963229728653 + phi;
    return vec2(cos(angle), sin(angle)) * r;
}

float litAt(vec2 at, float depth) {
    return textureLod(sunShadowMap, vec3(at, depth), 0.0);
}

/// @param map which of the two, that lie beside each other in the picture
float cascadeLight(mat4 look, vec3 place, int map) {
    vec3 at = (look * vec4(place, 1.0)).xyz;
    at.z += SHADOW_BIAS;
    // The maps are made for what the scene's own camera sees. A mirror's and the car's reflections see what is behind
    // that too: beside a map or beyond its end, where nothing is known to be in the shadow
    float across = at.x * 2.0 - float(map);
    if (any(lessThan(vec3(across, at.yz), vec3(0.0))) || any(greaterThan(vec3(across, at.yz), vec3(1.0))))
        return 1.0;
    float side = float(textureSize(sunShadowMap, 0).y);
    // Turned at random from pixel to pixel, so that few places looked at don't show as bands. Three.js divides by the size
    // of one map across the picture of both too, which makes the disc twice as wide across as it is high
    float phi = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) * 6.283185307179586;
    if (shadowEdge.y == 0.0) {
        float lit = 0.0;
        for (int i = 0; i < 5; i++)
            lit += litAt(at.xy + onDisc(i, 5, phi) * shadowEdge.x / side, at.z);
        return lit * 0.2;
    }
    float perMetre = length(vec3(look[0][0], look[1][0], look[2][0]));
    float depthPerMetre = length(vec3(look[0][2], look[1][2], look[2][2]));
    vec2 search[4];
    vec4 dark = vec4(0.0);
    for (int i = 0; i < 4; i++) {
        search[i] = at.xy + onDisc(i, 4, phi) * SHADOW_SEARCH / side;
        dark.x += 1.0 - litAt(search[i], at.z);
    }
    if (dark.x < 1e-3)
        return 1.0;
    vec3 probes = at.z + depthPerMetre * SHADOW_PROBES;
    for (int i = 0; i < 4; i++)
        dark.yzw += 1.0 - vec3(litAt(search[i], probes.x), litAt(search[i], probes.y), litAt(search[i], probes.z));
    float away = dot(SHADOW_BANDS, vec4(dark.xyz - dark.yzw, dark.w)) / dark.x;
    float radius = clamp(0.5 * away * SUN_WIDTH * perMetre * side, 1.0, shadowEdge.x);
    float lit = 0.0;
    for (int i = 0; i < 8; i++)
        lit += litAt(at.xy + onDisc(i, 8, phi) * radius / side, at.z);
    return lit * 0.125;
}

/// 1 in the sun, 0 in the shadow
/// @param outwards at right angles to the surface, one metre long
/// @param into how far into the picture the place is
float sunLight(vec3 place, vec3 outwards, float into) {
    if (shadowEdge.x == 0.0)
        return 1.0;
    vec3 off = place + outwards * SHADOW_NORMAL_BIAS;
    float lit = 1.0;
    for (int i = 1; i >= 0; i--) {
        vec4 depths = shadowDepths[i];
        if (into >= depths.x && into < depths.y)
            lit = mix(cascadeLight(shadowLook[i], off, i), lit, smoothstep(depths.z, depths.y, into));
    }
    return lit;
}
