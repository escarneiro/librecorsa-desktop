#version 460

// A piece of the racing line or of the road's edges, in its own light
layout(push_constant) uniform View {
    mat4 toPicture;
    /// Daylight::haze
    vec4 haze;
    float opacity;
};
layout(location = 0) in vec3 fromLeft;
layout(location = 1) in vec3 fromRight;
layout(location = 2) in vec3 toLeft;
layout(location = 3) in vec3 toRight;
layout(location = 4) in vec4 colour;
layout(location = 0) out vec4 outColour;
/// How far into the picture
layout(location = 1) out float outInto;
layout(location = 2) flat out vec4 outHaze;

void main() {
    vec3 corners[4] = vec3[4](fromLeft, fromRight, toLeft, toRight);
    gl_Position = toPicture * vec4(corners[gl_VertexIndex], 1.0);
    outColour = vec4(colour.rgb, colour.a * opacity);
    outInto = gl_Position.w;
    outHaze = haze;
}
