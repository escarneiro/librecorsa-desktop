#version 460

/// Of what isn't a flame, the second is -1. A smoothed edge reaches a little past 0
layout(location = 0) in vec2 on;
layout(location = 1) in vec4 colour;
layout(location = 0) out vec4 outColour;

/// How much of a flame burns: it lights a little out of the pipe and thins out in streaks to its tip. The web works
/// this out too (`createFlameAlphaTexture`) but shows none of it: Three.js reads an `alphaMap`'s green, and it is in
/// the alpha, so there its flames are solid cones. Where it burns most it is as bright as those.
float burning() {
    float foot = clamp(on.y / 0.14, 0.0, 1.0);
    float tip = pow(max(1.0 - on.y, 0.0), 1.55);
    return 1.6 * foot * tip * (0.8 + 0.2 * sin(on.x * 6.0 * 3.14159265358979) * (0.5 + 0.5 * on.y));
}

void main() {
    float alpha = colour.a * (on.y < -0.5 ? 1.0 : burning());
    outColour = vec4(colour.rgb * alpha, 0.0);
}
