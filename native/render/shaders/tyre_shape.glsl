// A tyre pressed onto the road and pulled about by it (the web's tyre-shape.ts and tyre-deformation.ts, step for step).
// tests/tyre_shape_test.cpp reads this file as C++: no swizzles here, nor anything else that C++ doesn't have

// As TyreShape in content/tyre_seating.hpp. All of it is in the wheel's own space, steered but not turning: x is the axle
struct TyreShape {
    // How far it has turned; how much the road presses it in (m); how far its tread is turned against the rim; 1 on the
    // road, 0 in the air
    vec4 turn;
    // From the axle: where it sits on the rim, the top of its side, its tread (m); and half the angle that lies on the road
    vec4 section;
    // Where the tread is pulled to (m), and over which angle beside the road that ends
    vec4 lean;
    // The plane under the hub: dot(xyz, place) = w on it
    vec4 road;
    // The road's height over that plane (m) across the tread, on the side of -x and of x: two places as (distance from the
    // hub, height) each; and then the last ones of both sides
    vec4 acrossBelow;
    vec4 acrossAbove;
    vec4 acrossEnds;
    // The same along it, on the side of -z and of z
    vec4 alongBelow;
    vec4 alongAbove;
    vec4 alongEnds;
};

struct ShapedTyre {
    vec3 place;
    vec3 normal;
};

// The road's touch begins and ends over about this much (m), and over this share more of the depth on the tyre's side
const float TYRE_EDGE = 0.0015;
const float TYRE_SIDE_EDGE = 0.25;
// The most that anything moves in, as a share of the tyre's height over the rim
const float TYRE_MOST_PRESSED = 0.45;
// How much of its bulge a side shows, against one that can't stretch
const float TYRE_BULGE = 0.5;

vec3 tyreUnit(vec3 v, vec3 otherwise) {
    float size = dot(v, v);
    return size > 1e-12 ? v * inversesqrt(size) : otherwise;
}

// The road's height at a distance from the hub on one side, and its slope
vec2 roadBeside(float away, vec4 places, float endAway, float endHeight) {
    if (away <= places.x) {
        float slope = places.y / max(places.x, 1e-4);
        return vec2(slope * away, slope);
    }
    if (away <= places.z) {
        float slope = (places.w - places.y) / max(places.z - places.x, 1e-4);
        return vec2(places.y + slope * (away - places.x), slope);
    }
    if (away <= endAway) {
        float slope = (endHeight - places.w) / max(endAway - places.z, 1e-4);
        return vec2(places.w + slope * (away - places.z), slope);
    }
    return vec2(endHeight, 0.0);
}

vec2 roadUnder(float at, vec4 below, vec4 above, vec4 ends) {
    if (at < 0.0) {
        vec2 found = roadBeside(-at, below, ends.x, ends.y);
        return vec2(found.x, -found.y);
    }
    return roadBeside(at, above, ends.z, ends.w);
}

// About max(x, 0), but round where it begins
float tyreSoftened(float x, float over) {
    return max(x, 0.0) + over * log(1.0 + exp(-abs(x) / over));
}

