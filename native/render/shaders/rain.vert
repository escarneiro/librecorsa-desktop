#version 460
#extension GL_GOOGLE_include_directive : require

// A streak of rain, from src/lib/render/rain-fx.ts: each falls for ever through a box that goes with the camera
#include "rain_clip.glsl"

layout(set = 0, binding = 0) uniform Rain { // RainFrame
    mat4 toPicture;
    mat4 toCar;
    vec4 eye;
    vec4 velocity;
    vec4 wind;
    vec4 around;
    vec4 toSun;
    vec4 sun;
    vec4 low;
    vec4 high;
    vec4 glass;
    vec4 beamAt[4];
    vec4 beamAim[4];
};
/// Its place in the box, 0 to 1 each way, and 1 for one of the farther ones
layout(location = 0) in vec4 seed;
layout(location = 0) out vec2 outAt;
layout(location = 1) out vec4 outColour;

/// The near and the far streaks' boxes (m)
const vec3 NEAR_BOX = vec3(26.0, 14.0, 26.0);
const vec3 FAR_BOX = vec3(80.0, 30.0, 80.0);
/// m/s
const float FALLS = 9.0;
/// A streak at 20 m/s (m)
const float LONG = 0.55;
/// Half as wide as a drop (m)
const float HALF_DROP = 0.0008;

/// What a headlight gives a drop: drops send it on mostly forwards, so it is brightest looking along the beam
vec3 beamLight(vec3 at, vec3 looking, vec4 from, vec4 aim) {
    if (from.w <= 0.0)
        return vec3(0.0);
    vec3 way = at - from.xyz;
    float far = length(way);
    if (far > from.w || far < 0.05)
        return vec3(0.0);
    float cone = smoothstep(0.82, 0.96, dot(way / far, aim.xyz));
    float left = 1.0 - far / from.w;
    float forwards = 0.45 + 1.6 * pow(max(dot(looking, aim.xyz), 0.0), 4.0);
    return vec3(1.0, 0.96, 0.88) * (aim.w * cone * left * left * forwards);
}

void hide() {
    outAt = vec2(0.0);
    outColour = vec4(0.0);
    gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
}

void main() {
    bool distant = seed.w > 0.5;
    vec3 box = distant ? FAR_BOX : NEAR_BOX;
    float falls = FALLS * (0.85 + 0.3 * seed.x);
    vec3 head = seed.xyz * box;
    head.y = mod(head.y - eye.w * falls, box.y) + eye.y - 0.5 * box.y;
    head.xz += wind.xy * eye.w * 0.35;
    // Round the camera, so that the box follows it but the streaks don't
    head.xz = mod(head.xz - eye.xz + 0.5 * box.xz, box.xz) - 0.5 * box.xz + eye.xz;
    vec3 moves = vec3(wind.x, -falls, wind.y) - velocity.xyz;
    float speed = max(length(moves), 0.001);
    vec3 along = moves / speed;
    vec3 tail = head + along * LONG * clamp(speed / 20.0, 0.6, 3.0);

    float reach = 0.5 * box.x;
    if (length(0.5 * (head + tail) - eye.xyz) > reach + 1.5) {
        hide();
        return;
    }
    vec2 seen = around.w > 0.5 ? outsideCabin((toCar * vec4(head, 1.0)).xyz, (toCar * vec4(tail, 1.0)).xyz, low.xyz,
                                              high.xyz, glass)
                               : vec2(0.0, 1.0);
    if (seen.y <= seen.x) {
        hide();
        return;
    }

    vec2 corner = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1);
    vec3 at = mix(head, tail, mix(seen.x, seen.y, corner.y));
    vec3 toEye = eye.xyz - at;
    float far = max(length(toEye), 0.05);
    vec3 side = cross(along, toEye / far);
    float across = length(side);
    side = across > 1e-4 ? side / across : vec3(1.0, 0.0, 0.0);
    // Never thinner than about a pixel, and as much fainter
    float halfWide = max(HALF_DROP, far * velocity.w * (distant ? 0.9 : 0.6));
    outAt = vec2(corner.x * 2.0 - 1.0, corner.y);
    at += side * (outAt.x * halfWide);
    gl_Position = toPicture * vec4(at, 1.0);

    // None right before the lens; and the far ones begin where the near ones end
    float shows = smoothstep(0.6, 2.0, far) * (1.0 - smoothstep(0.7 * reach, reach, far));
    if (distant)
        shows *= smoothstep(0.35 * NEAR_BOX.x, 0.5 * NEAR_BOX.x, far);
    shows *= clamp(HALF_DROP / halfWide, distant ? 0.25 : 0.45, 1.0);

    vec3 looking = -toEye / far;
    vec3 light = around.rgb + sun.rgb * pow(max(dot(looking, toSun.xyz), 0.0), 6.0);
    vec3 beams = vec3(0.0);
    for (int i = 0; i < 4; i++)
        beams += beamLight(at, looking, beamAt[i], beamAim[i]);
    outColour = vec4(light + beams * wind.w, shows * wind.z);
}
