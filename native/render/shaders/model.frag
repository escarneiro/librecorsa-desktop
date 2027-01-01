#version 460
#extension GL_GOOGLE_include_directive : require
#ifdef FIELD
layout(location = 5) flat in uint thisCar;
#define THIS_CAR thisCar
#endif
#ifdef COPIES
// Its place is the vertices' matter
#define THIS_COPY 0
#endif
#include "model.glsl"
#include "tyre_look.glsl"
#include "sun_shadow.glsl"

// glTF's materials, in the light of the sun and of everything around. The formulas are those of Three.js's
// MeshPhysicalMaterial (MIT, three.js authors), so that cars look as in the web version, along with its smoothing of
// highlights (src/lib/render/specular-aa.ts).

// Whether any of the model's materials has a car's finishes, or pictures that only cars have. A circuit covers most of
// the screen, and its pixels don't pay for any of it: its shader is built without.
layout(constant_id = 0) const bool FINISHES = true;
// Whether there is water on the road or the car. Dry ones don't pay for it either.
layout(constant_id = 1) const bool WET = true;

layout(set = 0, binding = 2) uniform samplerCube surroundings;  // Environment::surroundings
layout(set = 0, binding = 3) uniform sampler2D reflectionTable; // Environment::reflectionTable
layout(set = 0, binding = 7) uniform sampler2D rubberLine;      // RoadSurface::descriptors, these three
layout(set = 0, binding = 8) uniform sampler2D roadIndex;
layout(set = 0, binding = 9) uniform sampler2D roadMarks;
layout(set = 0, binding = 10) uniform samplerCube carSurroundings; // CarReflections::reflected
layout(set = 1, binding = 0) uniform sampler2D baseColour;
layout(set = 1, binding = 1) uniform sampler2D metallicRoughness;
layout(set = 1, binding = 2) uniform sampler2D normalMap;
layout(set = 1, binding = 3) uniform sampler2D occlusionMap;
layout(set = 1, binding = 4) uniform sampler2D emissiveMap;
layout(set = 1, binding = 5) uniform sampler2D specularMap;
layout(set = 1, binding = 6) uniform sampler2D clearcoatMap;
layout(set = 1, binding = 7) uniform sampler2D surfaceDetail;   // SurfaceMaps
layout(location = 0) in vec3 normal;
layout(location = 1) in vec2 uv;
layout(location = 2) in vec3 place;
layout(location = 3) in float there; // Less than 1 for a cable drawn wider than it is
layout(location = 4) in vec3 atPart; // In the part's own space, but in metres
#ifdef COLOURS
layout(location = 6) in vec4 tint;
#endif
#ifdef COPIES
layout(location = 7) in float shown; // How much of it its level draws
#endif
layout(location = 0) out vec4 outColour;

const float PI = 3.141592653589793;
#include "car_surface.glsl"
#include "ground_detail.glsl"
#include "lighting.glsl"
#include "road.glsl"
#include "wet.glsl"
#include "livery.glsl"

/// A non-metal's reflection seen squarely, as glass and lacquer have it
const float PLAIN_REFLECTION = 0.04;
/// Leaves' reflections against those of other things (src/lib/render/leaf-shading.ts), and how much each halving of
/// their texture adds to its alpha: halving evens out the holes, and a far crown would fall under the cut and vanish
const float LEAF_REFLECTION = 0.2;
const float LEAF_ALPHA = 0.6;

/// How much of a body's baked shading the sun's light takes: its shadows are too coarse for the gaps in a wing
const float BAKED_DIRECT = 0.35;

/// Where each pixel has one sample, a fence whose texture is this many halvings away turns from strands into a veil, and
/// the veil's least alpha (alpha-coverage.ts): strands thinner than a pixel would break into crawling dots
const float VEIL_BEGINS = 0.75;
const float VEIL_WHOLE = 2.0;
const float LEAST_VEIL = 0.03;

/// Where a picture that lies its own way is read
vec2 laid(vec4 rows, vec2 plus) {
    return vec2(dot(rows.xy, uv), dot(rows.zw, uv)) + plus;
}

