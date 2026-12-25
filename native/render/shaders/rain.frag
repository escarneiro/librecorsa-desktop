#version 460

/// -1 to 1 across the streak, 0 to 1 from its head to its tail
layout(location = 0) in vec2 at;
layout(location = 1) in vec4 colour;
layout(location = 0) out vec4 outColour;

void main() {
    float across = exp(-at.x * at.x * 3.5);
    float along = smoothstep(0.0, 0.12, at.y) * (1.0 - 0.65 * smoothstep(0.25, 1.0, at.y));
    float alpha = colour.a * across * along;
    if (alpha < 0.003)
        discard;
    outColour = vec4(colour.rgb * alpha, alpha);
}
