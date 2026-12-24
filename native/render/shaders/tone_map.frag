#version 460
#extension GL_GOOGLE_include_directive : require

// From the scene's light to a picture of the same size: its edges smoothed, if it has one sample for each pixel, creases
// darkened, the glow of bright things added, then sharpened, then what a screen can show. As the web version's HdrFxaaEffect and RcasEffect
// (src/lib/render/golden-hour-environment.ts). The sharpening is AMD's RCAS (FidelityFX Super Resolution 1, MIT licence, in
// the repository's CREDITS.md). The smoothing is Timothy Lottes' FXAA as the postprocessing library has it, altered:
//
//   Copyright (c) 2015 Raoul van Rueschen
//   This software is provided 'as-is', without any express or implied warranty. In no event will the authors be held
//   liable for any damages arising from the use of this software. Permission is granted to anyone to use this software
//   for any purpose, including commercial applications, and to alter it and redistribute it freely, subject to the
//   following restrictions: 1. The origin of this software must not be misrepresented; you must not claim that you wrote
//   the original software. If you use this software in a product, an acknowledgment in the product documentation would be
//   appreciated but is not required. 2. Altered source versions must be plainly marked as such, and must not be
//   misrepresented as being the original software. 3. This notice may not be removed or altered from any source
//   distribution.
#include "tone_curve.glsl"
#include "colour_look.glsl"

layout(set = 0, binding = 0) uniform sampler2D scene;
layout(set = 0, binding = 1) uniform sampler2D glow;   // bloom.hpp
layout(set = 0, binding = 2) uniform sampler2D found;  // occlusion.hpp
layout(set = 0, binding = 3) uniform sampler2D depths;
layout(push_constant) uniform Settings {
    float exposure;
    /// 0 leaves it as it is
    float sharpness;
    /// 1 to smooth its edges
    int smoothing;
    /// 1 if bright things glow
    int glowing;
    /// Creases are darkened; a depth is this over the distance (m). 0 if they aren't
    float nearest;
    /// At speed: away from the middle the picture is blurred, and darker. 0 to 1
    float speedBlur;
    float darkening;
    /// 1 if the colours are changed
    int looks;
    ColourLook look;
};
layout(location = 0) out vec4 outColour;

const float LEAST_EDGE = 0.0312;
const float LEAST_EDGE_SHARE = 0.125;
const float WITHIN_PIXEL = 0.75;
const int STEPS = 12;

/// How much of the light that bright things spread is added
const float GLOW = 0.4;
/// Creases are darkened less from here to here (m): far away, and right before the eye, where the walls of a cockpit
/// are; and less where it is this bright
const vec2 CREASES_FAR = vec2(40.0, 110.0);
const vec2 CREASES_NEAR = vec2(0.4, 1.8);
const float CREASES_LEAST = 0.25;
const vec2 CREASES_BRIGHT = vec2(2.5, 8.0);
/// At speed, from the middle (0) to the corners (1): the blur's length as a share of the way to the middle, and how
/// much darker the corners get
const float STREAK = 0.14;
const float STREAKS_FROM = 0.3;
const int STREAK_STEPS = 10;
const float DARKER_FROM = 0.35;
const float DARKEST = 0.6;

vec3 usable(vec3 light) {
    return any(isnan(light)) || any(isinf(light)) ? vec3(0.0) : max(light, vec3(0.0));
}

/// @param at in pixels: a pixel's middle is at a half
vec3 sceneAt(vec2 at) {
    return usable(textureLod(scene, at / vec2(textureSize(scene, 0)), 0.0).rgb);
}

float luminance(vec3 light) {
    return dot(light, vec3(0.2126, 0.7152, 0.0722));
}

/// About as bright as the screen will show it, 0 to 1
float seen(vec3 light) {
    float y = luminance(light);
    return sqrt(y / (1.0 + y));
}

vec3 squeezed(vec3 light) {
    return light / (1.0 + luminance(light));
}

vec3 unsqueezed(vec3 light) {
    return light / max(1.0 - luminance(light), 1e-3);
}

/// How far the i-th step along an edge goes, in pixels
float strideOf(int i) {
    return i < 5 ? 1.0 : i == 5 ? 1.5 : i < 10 ? 2.0 : i == 10 ? 4.0 : 8.0;
}