ShapedTyre shapedTyre(TyreShape tyre, vec3 place, vec3 normal) {
    float cosine = cos(tyre.turn.x);
    float sine = sin(tyre.turn.x);
    vec3 p = vec3(place.x, cosine * place.y - sine * place.z, sine * place.y + cosine * place.z);
    vec3 n = vec3(normal.x, cosine * normal.y - sine * normal.z, sine * normal.y + cosine * normal.z);

    float bead = tyre.section.x;
    float shoulder = tyre.section.y;
    float tall = max(tyre.section.z - bead, 1e-3);
    float onRoad = tyre.turn.w;
    vec3 up = vec3(tyre.road.x, tyre.road.y, tyre.road.z);
    float r0 = max(length(vec2(p.y, p.z)), 1e-6);
    // 0 at the rim, which nothing moves, and 1 at the tread
    float share = clamp((r0 - bead) / tall, 0.0, 1.0);
    float side = place.x >= 0.0 ? 1.0 : -1.0;

    // The tread turned against the rim
    float wound = tyre.turn.z * share;
    float cw = cos(wound);
    float sw = sin(wound);
    p = vec3(p.x, cw * p.y - sw * p.z, sw * p.y + cw * p.z);
    n = vec3(n.x, cw * n.y - sw * n.z, sw * n.y + cw * n.z);

    // 1 on the road, and less and less beside it
    float level = max(length(vec2(up.y, up.z)), 1e-6);
    float angle = acos(clamp(-(p.y * up.y + p.z * up.z) / (level * r0), -1.0, 1.0));
    float past = max(angle - tyre.section.w, 0.0) / tyre.lean.w;
    float near = exp(-past * past);
    float leaning = share * near;
    p = vec3(p.x + tyre.lean.x * leaning, p.y + tyre.lean.y * leaning, p.z + tyre.lean.z * leaning);

    // How far out the road is, straight from the axle through here
    float r = max(length(vec2(p.y, p.z)), 1e-6);
    vec2 out_ = vec2(p.y / r, p.z / r);
    float facing = max(-(up.y * out_.x + up.z * out_.y), 0.05);
    vec2 across = roadUnder(p.x, tyre.acrossBelow, tyre.acrossAbove, tyre.acrossEnds);
    float toRoad = up.x * p.x - tyre.road.w - across.x;
    vec2 along = roadUnder(toRoad / facing * out_.y, tyre.alongBelow, tyre.alongAbove, tyre.alongEnds);
    float reach = (toRoad - along.x) / facing;

    // The tread is pressed onto the road; the side gets shorter once the road is up to its top
    float top = max(r, shoulder);
    float soft = TYRE_EDGE + TYRE_SIDE_EDGE * max(shoulder - r, 0.0);
    float pressed = min(tyreSoftened(top - reach, soft), TYRE_MOST_PRESSED * tall) * onRoad;
    float shorter = 1.0 - pressed / max(top - bead, 1e-3);
    float r1 = bead + (r - bead) * shorter;
    p = vec3(p.x, out_.x * r1, out_.y * r1);
    float flat_ = r >= shoulder ? onRoad / (1.0 + exp(clamp((reach - r) / TYRE_EDGE, -30.0, 30.0))) : 0.0;

    // The side bulges out
    float chord = tall - min(tyre.turn.y * near, TYRE_MOST_PRESSED * tall);
    float bulge = side * TYRE_BULGE * sqrt(max(0.375 * chord * (tall - chord), 0.0)) * (1.0 - flat_);
    p = vec3(p.x + bulge * 4.0 * share * (1.0 - share), p.y, p.z);

    // What is under the road still is lifted onto it
    float lift = max(-(dot(up, p) - tyre.road.w - across.x - along.x), 0.0) * onRoad;
    p = p + up * lift;

    // The way it faces: a side that is shorter and bulges leans, and the tread on the road faces that
    float sideShorter = r >= shoulder ? 1.0 : max(shorter, 0.2);
    float slope = bulge * 4.0 * (1.0 - 2.0 * share) / (tall * sideShorter);
    float turned = (n.y * out_.x + n.z * out_.y) * (1.0 / sideShorter - 1.0) - n.x * slope;
    n = tyreUnit(vec3(n.x, n.y + out_.x * turned, n.z + out_.y * turned), n);
    vec3 down = tyreUnit(vec3(across.y - up.x, -up.y, along.y - up.z), vec3(-up.x, -up.y, -up.z));
    n = tyreUnit(mix(n, down, flat_), down);

    ShapedTyre shaped;
    shaped.place = vec3(p.x, cosine * p.y + sine * p.z, cosine * p.z - sine * p.y);
    shaped.normal = tyreUnit(vec3(n.x, cosine * n.y + sine * n.z, cosine * n.z - sine * n.y), normal);
    return shaped;
}
