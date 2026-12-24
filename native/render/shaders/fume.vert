#version 460

// A flame's cone or a spark of a car (the web's car-ext-particles.ts)
layout(push_constant) uniform View {
    /// From the car's model
    mat4 toPicture;
};
layout(location = 0) in vec3 corner;
layout(location = 1) in vec2 on;
layout(location = 2) in vec3 at;
layout(location = 3) in vec3 size;
layout(location = 4) in vec4 turn;
layout(location = 5) in vec4 colour;
layout(location = 0) out vec2 outOn;
layout(location = 1) out vec4 outColour;

void main() {
    vec3 v = corner * size;
    gl_Position = toPicture * vec4(at + v + 2.0 * cross(turn.xyz, cross(turn.xyz, v) + turn.w * v), 1.0);
    outOn = on;
    outColour = colour;
}
