#version 460

// The copy half the size, blurred, mixed with the one of this size.
// This filter is from the postprocessing library (its convolution.upsampling.frag), altered:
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
layout(set = 0, binding = 0) uniform sampler2D smaller;
layout(set = 0, binding = 1) uniform sampler2D same;
layout(location = 0) in vec2 at; // -1 to 1
layout(location = 0) out vec4 outLight;

/// How much of it is the wider glow
const float WIDE = 0.7;

void main() {
    vec2 uv = at * 0.5 + 0.5;
    vec2 texel = 1.0 / vec2(textureSize(smaller, 0));
    vec3 wide = vec3(0.0);
    for (int y = -1; y <= 1; y++)
        for (int x = -1; x <= 1; x++)
            wide += textureLod(smaller, uv + vec2(x, y) * texel, 0.0).rgb * (x == 0 ? 0.5 : 0.25) * (y == 0 ? 0.5 : 0.25);
    outLight = vec4(mix(textureLod(same, uv, 0.0).rgb, wide, WIDE), 1.0);
}