/// How often the colour texture's size is halved here
float halvings() {
    vec2 texels = vec2(textureSize(baseColour, 0));
    vec2 stepX = dFdx(uv) * texels;
    vec2 stepY = dFdy(uv) * texels;
    return 0.5 * log2(max(max(dot(stepX, stepX), dot(stepY, stepY)), 1e-8));
}

#ifdef COPIES
/// How much of a card is left as it turns its edge to the eye: its leaves would smear into long strokes (EDGE_FADE)
float turnedToEye() {
    vec2 texels = vec2(textureSize(baseColour, 0));
    vec2 stepX = dFdx(uv) * texels;
    vec2 stepY = dFdy(uv) * texels;
    float facing = abs(stepX.x * stepY.y - stepX.y * stepY.x) / max(max(dot(stepX, stepX), dot(stepY, stepY)), 1e-8);
    return smoothstep(0.12, 0.42, facing);
}
#endif

/// The same on metal brushed along `t`
vec3 brushedHighlight(vec3 n, vec3 t, vec3 b, vec3 toEye, vec3 toSun, vec3 f0, float f90, float roughness) {
    float alphaB = square(max(roughness, SMOOTHEST));
    float alphaT = max(mix(square(roughness), 1.0, square(BRUSHED)), alphaB);
    vec3 halfway = normalize(toSun + toEye);
    float nl = clamp(dot(n, toSun), 0.0, 1.0);
    float nv = clamp(dot(n, toEye), 0.0, 1.0);
    float nh = clamp(dot(n, halfway), 0.0, 1.0);
    float vh = clamp(dot(toEye, halfway), 0.0, 1.0);
    float visible = 0.5 / max(nl * length(vec3(alphaT * dot(t, toEye), alphaB * dot(b, toEye), nv)) +
                                  nv * length(vec3(alphaT * dot(t, toSun), alphaB * dot(b, toSun), nl)),
                              1e-6);
    float both = alphaT * alphaB;
    vec3 v = vec3(alphaB * dot(t, halfway), alphaT * dot(b, halfway), both * nh);
    float spread = both * square(both / dot(v, v)) / PI;
    return fresnel(f0, f90, vh) * visible * spread;
}

/// Rougher where the surface turns within a pixel, or highlights would flicker
/// @param turn how fast the surface turns
/// @param bumpsX, bumpsY how fast the normal map's bumps do
float smoothed(float roughness, float turn, vec3 bumpsX, vec3 bumpsY) {
    float alpha = square(min(max(roughness, SMOOTHEST) + turn, 1.0));
    float bumps = min(dot(bumpsX, bumpsX) + dot(bumpsY, bumpsY), 0.18 * PI) / PI;
    return sqrt(sqrt(min(square(alpha) + bumps, 1.0)));
}

