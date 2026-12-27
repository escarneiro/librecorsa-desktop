// The road that cars race on: the rubber they leave and their marks, from src/lib/render/asphalt-sheen.ts (its dry half;
// the other is in wet.glsl)

/// Roughness of the bare road, at least, and where rubber covers it; and the rubber's colour against the road's
const float ROAD_ROUGHNESS = 0.86;
const float RUBBER_ROUGHNESS = 0.6;
const float RUBBER_COLOUR = 0.85;
/// The darkest mark: its colour against the road's, its roughness, and how much of the sky it still reflects
const float MARK_COLOUR = 0.2;
const float MARK_ROUGHNESS = 0.78;
const float MARK_REFLECTION = 0.4;
const float MARBLES_COLOUR = 0.45;
const vec3 DIRT_COLOUR = vec3(0.15, 0.115, 0.07);

struct Road {
    float rubber;
    /// How much of it is covered by marks, dirt and marbles
    float marks;
    float dirt;
    float marbles;
    /// How much of the water here is the racing line's, and how well the ground holds it
    float line;
    float hollow;
};

float chance(vec2 p) {
    vec3 p3 = fract(vec3(p.xyx) * 0.1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

/// What the cars left here: rubber, marks, dirt, marbles
vec4 leftOnRoad(vec2 ground) {
    vec2 square = (ground - roadSquares.xy) * roadSquares.z;
    if (any(lessThan(square, vec2(0.0))) || any(greaterThanEqual(square, roadPicture.xy)))
        return vec4(0.0);
    vec4 place = textureLod(roadIndex, (floor(square) + 0.5) / roadPicture.xy, 0.0);
    if (place.b < 0.5)
        return vec4(0.0);
    // Half a pixel in from the square's edge, or its neighbour in the picture would show
    float pixels = roadSquare.x;
    vec2 inside = clamp(fract(square) * pixels, vec2(0.5), vec2(pixels - 0.5));
    return textureLod(roadMarks, (floor(place.rg * 255.0 + 0.5) * pixels + inside) * roadPicture.zw, 0.0);
}

Road roadAt(vec2 ground) {
    vec2 map = texture(rubberLine, (ground - roadRubber.xy) * roadRubber.z).rg;
    Road road = Road(map.r, 0.0, 0.0, 0.0, map.r, map.g);
    vec2 covers = fwidth(ground);
    float pixel = max(covers.x, covers.y);
    if (roadRubber.w < 0.5)
        return road;
    vec4 left = leftOnRoad(ground);
    road.rubber = max(road.rubber * roadSquare.y, left.r);
    bool drying = WET && roadRain.w > 0.5;
    road.line = drying ? max(left.a, map.r * 0.8) : road.rubber;
    // Thin marks from afar give way to their average
    road.marks = left.g * mix(1.0, 0.6, smoothstep(1.5, 6.0, pixel / roadSquares.w));
    road.dirt = left.b;
    if (left.a > 0.004 && !drying) {
        // Pellets of rubber a few centimetres wide
        float share = 0.7 * min(1.0, left.a * 1.6);
        float pellets = step(1.0 - share, chance(floor(ground / 0.045)));
        road.marbles = mix(pellets, share, smoothstep(0.02, 0.07, pixel));
    }
    return road;
}
