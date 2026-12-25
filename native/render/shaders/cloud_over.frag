#version 460
#extension GL_GOOGLE_include_directive : require

// The clouds over the finished scene (the web's CLOUDS_COMPOSITE_PATCHES)

layout(set = 0, binding = 0) uniform sampler2D clouds; // Their light, and how much they cover
layout(set = 0, binding = 1) uniform sampler2D depths; // Nearest / distance; 0 for the sky
layout(push_constant) uniform View {
    // As in haze.frag; `right` also has the nearest distance (m), `up` the eye's height
    vec4 right;
    vec4 up;
    vec4 back;
    vec4 glow; // What the ground lights them with by night; w: brings their light to the scene's brightness
    float grey;
    float haze; // How much the haze among them covers in a metre
    float under; // Lower than this nothing has clouds before it (m)
};
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 outColour;

const vec3 CLOUD_GREY = vec3(0.6866853124353135, 0.7230551289219693, 0.7605245046752924);
const vec3 EYE = vec3(0.2126, 0.7152, 0.0722);
/// By how much the globe falls away under something, for the square of how far it is
const float FALLS = 7.85e-8;

void main() {
    vec4 seen = textureLod(clouds, at * 0.5 + 0.5, 0.0);
    float depth = texelFetch(depths, ivec2(gl_FragCoord.xy), 0).r;
    if (depth > 0.0) {
        vec3 way = at.x * right.xyz - at.y * up.xyz - back.xyz;
        float ahead = right.w / depth;
        float far = length(way) * ahead;
        float height = up.w + way.y * ahead + far * far * FALLS;
        // Its edges would take what is behind them, as the clouds are found with fewer pixels
        if (max(up.w, height) < under)
            seen *= min(1.0, (1.0 - exp(-haze * far)) / max(seen.a, 1e-6));
    }
    if (any(isnan(seen)) || any(isinf(seen)))
        seen = vec4(0.0);
    vec3 light = seen.rgb * glow.w;
    light = mix(light, dot(light, EYE) * CLOUD_GREY, grey) + glow.rgb * seen.a;
    outColour = vec4(light, seen.a);
}
