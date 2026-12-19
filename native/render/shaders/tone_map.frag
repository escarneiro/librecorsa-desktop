#version 460
#extension GL_EXT_samplerless_texture_functions : require
#extension GL_GOOGLE_include_directive : require

// The scene as the screen shows it, blurred behind the interface's panes of glass, with the interface over it. The
// interface is blended in sRGB values, as a browser lays a page over its canvas.
#include "tone_curve.glsl"
#include "glass.glsl"

layout(set = 0, binding = 0) uniform texture2D scene;
/// Quarter size, made by glass_down.frag and glass_blur.frag
layout(set = 1, binding = 0) uniform sampler2D blurred;
/// The interface: sRGB colours multiplied by their alpha (overlay.hpp)
layout(set = 2, binding = 0) uniform texture2D overlay;
layout(push_constant) uniform Settings {
    float exposure;
};
layout(location = 0) out vec4 outColour;

vec3 linearFrom(vec3 srgb) {
    srgb = clamp(srgb, 0.0, 1.0);
    return mix(srgb / 12.92, pow((srgb + 0.055) / 1.055, vec3(2.4)), greaterThan(srgb, vec3(0.04045)));
}

vec3 srgbFrom(vec3 linear) {
    return mix(linear * 12.92, 1.055 * pow(linear, vec3(1.0 / 2.4)) - 0.055, greaterThan(linear, vec3(0.0031308)));
}

void main() {
    vec3 colour = toneMapped(texelFetch(scene, ivec2(gl_FragCoord.xy), 0).rgb * exposure);
    float glass = underGlass(gl_FragCoord.xy);
    if (glass > 0.0) {
        // Each texel of the blurred picture is the average of 4 by 4 pixels
        vec2 at = gl_FragCoord.xy / (4.0 * vec2(textureSize(blurred, 0)));
        colour = mix(colour, texture(blurred, at).rgb, glass);
    }
    vec4 over = texelFetch(overlay, ivec2(gl_FragCoord.xy), 0);
    colour = linearFrom(srgbFrom(colour) * (1.0 - over.a) + over.rgb);
    outColour = vec4(colour, 1.0);
}