void main() {
    Material m = materials[material];
    vec4 colour = texture(baseColour, uv);
    // How much of the sky a car's own body leaves here (vertex-occlusion.ts), and what the sun loses by it
    float baked = 1.0;
    float painted = colour.a;
    colour *= m.baseColour;
#ifdef COLOURS
    if (m.occlusionStrength < 0.0)
        baked = clamp(tint.a, 0.0, 1.0);
    else
        colour *= tint;
#endif
    colour.a *= there;
    bool projected = FINISHES && (coat.kind.x == 1.0 || coat.kind.x == 3.0);
    bool mapped = FINISHES && coat.kind.x == 2.0;
    vec3 inCar = vec3(0.0);
    float carbon = 0.0;
    if (projected) {
        inCar = normalize(transpose(mat3(placeOfPart())) * normal);
        vec4 paint = coat.kind.x == 3.0 ? laidOnFormula(baseColour, atPart, inCar) : laidOn(baseColour, atPart, inCar);
        colour.rgb = paint.rgb;
        carbon = paint.a;
    }
    vec3 metalRough = texture(metallicRoughness, FINISHES && !mapped ? laid(m.metalRoughAt, m.plus.xy) : uv).rgb;
    if (FINISHES && !mapped)
        metalRough.gb = mix(vec2(1.0), metalRough.gb, m.shows.yz);
    vec3 bump = texture(normalMap, FINISHES ? laid(m.bumpAt, m.coatPlus.zw) : uv).xyz * 2.0 - 1.0;
    float occlusion = baked * (1.0 + max(m.occlusionStrength, 0.0) * (texture(occlusionMap, uv).r - 1.0));
    uint glows = glowsOfPart();
    vec3 glowing = glows == 0 ? m.emissive.rgb : glowOfPart();
    if (glows < 3 && m.closer.w == 0.0)
        glowing *= glows == 2 ? texture(baseColour, uv).rgb : texture(emissiveMap, uv).rgb;
    float face = gl_FrontFacing ? 1.0 : -1.0;
    // A leaf's normal is its crown's: turned round for its back, the two sides would be light and dark
    vec3 outwards = normalize(normal);
    vec3 surface = m.leaf > 0.0 ? outwards : outwards * face;

    // The directions in which the texture runs, from how it changes over the picture. There y points down here and up
    // in Three.js.
    vec3 placeX = dFdx(place);
    vec3 placeY = -dFdy(place);
    vec2 uvX = dFdx(uv);
    vec2 uvY = -dFdy(uv);
    vec3 acrossY = cross(placeY, surface);
    vec3 acrossX = cross(surface, placeX);
    vec3 tangent = acrossY * uvX.x + acrossX * uvY.x;
    vec3 bitangent = acrossY * uvX.y + acrossX * uvY.y;
    float bumps = projected || mapped ? coat.kind.z : 1.0;
    float longest = max(dot(tangent, tangent), dot(bitangent, bitangent));
    float scale = longest == 0.0 ? 0.0 : up.w * face * m.normalScale * bumps * inversesqrt(longest);
    vec3 n = surface;
    if (m.normalScale != 0.0)
        n = normalize((tangent * bump.x - bitangent * bump.y) * scale + surface * bump.z);

    float roughness = (projected || mapped ? coat.finish.x : m.roughness) * metalRough.g;
    float metallic = (projected || mapped ? coat.finish.y : m.metallic) * metalRough.b;
    float distant = length(eye.xyz - place);
    if (projected) {
        float twill = weave(atPart, inCar, distant) * carbon;
        roughness = mix(roughness, 0.36, carbon * 0.72) + 0.055 * twill;
        colour.rgb *= 1.0 + 0.14 * twill;
    }
    if (FINISHES && m.finish.x == 2.0) {
        vec3 tows = carbonTows(atPart, normalize(transpose(mat3(placeOfPart())) * normal), distant);
        roughness = 0.32 + 0.06 * tows.y;
        colour.rgb *= 1.0 + 0.2 * tows.y;
        n = withHeight(n, placeX, placeY, vec2(dFdx(tows.x), -dFdy(tows.x)), face);
    }
    vec2 blur = several.zw;
    bool detailed = several.y > 0.0;
    if (m.closer.w > 0.0)
        colour.rgb *= closerGround(emissiveMap, m.closer, place.xz, distant, blur, detailed);
    Road road = Road(0.0, 0.0, 0.0, 0.0, 0.0, 0.0);
    Water water = Water(0.0, 0.0, 0.0, 0.0, 0.0);
    bool isRoad = m.ground.z > 0.0;
    if (isRoad) {
        road = roadAt(place.xz);
        // The road's own map only nudges it
        roughness = mix(max(m.roughness, ROAD_ROUGHNESS), RUBBER_ROUGHNESS, road.rubber) * mix(1.0, metalRough.g, 0.35);
        if (WET) {
            water = waterOn(place.xz, road);
            // It lies level over the bumps
            n = normalize(mix(n, surface, clamp(0.9 * water.puddle + 0.45 * water.film * water.wet, 0.0, 1.0)));
        }
    }
    if (m.surface.x > 0.0 && detailed) {
        // Laid on the ground, or on a wall along the axis it faces most
        vec3 faces = abs(normalize(cross(placeX, placeY)));
        int axis = isRoad || faces.y >= max(faces.x, faces.z) ? 1 : faces.x >= faces.z ? 0 : 2;
        vec2 at = (axis == 1 ? place.xz : axis == 0 ? place.zy : place.xy) / m.surface.x;
        vec2 stepX = dFdx(at);
        vec2 stepY = dFdy(at);
        float shown = detailShown(distant, m.ground.xy, axis == 1 ? blur / m.surface.x : vec2(0.0), stepX, stepY);
        if (shown > 0.0) {
            vec3 detail = detailAt(surfaceDetail, at, stepX, stepY) * shown;
            // Rubber fills the gaps between the stones
            float grain = 2.0 * m.surface.z * (1.0 - 0.7 * road.rubber);
            roughness = clamp(roughness * (1.0 + grain * detail.z), isRoad ? RUBBER_ROUGHNESS : 0.03, 1.0);
            colour.rgb *= 1.0 - 2.0 * m.surface.w * (1.0 - 0.6 * road.rubber) * clamp(detail.z, -0.5, 0.5);
            vec2 slopes = detail.xy * m.surface.y;
            if (WET)
                slopes *= mix(1.0, 0.04, water.puddle) * mix(1.0, 0.15, water.film * water.wet);
            n = normalize(n + (axis == 1   ? vec3(slopes.x, 0.0, slopes.y)
                               : axis == 0 ? vec3(0.0, slopes.y, slopes.x)
                                           : vec3(slopes, 0.0)));
        }
    }
    if (isRoad) {
        colour.rgb *= mix(1.0, RUBBER_COLOUR, road.rubber) * mix(1.0, MARK_COLOUR, road.marks) *
                      mix(1.0, MARBLES_COLOUR, road.marbles);
        roughness = mix(roughness, MARK_ROUGHNESS, road.marks);
        colour.rgb = mix(colour.rgb, DIRT_COLOUR, 0.85 * road.dirt);
        roughness = mix(roughness, 0.95, max(road.dirt, 0.6 * road.marbles));
        if (WET) {
            colour.rgb = soakedRoad(colour.rgb, water);
            roughness = soakedRoughness(roughness, water);
            vec2 covers = fwidth(place.xz);
            if (detailed) {
                vec2 slopes = ripples(place.xz, water, max(covers.x, covers.y));
                n = normalize(n - vec3(slopes.x, 0.0, slopes.y));
            }
        }
    }
    if (WET && m.wet.x > 0.0)
        soak(m.wet, n, colour.rgb, roughness);

    // A car's finishes
    vec4 grime = grimeOfCar();
    bool finished = FINISHES && grime.w > 0.0;
    float clearcoat = projected || mapped ? coat.finish.z : m.clearcoat;
    if (FINISHES && clearcoat > 0.0)
        clearcoat *= texture(clearcoatMap, mapped ? uv : laid(m.coatAt, m.coatPlus.xy)).r;
    vec3 coatNormal = surface;
    float dirt = finished && m.finish.w == 2.0 && grime.x > 1e-3 ? dirtOnCar(atPart, place) : 0.0;
    if (dirt > 0.0) {
        colour.rgb = mix(colour.rgb, DIRT_ON_CAR, dirt * 0.85);
        roughness = mix(roughness, 0.92, dirt);
        metallic *= 1.0 - dirt;
        clearcoat *= 1.0 - dirt;
    }
    if (FINISHES) {
        vec3 wide = fwidth(atPart);
        float pixel = max(wide.x, max(wide.y, wide.z));
        if (tyreOfPart() != kNoTyre) {
            TyreMarks marks = tyreMarks(lookOfTyre(), fitOfTyre().xyz, atPart, pixel);
            roughness = mix(roughness, max(roughness, WORN_ROUGHNESS), marks.matte);
            colour.rgb = mix(colour.rgb * (1.0 + WORN_DUST * marks.matte) * marks.light, PICKED_UP, marks.speck);
        }
        float peel = finished ? m.finish.y * (1.0 - smoothstep(0.25, 0.6, pixel / PEEL_WIDTH)) : 0.0;
        float bumps = peel > 0.0 ? noise(atPart / PEEL_WIDTH) * PEEL_HEIGHT * peel : 0.0;
        vec2 slope = vec2(dFdx(bumps), -dFdy(bumps));
        if (peel > 0.0 && clearcoat > 0.0)
            coatNormal = withHeight(surface, placeX, placeY, slope, face);
        if (WET && finished && grime.y > 0.0 && (m.finish.w == 1.0 || m.finish.w == 2.0) &&
            !keptDry(place)) {
            float level = dot(n, groundUnderCar().xyz);
            float rain = rainOnCar(atPart, place, level, pixel);
            vec2 change = vec2(dFdx(rain), -dFdy(rain));
            n = withHeight(n, placeX, placeY, change, face);
            coatNormal = withHeight(coatNormal, placeX, placeY, change, face);
            float film = grime.y * (level > -0.4 ? 1.0 : 0.5);
            roughness = mix(roughness, 0.05, max(film * 0.75, rain > 1e-6 ? grime.y : 0.0));
            colour.rgb *= 1.0 - 0.22 * film * (1.0 - metallic);
        }
    }

    vec3 seen = vec3(dot(right.xyz, surface), dot(up.xyz, surface), dot(back.xyz, surface));
    vec3 turning = max(abs(dFdx(seen)), abs(dFdy(seen)));
    float turn = max(max(turning.x, turning.y), turning.z);
    vec3 bumpsX = dFdx(n - surface);
    vec3 bumpsY = dFdy(n - surface);
    vec3 coatX = FINISHES ? dFdx(coatNormal - surface) : vec3(0.0);
    vec3 coatY = FINISHES ? dFdy(coatNormal - surface) : vec3(0.0);

#ifdef COPIES
    if (m.leaf > 0.0)
        colour.a *= (1.0 + m.shows.w * max(0.0, halvings())) * (m.finish.x > 0.0 ? turnedToEye() : 1.0);
#else
    if (m.leaf > 0.0)
        colour.a *= 1.0 + LEAF_ALPHA * max(0.0, halvings());
#endif
    float covered = 1.0;
    float veil = 1.0;
    if (several.x == 0.0) {
        float far = m.coverage == 2.0 ? smoothstep(VEIL_BEGINS, VEIL_WHOLE, halvings()) : 0.0;
        if (colour.a < mix(m.singleCutoff, LEAST_VEIL, far))
            discard;
        veil = mix(1.0, colour.a, far);
    } else if (m.coverage > 0.0) {
        covered = smoothstep(0.0, 1.0, (colour.a - m.alphaCutoff) / max(fwidth(colour.a), 1e-6));
        if (covered == 0.0)
            discard;
    } else if (colour.a < m.alphaCutoff) {
        discard;
    }

#ifdef COPIES
    if (shown < 1.0) {
        // A pattern over the screen decides which pixels, or which of two counts of a pixel's samples
        float dither = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715))));
        if (several.x > 0.0 && m.coverage > 0.0)
            covered *= clamp(shown + (dither - 0.5) * 0.25, 0.0, 1.0);
        else if (dither >= shown)
            discard;
    }
