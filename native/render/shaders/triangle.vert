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

layout(push_constant) uniform Constants {
    float angle;  // Of the near triangle
    float aspect; // Width over height
};

const vec2 CENTRE = vec2(-0.1, -0.1);

void main() {
    vec3 p = POSITIONS[gl_VertexIndex];
    if (gl_VertexIndex < 3) {
        vec2 d = p.xy - CENTRE;
        p.xy = CENTRE + vec2(cos(angle) * d.x - sin(angle) * d.y, sin(angle) * d.x + cos(angle) * d.y);
    }
    gl_Position = vec4(p.x / aspect, p.yz, 1.0);
    colour = COLOURS[gl_VertexIndex];
}
