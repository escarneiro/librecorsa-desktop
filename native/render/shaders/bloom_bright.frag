#version 460

// What is bright enough to glow
layout(set = 0, binding = 0) uniform sampler2D scene;
layout(push_constant) uniform Settings {
    float from;
};
layout(location = 0) out vec4 outLight;

/// From not at all to wholly, over this much more light
const float SOFT = 0.1;

void main() {
    vec3 light = texelFetch(scene, ivec2(gl_FragCoord.xy), 0).rgb;
    // One broken pixel would be blurred over the whole picture. By its bits, as a driver may leave out isnan
    if (any(equal(floatBitsToUint(light) & 0x7f800000u, uvec3(0x7f800000u))))
        light = vec3(0.0);
    float y = dot(light, vec3(0.2126729, 0.7151522, 0.0721750));
    outLight = vec4(light * smoothstep(from, from + SOFT, y), 1.0);
}
