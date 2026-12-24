#version 460
#extension GL_GOOGLE_include_directive : require

// From the scene's light to a picture of the same size: its edges smoothed, if it has one sample for each pixel, then
// sharpened, then what a screen can show. As the web version's HdrFxaaEffect and RcasEffect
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

layout(set = 0, binding = 0) uniform sampler2D scene;
layout(push_constant) uniform Settings {
    float exposure;
    /// 0 leaves it as it is
    float sharpness;
    /// 1 to smooth its edges
    int smoothing;
};
layout(location = 0) out vec4 outColour;

const float LEAST_EDGE = 0.0312;
const float LEAST_EDGE_SHARE = 0.125;
const float WITHIN_PIXEL = 0.75;
const int STEPS = 12;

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

void main() {
    vec3 own = usable(texelFetch(scene, ivec2(gl_FragCoord.xy), 0).rgb);
    vec3 light = smoothing != 0 ? smoothedEdges(gl_FragCoord.xy, own) : own;
    if (sharpness > 0.001)
        light = sharpened(gl_FragCoord.xy, own, light);
    outColour = vec4(toneMapped(light * exposure), 1.0);
}
