// What a car's surfaces catch of the light seen from nearby, and the dirt on them: ported from the web version's
// src/lib/render/car-surface.ts. Places are the part's own, in metres, so that all of it rides with the car.

const vec3 DIRT_ON_CAR = vec3(0.16, 0.13, 0.095);
/// Of the bumps in the lacquer, about as wide as orange peel's (m)
const float PEEL_WIDTH = 0.0035;
const float PEEL_HEIGHT = 1.2e-5;
/// No flake is smaller (m)
const float LEAST_FLAKE = 0.00025;
/// From where on flakes fade, and where they are gone (m)
const float FLAKES_FADE = 12.0;
const float FLAKES_GONE = 45.0;
/// The nap of cloth, and how far brushing draws a metal's highlights out
const float NAP_ROUGHNESS = 0.8;
const float BRUSHED = 0.6;

float hash1(vec3 p) {
    p = fract(p * 0.1031);
    p += dot(p, p.zyx + 31.32);
    return fract((p.x + p.y) * p.z);
}

vec3 hash3(vec3 p) {
    p = fract(p * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return fract((p.xxy + p.yxx) * p.zyx);
}

/// 0 to 1, smooth, with a period of 1
float noise(vec3 p) {
    vec3 i = floor(p);
    vec3 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    vec4 near = vec4(hash1(i), hash1(i + vec3(1, 0, 0)), hash1(i + vec3(0, 1, 0)), hash1(i + vec3(1, 1, 0)));
    vec4 far = vec4(hash1(i + vec3(0, 0, 1)), hash1(i + vec3(1, 0, 1)), hash1(i + vec3(0, 1, 1)), hash1(i + vec3(1, 1, 1)));
    vec4 deep = mix(near, far, f.z);
    vec2 wide = mix(deep.xz, deep.yw, f.x);
    return mix(wide.x, wide.y, f.y);
}

/// How thick the dirt lies here, 0 to 0.9: patches, most of it near the ground
float dirtOnCar(vec3 atPart, vec3 place) {
    float height = dot(carGround.xyz, place) + carGround.w;
    float cover = carGrime.x * (1.0 - smoothstep(0.06, 0.62, height));
    float patches = noise(atPart * 7.0) * 0.65 + noise(atPart * 23.0) * 0.35;
    return smoothstep(0.0, 0.35, cover * 1.3 - patches * 0.6) * 0.9;
}

/// The normal of a surface with a height on it, that changes by so much from pixel to pixel along x and y
vec3 withHeight(vec3 n, vec3 placeX, vec3 placeY, vec2 change, float face) {
    vec3 acrossY = cross(placeY, n);
    vec3 acrossX = cross(n, placeX);
    float area = dot(placeX, acrossY) * face;
    vec3 slope = sign(area) * (change.x * acrossY + change.y * acrossX);
    vec3 bumped = abs(area) * n - slope;
    return dot(bumped, bumped) > 1e-30 ? normalize(bumped) : n;
}

struct Flakes {
    vec3 normal;
    float amount;
    vec3 tint;
};

/// The metal flake that a pixel shows: single ones in cells about its size, each tilted its own way
/// @param pixel how wide it is on the surface (m)
Flakes flakesAt(vec3 atPart, vec3 n, float pixel, float distant, float strength, float metallic, vec3 colour) {
    float cell = LEAST_FLAKE * exp2(ceil(log2(max(pixel * 1.5, LEAST_FLAKE) / LEAST_FLAKE)));
    vec3 random = hash3(floor(atPart / cell) + 0.5);
    Flakes f;
    f.normal = normalize(n + (hash3(random * 91.7) - 0.5) * 0.5);
    f.amount = strength * (0.25 + 0.75 * metallic) * step(0.6, random.x) *
               (1.0 - smoothstep(FLAKES_FADE, FLAKES_GONE, distant));
    f.tint = mix(vec3(1.0), colour / max(max(colour.r, max(colour.g, colour.b)), 1e-3), 0.5);
    return f;
}

/// A window lets less through and reflects more at a glancing angle. From inside it stays clear.
float glassAlpha(float alpha, float cosine) {
    if (gl_FrontFacing && alpha > 0.02)
        return mix(alpha, 1.0, (0.04 + 0.96 * pow(1.0 - cosine, 5.0)) * 0.8);
    return alpha < 0.85 ? min(alpha, 0.14) : alpha;
}

// Three.js's sheen, for cloth
float napAround(float cosine) {
    const float r = NAP_ROUGHNESS;
    float a = -1.9362 + 1.0678 * r + 0.4573 * r * r - 0.8469 / (r + 0.1);
    float b = -0.6014 + 0.5538 * r - 0.4670 * r * r - 0.1255 / (r + 0.1);
    return clamp(exp(a * cosine + b), 0.0, 1.0);
}

float napHighlight(float nl, float nv, float nh) {
    const float inverse = 1.0 / (NAP_ROUGHNESS * NAP_ROUGHNESS);
    float sine2 = max(1.0 - nh * nh, 0.0078125);
    float spread = (2.0 + inverse) * pow(sine2, inverse * 0.5) / (2.0 * PI);
    return spread * clamp(1.0 / (4.0 * (nl + nv - nl * nv)), 0.0, 1.0);
}
