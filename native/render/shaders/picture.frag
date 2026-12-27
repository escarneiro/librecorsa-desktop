#version 460
#extension GL_EXT_samplerless_texture_functions : require
#extension GL_GOOGLE_include_directive : require

// The scene's picture (tone_map.frag) at the window's size, blurred behind the interface's panes of glass, with the
// interface over it. The interface is blended in sRGB values, as a browser lays a page over its canvas.
//
// A smaller picture is enlarged with AMD FidelityFX Super Resolution 1's EASU, which stretches its filter along the edges
// it finds, and sharpened with its RCAS: ported from the web version's (EASU_GLSL in golden-hour-environment.ts), which is
// ffx_fsr1.h's, MIT licence, Copyright (c) 2021 Advanced Micro Devices, Inc.; see the repository's CREDITS.md.
#include "glass.glsl"

layout(set = 0, binding = 0) uniform sampler2D graded;
/// A quarter of the scene's size, made by glass_down.frag and glass_blur.frag
layout(set = 1, binding = 0) uniform sampler2D blurred;
/// The interface: sRGB colours multiplied by their alpha (overlay.hpp)
layout(set = 2, binding = 0) uniform texture2D overlay;
layout(push_constant) uniform Settings {
    /// 1 to follow the edges of a smaller picture
    int edgeAdaptive;
    float sharpness;
};
layout(location = 0) out vec4 outColour;

vec3 linearFrom(vec3 srgb) {
    srgb = clamp(srgb, 0.0, 1.0);
    return mix(srgb / 12.92, pow((srgb + 0.055) / 1.055, vec3(2.4)), greaterThan(srgb, vec3(0.04045)));
}

vec3 srgbFrom(vec3 linear) {
    return mix(linear * 12.92, 1.055 * pow(linear, vec3(1.0 / 2.4)) - 0.055, greaterThan(linear, vec3(0.0031308)));
}

/// Twice as bright as it looks, about
float bright(vec3 root) {
    return root.g + 0.5 * (root.r + root.b);
}

vec3 rootAt(ivec2 texel) {
    return sqrt(texelFetch(graded, clamp(texel, ivec2(0), textureSize(graded, 0) - 1), 0).rgb);
}

/// Adds what one of the four nearest texels says of the edge here
/// @param c its brightness, among its neighbours': a above, b left, d right, e below
void lookAround(inout vec2 direction, inout float edge, float share, float a, float b, float c, float d, float e) {
    vec2 slope = vec2(d - b, e - a);
    vec2 steepest = max(vec2(abs(d - c), abs(e - c)), vec2(abs(c - b), abs(c - a)));
    vec2 even = clamp(abs(slope) / max(steepest, vec2(1.0 / 32768.0)), 0.0, 1.0);
    direction += slope * share;
    edge += dot(even, even) * share;
}

void take(inout vec3 sum, inout float weights, vec2 offset, vec2 direction, vec2 shrink, float lobe, float reach,
          vec3 colour) {
    vec2 v = vec2(dot(offset, direction), dot(offset, vec2(-direction.y, direction.x))) * shrink;
    float d2 = min(dot(v, v), reach);
    float base = 0.4 * d2 - 1.0;
    float window = lobe * d2 - 1.0;
    float w = (1.5625 * base * base - 0.5625) * window * window;
    sum += colour * w;
    weights += w;
}

