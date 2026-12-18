#version 460

// One triangle that covers the whole picture, behind everything (depth 0 is the farthest)
layout(location = 0) out vec2 at; // -1 to 1, to the right and down

void main() {
    vec2 corner = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
    at = corner * 2.0 - 1.0;
    gl_Position = vec4(at, 0.0, 1.0);
}