/// The pixel at `at`, mixed with its neighbour across the edge that runs through it, if one does
vec3 smoothedEdges(vec2 at, vec3 own) {
    float here = seen(own);
    float down = seen(sceneAt(at + vec2(0.0, 1.0)));
    float up = seen(sceneAt(at + vec2(0.0, -1.0)));
    float left = seen(sceneAt(at + vec2(-1.0, 0.0)));
    float right = seen(sceneAt(at + vec2(1.0, 0.0)));
    float most = max(here, max(max(down, up), max(left, right)));
    float range = most - min(here, min(min(down, up), min(left, right)));
    if (range < max(LEAST_EDGE, most * LEAST_EDGE_SHARE))
        return own;
    float downLeft = seen(sceneAt(at + vec2(-1.0, 1.0)));
    float upRight = seen(sceneAt(at + vec2(1.0, -1.0)));
    float upLeft = seen(sceneAt(at + vec2(-1.0, -1.0)));
    float downRight = seen(sceneAt(at + vec2(1.0, 1.0)));

    float level = abs(downLeft + upLeft - 2.0 * left) + 2.0 * abs(down + up - 2.0 * here) +
                  abs(downRight + upRight - 2.0 * right);
    float upright = abs(upLeft + upRight - 2.0 * up) + 2.0 * abs(left + right - 2.0 * here) +
                    abs(downLeft + downRight - 2.0 * down);
    bool isLevel = level >= upright;
    // Across the edge, first to the side called one: down, or left
    vec2 towardsOne = isLevel ? vec2(0.0, 1.0) : vec2(-1.0, 0.0);
    float one = isLevel ? down : left;
    float two = isLevel ? up : right;
    bool oneIsSteeper = abs(one - here) >= abs(two - here);
    vec2 across = oneIsSteeper ? towardsOne : -towardsOne;
    float middle = 0.5 * ((oneIsSteeper ? one : two) + here);
    float enough = 0.25 * max(abs(one - here), abs(two - here));

    // Along the edge both ways, to where it ends
    vec2 along = isLevel ? vec2(1.0, 0.0) : vec2(0.0, -1.0);
    vec2 edge = at + 0.5 * across;
    float back = strideOf(0);
    float ahead = strideOf(0);
    float endBack = seen(sceneAt(edge - along * back)) - middle;
    float endAhead = seen(sceneAt(edge + along * ahead)) - middle;
    bool foundBack = abs(endBack) >= enough;
    bool foundAhead = abs(endAhead) >= enough;
    if (!foundBack)
        back += strideOf(1);
    if (!foundAhead)
        ahead += strideOf(1);
    for (int i = 2; i < STEPS && !(foundBack && foundAhead); i++) {
        if (!foundBack)
            endBack = seen(sceneAt(edge - along * back)) - middle;
        if (!foundAhead)
            endAhead = seen(sceneAt(edge + along * ahead)) - middle;
        foundBack = abs(endBack) >= enough;
        foundAhead = abs(endAhead) >= enough;
        if (!foundBack)
            back += strideOf(i);
        if (!foundAhead)
            ahead += strideOf(i);
    }
    float nearerEnd = back < ahead ? endBack : endAhead;
    bool crosses = (nearerEnd < 0.0) != (here < middle);
    float share = crosses ? 0.5 - min(back, ahead) / (back + ahead) : 0.0;

    // A thing smaller than a pixel
    float around = (2.0 * (down + up + left + right) + downLeft + upLeft + downRight + upRight) / 12.0;
    float alone = smoothstep(0.0, 1.0, abs(around - here) / range);
    share = max(share, alone * alone * WITHIN_PIXEL);

    // Mixed as the screen will show them: beside a bright sky, a pole's share would hardly count
    return unsqueezed(mix(squeezed(own), squeezed(sceneAt(at + across)), share));
}

/// @param own the scene's pixel at `at`; `light` is what became of it
vec3 sharpened(vec2 at, vec3 own, vec3 light) {
    float y = luminance(own);
    if (y <= 1e-4)
        return light;
    // Not where the edges were just smoothed
    float changed = length(light - own) / max(0.25, length(light) + length(own));
    float strength = sharpness * (1.0 - smoothstep(0.08, 0.28, changed));
    if (strength <= 0.001)
        return light;
    float here = seen(own);
    float up = seen(sceneAt(at + vec2(0.0, -1.0)));
    float down = seen(sceneAt(at + vec2(0.0, 1.0)));
    float left = seen(sceneAt(at + vec2(-1.0, 0.0)));
    float right = seen(sceneAt(at + vec2(1.0, 0.0)));
    float least = min(here, min(min(up, down), min(left, right)));
    float most = max(here, max(max(up, down), max(left, right)));
    float room = sqrt(clamp(min(least, 1.0 - most) / max(most, 1e-4), 0.0, 1.0));
    float weight = -0.2 * strength * room;
    float sharp = clamp((here + weight * (up + down + left + right)) / (1.0 + 4.0 * weight), 0.0, 0.995);
    float wanted = sharp * sharp / max(1.0 - sharp * sharp, 1e-4);
    return light * clamp(wanted / y, 0.65, 1.5);
}