/// @param at in the graded picture's pixels
/// @returns the square root of the colour there
vec3 enlarged(vec2 at) {
    ivec2 f0 = ivec2(floor(at - 0.5));
    vec2 pp = at - 0.5 - vec2(f0);
    //   b c
    // e f g h
    // i j k l
    //   n o
    vec3 b = rootAt(f0 + ivec2(0, -1)), c = rootAt(f0 + ivec2(1, -1));
    vec3 e = rootAt(f0 + ivec2(-1, 0)), f = rootAt(f0), g = rootAt(f0 + ivec2(1, 0)), h = rootAt(f0 + ivec2(2, 0));
    vec3 i = rootAt(f0 + ivec2(-1, 1)), j = rootAt(f0 + ivec2(0, 1)), k = rootAt(f0 + ivec2(1, 1)),
         l = rootAt(f0 + ivec2(2, 1));
    vec3 n = rootAt(f0 + ivec2(0, 2)), o = rootAt(f0 + ivec2(1, 2));
    float bL = bright(b), cL = bright(c), eL = bright(e), fL = bright(f), gL = bright(g), hL = bright(h);
    float iL = bright(i), jL = bright(j), kL = bright(k), lL = bright(l), nL = bright(n), oL = bright(o);

    vec2 direction = vec2(0.0);
    float edge = 0.0;
    lookAround(direction, edge, (1.0 - pp.x) * (1.0 - pp.y), bL, eL, fL, gL, jL);
    lookAround(direction, edge, pp.x * (1.0 - pp.y), cL, fL, gL, hL, kL);
    lookAround(direction, edge, (1.0 - pp.x) * pp.y, fL, iL, jL, kL, nL);
    lookAround(direction, edge, pp.x * pp.y, gL, jL, kL, lL, oL);
    float size2 = dot(direction, direction);
    direction = size2 < 1.0 / 32768.0 ? vec2(1.0, 0.0) : direction * inversesqrt(size2);
    edge = 0.25 * edge * edge;
    float diagonal = 1.0 / max(abs(direction.x), abs(direction.y));
    vec2 shrink = vec2(1.0 + (diagonal - 1.0) * edge, 1.0 - 0.5 * edge);
    float lobe = 0.5 - 0.29 * edge;
    float reach = 1.0 / lobe;

    vec3 sum = vec3(0.0);
    float weights = 0.0;
    take(sum, weights, vec2(0.0, -1.0) - pp, direction, shrink, lobe, reach, b);
    take(sum, weights, vec2(1.0, -1.0) - pp, direction, shrink, lobe, reach, c);
    take(sum, weights, vec2(-1.0, 1.0) - pp, direction, shrink, lobe, reach, i);
    take(sum, weights, vec2(0.0, 1.0) - pp, direction, shrink, lobe, reach, j);
    take(sum, weights, vec2(0.0, 0.0) - pp, direction, shrink, lobe, reach, f);
    take(sum, weights, vec2(-1.0, 0.0) - pp, direction, shrink, lobe, reach, e);
    take(sum, weights, vec2(1.0, 1.0) - pp, direction, shrink, lobe, reach, k);
    take(sum, weights, vec2(2.0, 1.0) - pp, direction, shrink, lobe, reach, l);
    take(sum, weights, vec2(2.0, 0.0) - pp, direction, shrink, lobe, reach, h);
    take(sum, weights, vec2(1.0, 0.0) - pp, direction, shrink, lobe, reach, g);
    take(sum, weights, vec2(1.0, 2.0) - pp, direction, shrink, lobe, reach, o);
    take(sum, weights, vec2(0.0, 2.0) - pp, direction, shrink, lobe, reach, n);
    // Never past the four nearest, or it would ring
    return clamp(sum / max(weights, 1e-5), min(min(f, g), min(j, k)), max(max(f, g), max(j, k)));
}

float brightAt(vec2 at) {
    return 0.5 * bright(sqrt(textureLod(graded, at / vec2(textureSize(graded, 0)), 0.0).rgb));
}

vec3 sharpened(vec2 at, vec3 root) {
    float here = 0.5 * bright(root);
    float up = brightAt(at + vec2(0.0, -1.0));
    float down = brightAt(at + vec2(0.0, 1.0));
    float left = brightAt(at + vec2(-1.0, 0.0));
    float right = brightAt(at + vec2(1.0, 0.0));
    float least = min(here, min(min(up, down), min(left, right)));
    float most = max(here, max(max(up, down), max(left, right)));
    float weight = -0.2 * sharpness * sqrt(clamp(min(least, 1.0 - most) / max(most, 1e-4), 0.0, 1.0));
    float sharp = clamp((here + weight * (up + down + left + right)) / (1.0 + 4.0 * weight), 0.0, 1.0);
    return root * clamp(sharp / max(here, 1e-4), 0.65, 1.5);
}

void main() {
    ivec2 pixel = ivec2(gl_FragCoord.xy);
    vec2 size = vec2(textureSize(graded, 0));
    vec2 part = gl_FragCoord.xy / vec2(textureSize(overlay, 0)); // The overlay is the window's size
    vec3 colour;
    if (textureSize(graded, 0) == textureSize(overlay, 0)) {
        colour = texelFetch(graded, pixel, 0).rgb;
    } else if (edgeAdaptive == 0) {
        colour = textureLod(graded, part, 0.0).rgb;
    } else {
        vec3 root = enlarged(part * size);
        if (sharpness > 0.001)
            root = sharpened(part * size, root);
        colour = root * root;
    }
    float glass = underGlass(gl_FragCoord.xy);
    if (glass > 0.0) {
        // Each texel of the blurred picture is the average of 4 by 4 of the graded one's
        vec2 at = part * size / (4.0 * vec2(textureSize(blurred, 0)));
        colour = mix(colour, textureLod(blurred, at, 0.0).rgb, glass);
    }
    vec4 over = texelFetch(overlay, pixel, 0);
    colour = linearFrom(srgbFrom(colour) * (1.0 - over.a) + over.rgb);
    outColour = vec4(colour, 1.0);
}
