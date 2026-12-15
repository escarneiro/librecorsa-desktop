#version 460

// Two overlapping triangles, the near one drawn first: the far one only stays behind it if depth works.
// Depth runs from 1 (near) to 0 (far away).
const vec3 POSITIONS[6] = vec3[](
    vec3(-0.1, -0.7, 0.75), vec3(0.5, 0.5, 0.75), vec3(-0.7, 0.5, 0.75),
    vec3(0.1, -0.5, 0.25), vec3(0.8, -0.3, 0.25), vec3(0.2, 0.8, 0.25));
const vec3 COLOURS[6] = vec3[](
    vec3(1.0, 0.0, 0.0), vec3(0.0, 1.0, 0.0), vec3(0.0, 0.0, 1.0),
    vec3(1.0, 1.0, 1.0), vec3(1.0, 1.0, 1.0), vec3(1.0, 1.0, 1.0));

layout(location = 0) out vec3 colour;

void main() {
    gl_Position = vec4(POSITIONS[gl_VertexIndex], 1.0);
    colour = COLOURS[gl_VertexIndex];
}
