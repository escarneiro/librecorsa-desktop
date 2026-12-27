#version 460

// The web's PUFF_FRAG (visual-fx.ts): thickest in the middle, in wisps
layout(location = 0) in vec2 at;
layout(location = 1) in vec4 colour;
layout(location = 0) out vec4 outColour;

float chance(vec2 p) {
    vec3 q = fract(p.xyx * 0.1031);
    q += dot(q, q.yzx + 33.33);
    return fract((q.x + q.y) * q.z);
}
float noise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    f = f * f * (3.0 - 2.0 * f);
    return mix(mix(chance(i), chance(i + vec2(1.0, 0.0)), f.x),
               mix(chance(i + vec2(0.0, 1.0)), chance(i + vec2(1.0, 1.0)), f.x), f.y);
}

void main() {
    float r = length(at) * 2.0;
    if (r >= 1.0 || colour.a < 0.003)
        discard;
    float body = 1.0 - smoothstep(0.15, 1.0, r);
    // Too thin even in its thickest wisp: most of a fading puff, and the wisps cost the most
    float most = body * body * colour.a;
    if (most * 1.2 < 0.003)
        discard;
    float wisp = 0.55 * noise(at * 5.0 + 3.1) + 0.45 * noise(at * 11.0 - 1.7);
    float alpha = most * (0.45 + 0.75 * wisp);
    if (alpha < 0.003)
        discard;
    outColour = vec4(colour.rgb * alpha, alpha);
}
