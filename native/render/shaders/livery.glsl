// A livery laid on a car's body from five sides (content/car_livery.hpp's ProjectedPaint), and the finish of one on the
// body's own paint map. From the web's src/lib/render/livery-projection.ts and paint-map-livery.ts.

// ModelParts::Paint
layout(set = 1, binding = 8) uniform Coat {
    // The box around what the panels show, in the car's space; then 1 if the rear wing's top has a panel of its own, and
    // how much the darkest places look like bare carbon
    vec4 low;
    vec4 high;
    // Where the rear wing and the bonnet begin: along the car and up, for each
    vec4 zones;
    // Under and ahead of which there is bare carbon, and 1 if faces seen from behind are turned round
    vec4 front;
    vec4 wingPanel;
    // Roughness, metal, lacquer, and the lacquer's roughness
    vec4 finish;
    // 0 for the material's own paint, 1 for one laid on from five sides, 2 for one on the paint map; how much a
    // non-metal reflects, and how much is left of the material's bumps
    vec4 kind;
} coat;

/// A place in one of the atlas's panels, two pixels of its 2048 from the edge at least
vec2 inPanel(vec2 at, vec4 panel) {
    const float pad = 2.0 / 2048.0;
    return panel.xy + pad + clamp(at, vec2(0.0), vec2(1.0)) * max(panel.zw - pad * 2.0, vec2(0.0001));
}

/// The paint at a place on the car, and how much of it is bare carbon
/// @param at, facing in the car's space
vec4 laidOn(sampler2D atlas, vec3 at, vec3 facing) {
    vec3 n = coat.front.z > 0.0 && !gl_FrontFacing ? -facing : facing;
    vec3 span = max(coat.high.xyz - coat.low.xyz, vec3(0.001));
    vec3 fromLow = (at - coat.low.xyz) / span;
    vec3 fromHigh = (coat.high.xyz - at) / span;
    bool onWing = at.z < coat.zones.x && at.y > coat.zones.y;

    vec3 top = texture(atlas, inPanel(vec2(fromLow.z, fromHigh.x), vec4(0.0, 0.0, 1.0, 0.40625))).rgb;
    if (coat.low.w > 0.0 && onWing) {
        float along = (at.z - coat.low.z) / max(coat.zones.x - coat.low.z, 0.001);
        top = texture(atlas, inPanel(vec2(fromHigh.x, along), coat.wingPanel)).rgb;
    }
    vec3 side = n.x >= 0.0 ? texture(atlas, inPanel(vec2(fromHigh.z, fromHigh.y), vec4(0.0, 0.40625, 1.0, 0.21875))).rgb
                           : texture(atlas, inPanel(vec2(fromLow.z, fromHigh.y), vec4(0.0, 0.625, 1.0, 0.21875))).rgb;
    vec3 end = n.z < 0.0 ? texture(atlas, inPanel(vec2(fromHigh.x, fromHigh.y), vec4(0.0, 0.84375, 0.5, 0.15625))).rgb
                         : texture(atlas, inPanel(vec2(fromLow.x, fromHigh.y), vec4(0.5, 0.84375, 0.5, 0.15625))).rgb;

    // Mostly from the side it faces, so that nothing is seen twice
    float x = pow(abs(n.x), 4.0);
    float y = pow(max(n.y, 0.0) + 0.3 * max(-n.y, 0.0), 4.0);
    float z = pow(abs(n.z), 5.0);
    if (at.z > coat.zones.z && at.y > coat.zones.w && n.y > 0.42)
        y *= 2.6;
    if (onWing) {
        if (abs(at.x) >= 0.86)
            x = max(x, 4.0);
        else if (n.z < -0.35)
            z = max(z, 3.5);
        else
            y = max(y, 3.5);
    }
    vec3 paint = (top * y + side * x + end * z) / max(x + y + z, 1e-4);
    if (coat.front.x > 0.0 && at.y < coat.front.x && at.z > coat.front.y)
        paint = vec3(0.011, 0.012, 0.015);
    float most = max(paint.r, max(paint.g, paint.b));
    return vec4(paint, (1.0 - smoothstep(0.014, 0.028, most)) * coat.high.w);
}

/// Bare carbon's weave: from -1 to 1, 0 where it is too far away to be seen
float weave(vec3 at, vec3 facing, float away) {
    const float TOWS = 190.0; // For each metre
    vec3 n = abs(facing);
    vec2 on = n.y > 0.6 ? at.xz : n.x > 0.6 ? at.zy : at.xy;
    vec3 wide = fwidth(at);
    float towsInPixel = max(wide.x, max(wide.y, wide.z)) * TOWS;
    float seen = (1.0 - smoothstep(0.15, 0.32, towsInPixel)) * (1.0 - smoothstep(8.0, 24.0, away));
    vec2 tow = floor(on * TOWS);
    return (mod(tow.x + tow.y, 4.0) <= 1.5 ? 1.0 : -1.0) * seen;
}