#endif

    vec3 toEye = normalize(eye.xyz - place);
    vec3 toSun = daylight.toSun.xyz;
    roughness = smoothed(roughness, turn, bumpsX, bumpsY);
    float mirrors = projected || mapped ? coat.kind.y : m.specular.a;
    if (FINISHES)
        mirrors *= texture(specularMap, laid(m.specularAt, m.plus.zw)).a;
    vec3 plain = min(PLAIN_REFLECTION * m.specular.rgb, vec3(1.0)) * mirrors;
    vec3 f0 = mix(plain, colour.rgb, metallic);
    float f90 = mix(mirrors, 1.0, metallic);
    if (m.leaf > 0.0) {
        plain *= LEAF_REFLECTION;
        f0 *= LEAF_REFLECTION;
        f90 *= LEAF_REFLECTION;
    }
    if (m.closer.w > 0.0) {
        // Grass and soil: into a low sun a whole field would turn into a pale, glossy sheet
        plain *= CLOSER_REFLECTION;
        f0 *= CLOSER_REFLECTION;
        f90 *= CLOSER_REFLECTION;
    }
    vec3 matt = colour.rgb * (1.0 - metallic) / PI;

    float nv = clamp(dot(n, toEye), 0.0, 1.0);
    vec2 table = texture(reflectionTable, vec2(roughness, nv)).rg;
    if (finished && m.finish.w == 3.0)
        colour.a = glassAlpha(colour.a, abs(dot(n, toEye)));
    bool brushed = finished && m.finish.z > 0.0;
    vec3 grain = tangent;
    vec3 beside = bitangent;
    if (brushed) {
        float unit = longest == 0.0 ? 0.0 : inversesqrt(longest);
        grain *= unit;
        beside *= unit;
        if (dot(beside, beside) < 1e-6) {
            grain = normalize(cross(n, abs(dot(n, up.xyz)) < 0.9 ? up.xyz : right.xyz));
            beside = cross(n, grain);
        }
    }
    // What the nap takes is lost to all beneath it
    vec3 nap = finished ? m.nap.rgb * m.nap.a : vec3(0.0);
    float napMost = max(nap.r, max(nap.g, nap.b));
    float napSeen = napMost > 0.0 ? napAround(nv) : 0.0;

    vec3 direct = vec3(0.0);
    vec3 overNap = vec3(0.0);
    // On the lacquer, which lies smooth over the bumps, but for its own
    float roughnessC = clearcoat > 0.0 ? smoothed(projected || mapped ? coat.finish.w : m.clearcoatRoughness, turn, coatX, coatY) : 1.0;
    vec3 onCoat = vec3(0.0);
    float into = dot(back.xyz, eye.xyz - place);
    // The sun, where it lands and nothing stands before it, and then the headlamps
    for (int i = 0; i < 3; i++) {
        vec3 toLight = toSun;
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
        float nl = dot(n, toLight);
        float nlC = clearcoat > 0.0 ? dot(coatNormal, toLight) : 0.0;
        if (max(nl, nlC) <= 0.0 || lightHere == vec3(0.0))
            continue;
        if (i == 0)
            lightHere *= sunLight(place, outwards, into);
        nl = clamp(nl, 0.0, 1.0);
        vec3 lit = nl * lightHere;
        vec3 between = normalize(toLight + toEye);
        float halfCosine = clamp(dot(toEye, between), 0.0, 1.0);
        vec3 here = lit * matt * (1.0 - fresnel(plain, f90, halfCosine));
        vec3 shine = brushed ? brushedHighlight(n, grain, beside, toEye, toLight, f0, f90, roughness)
                             : highlight(n, toEye, toLight, f0, f90, roughness);
        here += lit * shine * (1.0 + f0 * (1.0 / (table.x + table.y) - 1.0));
        if (napMost > 0.0) {
            here *= 1.0 - napMost * max(napSeen, napAround(nl));
            overNap += lit * nap * napHighlight(nl, nv, clamp(dot(n, between), 0.0, 1.0));
        }
        direct += here;
        if (clearcoat > 0.0)
            onCoat += clamp(nlC, 0.0, 1.0) * lightHere *
                      highlight(coatNormal, toEye, toLight, vec3(PLAIN_REFLECTION), 1.0, roughnessC);
    }

    if (WET && water.mirrors > 0.0) {
        Streak s = streakOn(n, toEye);
        vec3 lamps = vec3(0.0);
        for (int i = 0; i < int(roadLamps.x); i++)
            lamps += lampStreak(wetLamps[i], s, place, roughness);
        if (roadLamps.y > 0.0) {
            float sheen = mix(FILM_SHEEN, PUDDLE_SHEEN, water.puddle) + RAIN_SHEEN * roadRain.x;
            float pool = 0.0;
            for (int i = 0; i < int(roadLamps.y); i++)
                pool += beamPool(wetBeams[i], s, place, sheen);
            // The film doesn't cover the road evenly
            float cover = clamp(0.85 + 0.25 * unevenness(place.xz / 2.4) + 0.15 * unevenness(place.xz / 0.55 + 7.3), 0.1, 1.4);
            lamps += POOL_LIGHT * (pool * cover);
        }
        direct += lamps * water.mirrors;
    }

    // Everything else around
    Scattered nonMetal = scatter(table, plain, f90);
    Scattered metal = scatter(table, colour.rgb, f90);
    vec3 notReflected = 1.0 - nonMetal.once - nonMetal.more;
    vec3 around = textureLod(surroundings, n, float(textureQueryLevels(surroundings) - 1)).rgb; // Over PI
    float shows = (finished ? m.shows.x : 1.0) * daylight.surroundings;
    around *= shows;
    vec3 fill = mix(daylight.fromBelow.rgb, daylight.fromAbove.rgb, 0.5 * n.y + 0.5);
