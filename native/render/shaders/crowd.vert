#version 460
#extension GL_GOOGLE_include_directive : require
#include "model.glsl"

// Someone in the stands or at a marshal post, after the web's crowds.ts: a figure of twelve boxes, whose corners know
// which part of the body they are on. It sits, gets up, claps, waves and cheers when a car comes near, and looks after
// it. The thirteenth part is a camera's flash.

const int CARS = 6;
layout(set = 1, binding = 0) uniform Crowd {
    // Where the nearest are; w is 1 for one that is there
    vec4 cars[CARS];
    // x: the clock (s); y: how much of the night it is for cameras to flash, 0 to 1
    vec4 now;
};
// The figure's (FigureCorner): facing +z, standing on the origin; part and tone
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 facing;
layout(location = 2) in vec2 rig;
// The person's (SeenSpectator): place and yaw; seed, kind, size and flashes; shirt and trousers
layout(location = 3) in vec4 stands;
layout(location = 4) in vec4 look;
layout(location = 5) in vec4 dress;
layout(location = 0) out vec3 outNormal;
layout(location = 1) out vec3 outPlace;
layout(location = 2) flat out vec3 outColour;
layout(location = 3) flat out float outFlash;

// The body's parts: head and arms apart, the torso is 0
const float HEAD = 1.0;
const float LEFT_FOREARM = 3.0;
const float RIGHT_ARM = 4.0;
const float RIGHT_FOREARM = 5.0;
const float LEFT_SHIN = 7.0;
const float RIGHT_THIGH = 8.0;
const float RIGHT_SHIN = 9.0;

float chanceOf(float n) {
    return fract(sin(n) * 43758.5453);
}

vec3 aboutX(vec3 v, float a) {
    float c = cos(a);
    float s = sin(a);
    return vec3(v.x, v.y * c - v.z * s, v.y * s + v.z * c);
}

vec3 aboutY(vec3 v, float a) {
    float c = cos(a);
    float s = sin(a);
    return vec3(v.x * c + v.z * s, v.y, -v.x * s + v.z * c);
}

vec3 aboutZ(vec3 v, float a) {
    float c = cos(a);
    float s = sin(a);
    return vec3(v.x * c - v.y * s, v.x * s + v.y * c, v.z);
}

float is(float a, float b) {
    return abs(a - b) < 0.1 ? 1.0 : 0.0;
}

