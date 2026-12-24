#version 460

layout(set = 0, binding = 0) uniform sampler2D shade;
layout(push_constant) uniform Part {
    mat4 toPicture;
    vec2 half_;
    float darkness;
};
layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 outColour;

void main() {
    // Black, so that only how much of it covers the road is left
    outColour = vec4(0.0, 0.0, 0.0, texture(shade, uv).a * darkness);
}
