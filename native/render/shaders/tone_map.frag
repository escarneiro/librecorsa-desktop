#version 460
#extension GL_EXT_samplerless_texture_functions : require

// From light of any brightness to what a screen can show: Gran Turismo 7's tone mapping, with the web version's settings
// (gt7-curve.ts). Ported from the reference code of "Driving Toward Reality: Physically Based Tone Mapping and Perceptual
// Fidelity in Gran Turismo 7" (SIGGRAPH 2025), MIT License, Copyright (c) 2025 Polyphony Digital Inc.; the licence is in
// the repository's CREDITS.md.

layout(set = 0, binding = 0) uniform texture2D scene;
layout(push_constant) uniform Settings {
    float exposure;
};
layout(location = 0) out vec4 outColour;

/// White on the screen; 1 is 100 candelas per square metre
const float PEAK = 2.5;
const float INPUT_SCALE = 1.75;
const float MIDDLE = 0.538;
const float LINEAR = 0.444;
const float TOE = 1.28;
const float ALPHA = 0.25;
const float BLEND = 0.6;
const float FADE_START = 0.98;
const float FADE_END = 1.16;

const float K = (LINEAR - 1.0) / (ALPHA - 1.0);
const float KA = PEAK * LINEAR + PEAK * K;
const float KB = -PEAK * K * exp(LINEAR / K);
const float KC = -1.0 / (K * PEAK);

const float M1 = 2610.0 / 16384.0;
const float M2 = 2523.0 / 32.0;
const float C1 = 3424.0 / 4096.0;
const float C2 = 2413.0 / 128.0;
const float C3 = 2392.0 / 128.0;

// Column by column
const mat3 TO_2020 = mat3(0.627404, 0.069097, 0.0163916, 0.329282, 0.91954, 0.0880132, 0.0433136, 0.0113612, 0.895595);
const mat3 FROM_2020 =
    mat3(1.660491, -0.1245505, -0.0181508, -0.5876411, 1.1328999, -0.1005789, -0.0728499, -0.0083494, 1.1187297);
const mat3 TO_LMS = mat3(1688.0, 683.0, 99.0, 2146.0, 2951.0, 309.0, 262.0, 462.0, 3688.0) / 4096.0;
const mat3 FROM_LMS = mat3(3.43660669, -0.791329556, -0.0259498997, -2.50645212, 1.98360045, -0.0989137147, 0.0698454243,
                           -0.192270896, 1.12486361);

/// Even steps of it look even (SMPTE ST 2084)
vec3 encode(vec3 light) {
    vec3 y = pow(max(light, vec3(0.0)) / 100.0, vec3(M1));
    return pow((C1 + C2 * y) / (1.0 + C3 * y), vec3(M2));
}

vec3 decode(vec3 code) {
    vec3 n = pow(max(code, vec3(0.0)), vec3(1.0 / M2));
    return pow(max(n - C1, vec3(0.0)) / max(C2 - C3 * n, vec3(1e-7)), vec3(1.0 / M1)) * 100.0;
}

vec3 curve(vec3 x) {
    vec3 low = mix(MIDDLE * pow(x / MIDDLE, vec3(TOE)), x, smoothstep(vec3(0.0), vec3(MIDDLE), x));
    return mix(KA + KB * exp(x * KC), low, lessThan(x, vec3(LINEAR * PEAK)));
}

void main() {
    vec3 light = texelFetch(scene, ivec2(gl_FragCoord.xy), 0).rgb * exposure;
    // One broken pixel stays black
    if (any(isnan(light)) || any(isinf(light)))
        light = vec3(0.0);
    vec3 colour = max(TO_2020 * max(light, vec3(0.0)) * INPUT_SCALE, vec3(0.0));
    // Each channel through the curve shifts the hue of bright colours; keeping the hue instead looks flat. So some of both.
    vec3 skewed = curve(colour);
    vec3 lms = encode(TO_LMS * colour);
    vec3 skewedLms = encode(TO_LMS * skewed);
    float intensity = 0.5 * (lms.x + lms.y);
    float skewedIntensity = 0.5 * (skewedLms.x + skewedLms.y);
    float chroma = 1.0 - smoothstep(FADE_START, FADE_END, intensity / encode(vec3(PEAK)).x);
    vec3 sameHue = FROM_LMS * decode(vec3(skewedIntensity) + chroma * (lms - intensity));
    vec3 mapped = min(mix(skewed, sameHue, BLEND), vec3(PEAK)) / PEAK;
    outColour = vec4(clamp(FROM_2020 * mapped, 0.0, 1.0), 1.0);
}
