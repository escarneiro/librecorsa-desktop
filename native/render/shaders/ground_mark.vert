#version 460

// A piece of the track a tyre leaves beside the road
layout(push_constant) uniform View {
    mat4 toPicture;
    /// How light the day is on it
    float light;
};
layout(location = 0) in vec3 fromLeft;
layout(location = 1) in vec3 fromRight;
layout(location = 2) in vec3 toLeft;
layout(location = 3) in vec3 toRight;
layout(location = 4) in vec4 colour;
layout(location = 0) out vec4 outColour;

/// Of all of them (the web's material)
const float OPACITY = 0.72;

void main() {
    vec3 corners[4] = vec3[4](fromLeft, fromRight, toLeft, toRight);
    gl_Position = toPicture * vec4(corners[gl_VertexIndex], 1.0);
    float alpha = colour.a * OPACITY;
    outColour = vec4(colour.rgb * light * alpha, alpha);
}
