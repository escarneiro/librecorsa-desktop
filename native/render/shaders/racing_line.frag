#version 460

layout(location = 0) in vec4 colour;
layout(location = 1) in float into;
layout(location = 2) flat in vec4 haze;
layout(location = 0) out vec4 outColour;

void main() {
    float hazy = into * haze.a;
    outColour = vec4(mix(haze.rgb, colour.rgb, exp(-hazy * hazy)) * colour.a, colour.a);
}