void main() {
    float part = rig.x;
    float tone = rig.y;
    float seed = look.x;
    float seated = is(look.y, 0.0);
    float marshal = is(look.y, 2.0);
    float onlyFlash = is(look.y, 3.0);
    float t = now.x + seed * 37.0;

    // The nearest car
    float away = 1e4;
    vec3 toCar = vec3(0.0, 0.0, 1.0);
    for (int i = 0; i < CARS; i++) {
        vec3 to = cars[i].xyz - stands.xyz;
        float far = length(to) + (1.0 - cars[i].w) * 1e4;
        if (far < away) {
            away = far;
            toCar = to;
        }
    }
    float excited = 1.0 - smoothstep(12.0, 80.0, away);
    float reacts = clamp((excited - chanceOf(seed * 91.7) * 0.7) * 2.5, 0.0, 1.0) * (1.0 - marshal);
    float sits = seated * (1.0 - reacts * step(0.35, fract(seed * 5.3)));
    float does = floor(fract(seed * 13.1) * 4.0);
    float claps = is(does, 0.0) * reacts;
    float waves = is(does, 1.0) * reacts;
    float cheers = is(does, 2.0) * reacts;

    // Arms hang and sway, or rest on the lap
    float arm = mix(mix(0.05 * sin(t * 0.7), -0.35, sits), -0.8, claps);
    float forearm = mix(mix(-0.15, -1.1, sits), -0.6, claps);
    float side = part >= RIGHT_ARM - 0.5 && part <= RIGHT_FOREARM + 0.5 || part >= RIGHT_THIGH - 0.5 ? 1.0 : -1.0;
    float armOut = side * (0.08 + 2.7 * cheers) + (side > 0.0 ? 2.5 * waves : 0.0);
    float clapping = -side * (0.5 + 0.35 * (0.5 + 0.5 * sin(t * 15.0))) * claps;
    float shaking = 0.2 * sin(t * 7.0) * cheers + (side > 0.0 ? 0.4 * sin(t * 9.0) * waves : 0.0);
    float jump = max(0.0, sin(t * 8.5)) * 0.1 * cheers * (1.0 - sits);
    // The head looks after the car, and the body turns a little with it
    vec3 there = aboutY(toCar, -stands.w);
    float looks = clamp(atan(there.x, there.z), -1.3, 1.3) * (1.0 - smoothstep(60.0, 250.0, away));
    float turns = looks * 0.35 * (1.0 - 0.5 * sits);
    float leans = 0.08 * reacts;

    float isArm = part > 1.5 && part < 5.5 ? 1.0 : 0.0;
    float isForearm = is(part, LEFT_FOREARM) + is(part, RIGHT_FOREARM);
    float isLeg = part > 5.5 && part < 9.5 ? 1.0 : 0.0;
    float isShin = is(part, LEFT_SHIN) + is(part, RIGHT_SHIN);
    float isFlash = part > 9.5 ? 1.0 : 0.0;
    float isUpper = 1.0 - isLeg;

    // Each joint in turn, from the hand inwards
    vec3 p = position;
    vec3 n = facing;
    vec3 elbow = vec3(0.245 * side, 1.13, 0.0);
    p = elbow + aboutY(aboutZ(aboutX(p - elbow, forearm * isForearm), shaking * isForearm), clapping * isForearm);
    n = aboutY(aboutZ(aboutX(n, forearm * isForearm), shaking * isForearm), clapping * isForearm);
    vec3 shoulder = vec3(0.245 * side, 1.42, 0.0);
    p = shoulder + aboutZ(aboutX(p - shoulder, arm * isArm), armOut * isArm);
    n = aboutZ(aboutX(n, arm * isArm), armOut * isArm);
    float isHead = is(part, HEAD);
    p = aboutY(p, looks * isHead);
    n = aboutY(n, looks * isHead);
    const vec3 HIPS = vec3(0.0, 0.9, 0.0);
    p = HIPS + aboutY(aboutX(p - HIPS, leans * isUpper), turns * isUpper);
    n = aboutY(aboutX(n, leans * isUpper), turns * isUpper);
    float bent = 1.45 * sits;
    vec3 knee = vec3(0.09 * side, 0.48, 0.0);
    p = knee + aboutX(p - knee, bent * isShin);
    n = aboutX(n, bent * isShin);
    vec3 hip = vec3(0.09 * side, 0.92, 0.0);
    p = hip + aboutX(p - hip, -bent * isLeg);
    n = aboutX(n, -bent * isLeg);
    p += vec3(0.0, jump - 0.8 * sits, -0.12 * sits);
    // Of a place that only flashes the figure is a point
    p *= 1.0 - onlyFlash;
    vec3 place = stands.xyz + aboutY(p * look.z, stands.w);
    vec3 normal = aboutY(n, stands.w);

    // The flash: a small diamond at the head that faces the eye, for a twelfth of a second
    float slot = floor(now.x * 12.0 + seed * 7.0);
    // The chance is exactly 0 now and then, and so some flash by day in the web: not here
    float lit = chanceOf(slot * 1.37 + seed * 113.0) < now.y * look.w * (0.0015 + 0.025 * excited) ? 1.0 : 0.0;
    if (isFlash > 0.0) {
        vec3 at = stands.xyz + aboutY(vec3(0.0, 1.62 - 0.8 * sits, 0.28) * look.z * (1.0 - onlyFlash), stands.w);
        vec3 toEye = normalize(eye.xyz - at);
        vec3 across = normalize(cross(vec3(0.0, 1.0, 0.0), toEye) + vec3(1e-4, 0.0, 0.0));
        float size = lit * 0.07 * (1.0 + length(eye.xyz - at) / 45.0);
        place = at + (across * position.x + cross(toEye, across) * position.y) * size;
        normal = toEye;
    }

    vec3 skin = mix(vec3(0.63, 0.42, 0.3), vec3(0.12, 0.06, 0.035), chanceOf(seed * 3.1));
    vec3 trousers = dress.w > 1.5 ? dress.rgb : mix(vec3(0.02, 0.03, 0.06), vec3(0.35, 0.3, 0.22), dress.w);
    vec3 hair = mix(vec3(0.01, 0.008, 0.006), vec3(0.35, 0.22, 0.08), pow(chanceOf(seed * 5.7), 3.0));
    outColour = tone < 0.5 ? skin : tone < 1.5 ? dress.rgb : tone < 2.5 ? trousers : tone < 3.5 ? hair : vec3(0.0);
    outFlash = isFlash * lit;
    outNormal = normal;
    outPlace = place;
    gl_Position = viewProjection * vec4(place, 1.0);
}
