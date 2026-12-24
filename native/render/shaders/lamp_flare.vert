#version 460

// The glare around a lamp, facing the camera
layout(push_constant) uniform Flare {
    vec4 middle;
    vec4 right;
    vec4 up;
    vec4 light;
};
layout(location = 0) out vec2 outAt;

void main() {
    outAt = vec2((gl_VertexIndex & 1) * 2 - 1, (gl_VertexIndex >> 1) * 2 - 1);
    gl_Position = middle + right * outAt.x + up * outAt.y;
}
