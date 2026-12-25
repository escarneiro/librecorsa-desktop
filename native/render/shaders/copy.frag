#version 460

// Another size of a picture
layout(set = 0, binding = 0) uniform sampler2D picture;
layout(location = 0) in vec2 at;
layout(location = 0) out vec4 outColour;

void main() {
    outColour = vec4(textureLod(picture, at * 0.5 + 0.5, 0.0).rgb, 1.0);
}