/// Streaks towards the middle of the picture, longest in the corners
/// @return false where they are shorter than a pixel
bool blurredBySpeed(vec2 at, out vec3 light) {
    vec2 size = vec2(textureSize(scene, 0));
    vec2 fromMiddle = at - 0.5 * size;
    float outwards = length(fromMiddle) / (0.5 * length(size));
    float share = speedBlur * STREAK * smoothstep(STREAKS_FROM, 1.0, outwards);
    if (share * length(fromMiddle / size) * min(size.x, size.y) < 0.75)
        return false;
    // Each pixel starts a little further on, so that a long streak looks like grain, not like copies
    float start = fract(52.9829189 * fract(dot(at, vec2(0.06711056, 0.00583715))));
    light = vec3(0.0);
    for (int i = 0; i < STREAK_STEPS; i++)
        light += sceneAt(at - fromMiddle * share * (float(i) + start) / float(STREAK_STEPS));
    light /= float(STREAK_STEPS);
    return true;
}

/// What is left of the light in a crease, from the half-size picture: of its four nearest pixels, those as far away count
/// @param light bright things keep theirs
float leftInCreases(vec3 light) {
    float depth = texelFetch(depths, ivec2(gl_FragCoord.xy), 0).r;
    if (depth <= 1e-7)
        return 1.0;
    float far = nearest / depth;
    vec2 size = vec2(textureSize(found, 0));
    vec2 at = gl_FragCoord.xy / vec2(textureSize(scene, 0)) * size - 0.5;
    vec2 between = fract(at);
    float sum = 0.0;
    float weights = 0.0;
    for (int y = 0; y < 2; y++)
        for (int x = 0; x < 2; x++) {
            vec2 other = textureLod(found, (floor(at) + 0.5 + vec2(x, y)) / size, 0.0).rg;
            float w = (x == 0 ? 1.0 - between.x : between.x) * (y == 0 ? 1.0 - between.y : between.y) /
                      (0.02 + abs(other.g - far) / max(far, 0.1));
            sum += other.r * w;
            weights += w;
        }
    float share = (1.0 - smoothstep(CREASES_FAR.x, CREASES_FAR.y, far)) *
                  mix(CREASES_LEAST, 1.0, smoothstep(CREASES_NEAR.x, CREASES_NEAR.y, far)) *
                  (1.0 - smoothstep(CREASES_BRIGHT.x, CREASES_BRIGHT.y, luminance(light)));
    return mix(1.0, weights > 0.0 ? sum / weights : 1.0, share);
}

void main() {
    vec3 own = usable(texelFetch(scene, ivec2(gl_FragCoord.xy), 0).rgb);
    vec3 light = own;
    if (!(speedBlur > 0.0 && blurredBySpeed(gl_FragCoord.xy, light)))
        light = smoothing != 0 ? smoothedEdges(gl_FragCoord.xy, own) : own;
    if (nearest > 0.0)
        light *= leftInCreases(light);
    vec2 uv = gl_FragCoord.xy / vec2(textureSize(scene, 0));
    if (glowing != 0) {
        vec3 more = textureLod(glow, uv, 0.0).rgb * GLOW;
        light += more - min(light * more, 1.0);
    }
    if (sharpness > 0.001)
        light = sharpened(gl_FragCoord.xy, own, light);
    vec3 shown = toneMapped(light * exposure);
    if (looks != 0)
        shown = pow(looked(pow(shown, vec3(1.0 / 2.2)), look), vec3(2.2));
    if (darkening > 0.0) {
        float outwards = length((uv - 0.5) * 2.0) * 0.70710678;
        // As the eye sees it
        shown *= pow(1.0 - smoothstep(DARKER_FROM, 1.0, outwards) * DARKEST * darkening, 2.2);
    }
    outColour = vec4(shown, 1.0);
}
