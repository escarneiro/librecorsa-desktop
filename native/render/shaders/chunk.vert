#version 460

// A thrown stone, clod or blade of grass, matt and lit by the sun and the sky (the web's DebrisPool). Its sides are
// flat, so each corner knows the light on the whole side.
layout(push_constant) uniform Light {
    mat4 toPicture;
    vec4 toSun;
    vec4 sun;
    vec4 fromAbove;
    vec4 fromBelow;
};
layout(location = 0) in vec3 corner;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec3 at;
layout(location = 3) in vec3 size;
layout(location = 4) in vec4 turn;
layout(location = 5) in vec3 colour;
layout(location = 0) out vec3 outLight;

vec3 turned(vec3 v) {
    return v + 2.0 * cross(turn.xyz, cross(turn.xyz, v) + turn.w * v);
}

void main() {
    gl_Position = toPicture * vec4(at + turned(corner * size), 1.0);
    vec3 n = normalize(turned(normal / max(size, vec3(1e-6))));
    vec3 light = max(dot(n, toSun.xyz), 0.0) * sun.rgb + mix(fromBelow.rgb, fromAbove.rgb, 0.5 * n.y + 0.5);
    outLight = colour * light / 3.14159265358979;
}
