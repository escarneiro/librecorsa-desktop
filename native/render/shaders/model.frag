#version 460
#extension GL_GOOGLE_include_directive : require
#include "model.glsl"
#include "sun_shadow.glsl"

// glTF's materials, in the light of the sun and of everything around. The formulas are those of Three.js's
// MeshPhysicalMaterial (MIT, three.js authors), so that cars look as in the web version, along with its smoothing of
// highlights (src/lib/render/specular-aa.ts).

layout(set = 0, binding = 2) uniform samplerCube surroundings;  // Environment::surroundings
layout(set = 0, binding = 3) uniform sampler2D reflectionTable; // Environment::reflectionTable
layout(set = 1, binding = 0) uniform sampler2D baseColour;
layout(set = 1, binding = 1) uniform sampler2D metallicRoughness;
layout(set = 1, binding = 2) uniform sampler2D normalMap;
layout(set = 1, binding = 3) uniform sampler2D occlusionMap;
layout(set = 1, binding = 4) uniform sampler2D emissiveMap;
layout(location = 0) in vec3 normal;
layout(location = 1) in vec2 uv;
layout(location = 2) in vec3 place;
layout(location = 0) out vec4 outColour;

const float PI = 3.141592653589793;
/// Smoother than this, the sun's highlight would be too small to see
const float SMOOTHEST = 0.045;
/// A non-metal's reflection seen squarely, as glass and lacquer have it
const float PLAIN_REFLECTION = 0.04;
/// Leaves' reflections against those of other things (src/lib/render/leaf-shading.ts), and how much each halving of
/// their texture adds to its alpha: halving evens out the holes, and a far crown would fall under the cut and vanish
const float LEAF_REFLECTION = 0.2;
const float LEAF_ALPHA = 0.6;

/// Where each pixel has one sample, a fence whose texture is this many halvings away turns from strands into a veil, and
/// the veil's least alpha (alpha-coverage.ts): strands thinner than a pixel would break into crawling dots
const float VEIL_BEGINS = 0.75;
const float VEIL_WHOLE = 2.0;
const float LEAST_VEIL = 0.03;

float square(float x) {
    return x * x;
}

/// How often the colour texture's size is halved here
float halvings() {
    vec2 texels = vec2(textureSize(baseColour, 0));
    vec2 stepX = dFdx(uv) * texels;
    vec2 stepY = dFdy(uv) * texels;
    return 0.5 * log2(max(max(dot(stepX, stepX), dot(stepY, stepY)), 1e-8));
}

/// How much is reflected: f0 seen squarely, f90 at a glancing angle
vec3 fresnel(vec3 f0, float f90, float cosine) {
    float glancing = exp2((-5.55473 * cosine - 6.98316) * cosine);
    return f0 * (1.0 - glancing) + f90 * glancing;
}

/// The sun's highlight
vec3 highlight(vec3 n, vec3 toEye, vec3 toSun, vec3 f0, float f90, float roughness) {
    float alpha2 = square(square(max(roughness, SMOOTHEST)));
    vec3 halfway = normalize(toSun + toEye);
    float nl = clamp(dot(n, toSun), 0.0, 1.0);
    float nv = clamp(dot(n, toEye), 0.0, 1.0);
    float nh = clamp(dot(n, halfway), 0.0, 1.0);
    float vh = clamp(dot(toEye, halfway), 0.0, 1.0);
    float visible = 0.5 / max(nl * sqrt(alpha2 + (1.0 - alpha2) * square(nv)) +
                                  nv * sqrt(alpha2 + (1.0 - alpha2) * square(nl)),
                              1e-6);
    float spread = alpha2 / (PI * square(square(nh) * (alpha2 - 1.0) + 1.0));
    return fresnel(f0, f90, vh) * visible * spread;
}

/// What a surface reflects of its surroundings, before it takes its share
vec3 reflected(vec3 n, vec3 toEye, float roughness) {
    vec3 direction = normalize(mix(reflect(-toEye, n), n, square(square(roughness))));
    float last = float(textureQueryLevels(surroundings) - 1);
    return textureLod(surroundings, direction, last * roughness * (2.0 - roughness)).rgb;
}

struct Scattered {
    vec3 once;
    vec3 more; // Light that met the surface several times
};

