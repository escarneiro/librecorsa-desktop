#version 460

// A soft puff that faces the camera (the web's PUFF_VERT, visual-fx.ts)
layout(push_constant) uniform View {
    mat4 toPicture;
    /// And how light the day is on smoke
    vec4 right;
    vec4 up;
};
layout(location = 0) in vec4 atSize;
layout(location = 1) in vec4 colour;
layout(location = 2) in float turn;
layout(location = 0) out vec2 outAt;
layout(location = 1) out vec4 outColour;

void main() {
    outAt = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1) - 0.5;
    float c = cos(turn);
    float s = sin(turn);
    vec2 beside = mat2(c, s, -s, c) * outAt * atSize.w;
    vec4 middle = toPicture * vec4(atSize.xyz, 1.0);
    gl_Position = toPicture * vec4(atSize.xyz + right.xyz * beside.x + up.xyz * beside.y, 1.0);
    // Never one that fills the lens; w is how far into the picture it is
    outColour = vec4(colour.rgb * right.w, colour.a * smoothstep(0.9, 3.5, middle.w));
}
