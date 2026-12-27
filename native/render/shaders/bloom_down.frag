#version 460

// A copy half the size, blurred so that nothing flickers in it.
// This filter is from the postprocessing library (its convolution.downsampling.frag), altered:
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
layout(set = 0, binding = 0) uniform sampler2D larger;
layout(location = 0) in vec2 at; // -1 to 1
layout(location = 0) out vec4 outLight;

vec2 texel = 1.0 / vec2(textureSize(larger, 0));

/// Nothing glows in from outside the picture
vec3 lightAt(vec2 off) {
    vec2 uv = at * 0.5 + 0.5 + off * texel;
    return all(greaterThanEqual(uv, vec2(0.0))) && all(lessThanEqual(uv, vec2(1.0))) ? textureLod(larger, uv, 0.0).rgb : vec3(0.0);
}

void main() {
    vec3 inner = lightAt(vec2(-1.0, 1.0)) + lightAt(vec2(1.0, 1.0)) + lightAt(vec2(-1.0, -1.0)) + lightAt(vec2(1.0, -1.0));
    vec3 outer = lightAt(vec2(0.0));
    for (int y = -2; y <= 2; y += 2)
        for (int x = -2; x <= 2; x += 2)
            if (x != 0 || y != 0)
                outer += lightAt(vec2(x, y));
    outLight = vec4(0.125 * inner + 0.05556 * outer, 1.0);
}