Scattered scatter(vec2 table, vec3 f0, float f90) {
    Scattered s;
    s.once = f0 * table.x + f90 * table.y;
    float lost = 1.0 - table.x - table.y;
    vec3 average = f0 + (1.0 - f0) * 0.047619;
    s.more = s.once * average / (1.0 - lost * average) * lost;
    return s;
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
    vec4 colour = texture(baseColour, uv) * m.baseColour;
    vec3 metalRough = texture(metallicRoughness, uv).rgb;
    vec3 bump = texture(normalMap, uv).xyz * 2.0 - 1.0;
    float occlusion = 1.0 + m.occlusionStrength * (texture(occlusionMap, uv).r - 1.0);
    vec3 glowing = glows == 0 ? m.emissive.rgb : glow;
    if (glows < 3)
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
    float longest = max(dot(tangent, tangent), dot(bitangent, bitangent));
    float scale = longest == 0.0 ? 0.0 : face * m.normalScale * inversesqrt(longest);
    vec3 n = surface;
    if (m.normalScale != 0.0)
        n = normalize((tangent * bump.x - bitangent * bump.y) * scale + surface * bump.z);

    vec3 seen = vec3(dot(right.xyz, surface), dot(up.xyz, surface), dot(back.xyz, surface));
    vec3 turning = max(abs(dFdx(seen)), abs(dFdy(seen)));
    float turn = max(max(turning.x, turning.y), turning.z);
    vec3 bumpsX = dFdx(n - surface);
    vec3 bumpsY = dFdy(n - surface);

    if (m.leaf > 0.0)
        colour.a *= 1.0 + LEAF_ALPHA * max(0.0, halvings());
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

    vec3 toEye = normalize(eye.xyz - place);
    vec3 toSun = daylight.toSun.xyz;
    float metallic = m.metallic * metalRough.b;
    float roughness = smoothed(m.roughness * metalRough.g, turn, bumpsX, bumpsY);
    vec3 plain = min(PLAIN_REFLECTION * m.specular.rgb, vec3(1.0)) * m.specular.a;
    vec3 f0 = mix(plain, colour.rgb, metallic);
    float f90 = mix(m.specular.a, 1.0, metallic);
    if (m.leaf > 0.0) {
        plain *= LEAF_REFLECTION;
        f0 *= LEAF_REFLECTION;
        f90 *= LEAF_REFLECTION;
    }
    vec3 matt = colour.rgb * (1.0 - metallic) / PI;

    float nv = clamp(dot(n, toEye), 0.0, 1.0);
    vec2 table = texture(reflectionTable, vec2(roughness, nv)).rg;

    // The sun, where it lands and nothing stands before it
    vec3 sunHere = daylight.sun.rgb;
    float into = dot(back.xyz, eye.xyz - place);
    if (dot(n, toSun) > 0.0 || (m.clearcoat > 0.0 && dot(surface, toSun) > 0.0))
        sunHere *= sunLight(place, outwards, into);
    vec3 sun = clamp(dot(n, toSun), 0.0, 1.0) * sunHere;
    float halfCosine = clamp(dot(toEye, normalize(toSun + toEye)), 0.0, 1.0);
    vec3 direct = sun * matt * (1.0 - fresnel(plain, f90, halfCosine));
    direct += sun * highlight(n, toEye, toSun, f0, f90, roughness) *
              (1.0 + f0 * (1.0 / (table.x + table.y) - 1.0));

    // Everything else around
    Scattered nonMetal = scatter(table, plain, f90);
    Scattered metal = scatter(table, colour.rgb, f90);
    vec3 notReflected = 1.0 - nonMetal.once - nonMetal.more;
    vec3 around = textureLod(surroundings, n, float(textureQueryLevels(surroundings) - 1)).rgb; // Over PI
    vec3 fill = mix(daylight.fromBelow.rgb, daylight.fromAbove.rgb, 0.5 * n.y + 0.5);
    vec3 diffuse = matt * notReflected * (fill + around * PI);
    vec3 mirrored = reflected(n, toEye, roughness) * mix(nonMetal.once, metal.once, metallic) +
                    around * mix(nonMetal.more, metal.more, metallic);
    float mirrorOcclusion =
        clamp(pow(nv + occlusion, exp2(-16.0 * roughness - 1.0)) - 1.0 + occlusion, 0.0, 1.0);
    vec3 light = direct + diffuse * occlusion + mirrored * mirrorOcclusion + glowing;

    // A layer of clear lacquer on top
    if (m.clearcoat > 0.0) {
        const vec3 f0c = vec3(PLAIN_REFLECTION);
        // Lacquer lies smooth over the bumps
        float roughnessC = smoothed(m.clearcoatRoughness, turn, vec3(0.0), vec3(0.0));
        float nvC = clamp(dot(surface, toEye), 0.0, 1.0);
        vec2 tableC = texture(reflectionTable, vec2(roughnessC, nvC)).rg;
        vec3 coat = clamp(dot(surface, toSun), 0.0, 1.0) * sunHere *
                    highlight(surface, toEye, toSun, f0c, 1.0, roughnessC);
        coat += reflected(surface, toEye, roughnessC) * (f0c * tableC.x + tableC.y) * occlusion;
        light = light * (1.0 - m.clearcoat * fresnel(f0c, 1.0, nvC)) + coat * m.clearcoat;
    }

    // Through the air between, by how far into the picture it is
    float hazy = into * daylight.haze.a;
    light = mix(daylight.haze.rgb, light, exp(-hazy * hazy));

    if (glows == 4)
        light = glow * colour.rgb;
    float alpha = mix(veil, colour.a, m.blend);
    outColour = vec4(light * alpha, alpha * covered);
}
