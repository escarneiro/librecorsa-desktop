#version 460

// A flat rectangle on the road under a car
layout(push_constant) uniform Part {
    // From the car's own axes (x to its left, z forward) to the picture, over the road's height under it
    mat4 toPicture;
    // Across and along the car, half of each (m)
    vec2 half_;
    float darkness;
};
layout(location = 0) out vec2 outUv;

void main() {
    vec2 corner = vec2((gl_VertexIndex & 1) * 2 - 1, (gl_VertexIndex >> 1) * 2 - 1);
    outUv = corner * 0.5 + 0.5;
    gl_Position = toPicture * vec4(corner.x * half_.x, 0.0, corner.y * half_.y, 1.0);
}
