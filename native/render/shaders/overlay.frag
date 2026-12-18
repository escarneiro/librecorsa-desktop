#version 460
#extension GL_EXT_samplerless_texture_functions : require

// The interface, drawn over the scene pixel for pixel. Its colours are sRGB and already multiplied by their alpha;
// blending happens on linear ones.
layout(set = 0, binding = 0) uniform texture2D overlay;
layout(location = 0) out vec4 outColour;

vec3 linearFrom(vec3 srgb) {
    return mix(srgb / 12.92, pow((srgb + 0.055) / 1.055, vec3(2.4)), greaterThan(srgb, vec3(0.04045)));
}

void main() {
    vec4 c = texelFetch(overlay, ivec2(gl_FragCoord.xy), 0);
    // Where it is fully transparent this adds nothing; the limit only avoids dividing by 0
    vec3 srgb = min(c.rgb / max(c.a, 1.0 / 255.0), vec3(1.0));
    outColour = vec4(linearFrom(srgb) * c.a, c.a);
}
