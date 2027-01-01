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

/// As `laidOn`, on a single-seater (the web's F1_PROJECTION): its front wing's endplates have panels of their own
vec4 laidOnFormula(sampler2D atlas, vec3 at, vec3 n) {
    vec3 fromLow = (at - coat.low.xyz) / (coat.high.xyz - coat.low.xyz);
    vec3 fromHigh = 1.0 - fromLow;
    bool left = n.x >= 0.0;
    vec3 top = texture(atlas, inPanel(vec2(fromLow.z, fromHigh.x), vec4(0.0, 0.0, 1.0, 0.375))).rgb;
    vec3 side;
    if (at.z > 1.75 && abs(at.x) > 0.55) {
        float along = (left ? 2.75 - at.z : at.z - 1.8) / 0.95;
        side = texture(atlas, inPanel(vec2(along, (0.46 - at.y) / 0.38), vec4(0.75, left ? 0.84375 : 0.921875, 0.25, 0.078125))).rgb;
    } else {
        side = texture(atlas, inPanel(vec2(left ? fromHigh.z : fromLow.z, fromHigh.y),
                                      vec4(0.0, left ? 0.375 : 0.609375, 1.0, 0.234375))).rgb;
    }
    // The halo's inner faces would take the far side's picture
    if (at.y > 0.8 && at.z > -0.06 && at.z < 0.7 && abs(at.x) < 0.36 && n.x * at.x < 0.0)
        side = top;
    vec3 end;
    if (n.z < 0.0) {
        end = texture(atlas, inPanel(vec2((0.65 - at.x) / 1.3, (1.0 - at.y) / 0.65), vec4(0.0, 0.84375, 0.5, 0.15625))).rgb;
        // Its upper part is the rear wing's, and not for what stands as high further ahead
        end = mix(end, top, smoothstep(-1.4, -1.3, at.z) * smoothstep(0.6, 0.64, at.y));
    } else {
        end = texture(atlas, inPanel(vec2(fromLow.x, (0.65 - at.y) / 0.57), vec4(0.5, 0.84375, 0.25, 0.15625))).rgb;
    }
    float x = pow(abs(n.x), 4.0);
    float y = pow(max(n.y, 0.0) + 0.35 * max(-n.y, 0.0), 4.0);
    float z = pow(abs(n.z), 6.0);
    if (at.z < -2.02 && at.y > 0.58 && abs(at.x) < 0.52 && n.z < -0.22)
        z = max(z, 4.0);
    vec3 paint = (top * y + side * x + end * z) / max(x + y + z, 1e-4);
    float most = max(paint.r, max(paint.g, paint.b));
    return vec4(paint, (1.0 - smoothstep(0.016, 0.032, most)) * coat.high.w);
}

/// A twill of carbon fibre (the web's lc26Twill): how high it is across the tow, and whether the warp lies on top
vec2 twill(vec2 at) {
    vec2 tow = floor(at);
    vec2 within = fract(at);
    float warp = step(mod(tow.x + tow.y, 4.0), 1.5);
    return vec2(mix(sin(PI * within.x), sin(PI * within.y), warp), warp);
}

/// Its weave on a part without a picture of it: its height (m), and from -1 to 1 which tow lies on top; 0 where it is
/// too far away to be seen
vec3 carbonTows(vec3 at, vec3 facing, float away) {
    const float PITCH = 0.005;
    const float RELIEF = 0.0003;
    vec3 w = pow(abs(facing), vec3(4.0));
    w /= max(w.x + w.y + w.z, 1e-6);
    vec2 x = twill(at.zy / PITCH);
    vec2 y = twill(at.xz / PITCH);
    vec2 z = twill(at.xy / PITCH);
    vec3 wide = fwidth(at);
    float towsInPixel = max(wide.x, max(wide.y, wide.z)) / PITCH;
    float seen = (1.0 - smoothstep(0.15, 0.3, towsInPixel)) * (1.0 - smoothstep(8.0, 25.0, away));
    return vec3(dot(w, vec3(x.x, y.x, z.x)) * RELIEF * seen, (2.0 * dot(w, vec3(x.y, y.y, z.y)) - 1.0) * seen, seen);
}