#ifndef FIELD
    for (int i = 0; i < int(roadLamps.z); i++)
        fill += OTHERS_LIGHT * beamLight(othersBeams[i], n, place, roadLamps.w > 0.0);
#endif
    vec3 diffuse = matt * notReflected * (fill + around * PI);
    vec3 mirroring = n;
    bool lifted = FINISHES && m.finish.x == 3.0;
    if (brushed) {
        vec3 bent = normalize(cross(cross(beside, toEye), beside));
        mirroring = normalize(mix(bent, n, square(square(1.0 - BRUSHED * (1.0 - roughness)))));
    }
    vec3 before = lifted ? liftedReflection(mirroring, toEye, roughness) : reflected(mirroring, toEye, roughness);
    if (WET && water.mirrors > 0.0 && roadAround.w > 0.0) {
        // What is around the car, not the sky alone
        float last = float(textureQueryLevels(carSurroundings) - 1);
        vec3 near = textureLod(carSurroundings, towardsMirrored(place, n, toEye, roughness),
                               last * roughness * (2.0 - roughness)).rgb;
        before = mix(before, near, water.mirrors);
    }
    vec3 mirrored = before * shows * mix(nonMetal.once, metal.once, metallic) +
                    around * mix(nonMetal.more, metal.more, metallic);
    if (napMost > 0.0) {
        diffuse *= 1.0 - napMost * napSeen;
        mirrored *= 1.0 - napMost * napSeen;
        overNap += (fill / PI + around) * nap * napSeen * occlusion;
    }
    mirrored *= mix(1.0, MARK_REFLECTION, road.marks);
    float mirrorOcclusion =
        clamp(pow(nv + occlusion, exp2(-16.0 * roughness - 1.0)) - 1.0 + occlusion, 0.0, 1.0);
    float bakedDirect = mix(1.0, baked, BAKED_DIRECT);
    direct *= bakedDirect;
    onCoat *= bakedDirect;
    vec3 light = direct + diffuse * occlusion + mirrored * mirrorOcclusion + glowing + overNap;

    // A layer of clear lacquer on top
    if (clearcoat > 0.0) {
        const vec3 f0c = vec3(PLAIN_REFLECTION);
        float nvC = clamp(dot(coatNormal, toEye), 0.0, 1.0);
        vec2 tableC = texture(reflectionTable, vec2(roughnessC, nvC)).rg;
        vec3 coat = onCoat + reflected(coatNormal, toEye, roughnessC) * shows * (f0c * tableC.x + tableC.y) * occlusion;
        light = light * (1.0 - clearcoat * fresnel(f0c, 1.0, nvC)) + coat * clearcoat;
    }

    // Through the air between, by how far into the picture it is
    float hazy = into * daylight.haze.a;
    light = mix(daylight.haze.rgb, light, exp(-hazy * hazy));

    if (glows == 4)
        light = glowOfPart() * colour.rgb;
    float alpha = mix(veil, colour.a, m.blend) * shareOfPart();
    // Its panes are as see-through as its body
    if (ghostOfCar() > 0.0)
        alpha = mix(1.0, painted, m.blend) * shareOfPart() * ghostOfCar();
    outColour = vec4(light * alpha, alpha * covered);
}
