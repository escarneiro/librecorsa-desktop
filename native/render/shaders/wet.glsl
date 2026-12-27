// Rain on the road and on everything beside it, from src/lib/render/asphalt-sheen.ts (its wet half) and trackside-wet.ts.
// Needs road.glsl.

/// Soaked asphalt's colour against dry
const float SOAKED = 0.42;
/// The line that cars have swept drier is lighter, and mirrors less
const float SWEPT_LIGHTER = 0.4;
const float SWEPT_DULLER = 0.6;
/// Roughness of a road with its pores full, of a film of water over it, and of standing water
const float DAMP_ROUGHNESS = 0.36;
const float FILM_ROUGHNESS = 0.08;
const float PUDDLE_ROUGHNESS = 0.03;
/// Stands and walls are taken to be about this far from the car (m), for what the road mirrors
const float AROUND = 45.0;
/// Grass's and soil's colour and roughness once soaked
const float SOFT_COLOUR = 0.74;
const float SOFT_ROUGHNESS = 0.62;

/// Water on the road at a place: in its pores, as a film over its stones, and standing
struct Water {
    float wet;
    float film;
    float puddle;
    /// The pores' share of it, less on the swept line
    float soaked;
    /// How much of the road's shine is the water's
    float mirrors;
};

/// -1 to 1
float unevenness(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * (3.0 - 2.0 * f);
    return mix(mix(chance(i), chance(i + vec2(1.0, 0.0)), u.x),
               mix(chance(i + vec2(0.0, 1.0)), chance(i + vec2(1.0, 1.0)), u.x), u.y) *
               2.0 - 1.0;
}

Water waterOn(vec2 ground, Road road) {
    float amount = mix(roadWater.x, roadWater.y, road.line);
    if (amount <= 0.0)
        return Water(0.0, 0.0, 0.0, 0.0, 0.0);
    float broad = unevenness(ground / 9.0);
    float fine = several.y > 0.5 ? unevenness(ground / 2.3) : 0.0;
    Water w;
    // A damp road dries in patches
    w.wet = clamp(amount * (1.0 + (0.22 * broad + 0.08 * fine) * (1.0 - amount)), 0.0, 1.0);
    float level = mix(roadWater.z, roadWater.w, road.line);
    w.film = smoothstep(0.0, 0.55, level);
    float shore = max(1.05 - 0.45 * level, 1.25 - 5.45 * level);
    w.puddle = level > 0.0 && roadRain.z > 0.5
                   ? smoothstep(shore, shore + 0.035, road.hollow + 0.16 * broad + 0.07 * fine)
                   : 0.0;
    float swept = road.line * smoothstep(0.03, 0.25, roadWater.x - roadWater.y);
    w.soaked = smoothstep(0.0, 0.6, w.wet) * (1.0 - SWEPT_LIGHTER * swept);
    w.mirrors = smoothstep(0.05, 0.6, w.wet) * (1.0 - SWEPT_DULLER * swept);
    return w;
}

float brightness(vec3 colour) {
    return dot(colour, vec3(0.2126, 0.7152, 0.0722));
}

/// Water in the pores lets less light back out, and that less white
vec3 soakedRoad(vec3 colour, Water w) {
    colour = max(mix(vec3(brightness(colour)), colour, 1.0 + 0.3 * w.soaked), 0.0);
    return colour * mix(1.0, SOAKED, w.soaked) * mix(1.0, 0.8, w.puddle);
}

float soakedRoughness(float roughness, Water w) {
    float rain = roadRain.x;
    roughness = mix(roughness, DAMP_ROUGHNESS, w.soaked);
    roughness = mix(roughness, FILM_ROUGHNESS + 0.05 * rain, w.film * w.soaked);
    return mix(roughness, PUDDLE_ROUGHNESS + 0.035 * rain, w.puddle);
}

/// The slopes of rings that drops make: in each cell one at a time, each at a new place
/// @param cell wide (m)
/// @param rate drops a second
vec2 rings(vec2 ground, float cell, float rate, float salt) {
    vec2 q = ground / cell + salt;
    vec2 id = floor(q);
    float clock = roadRain.y * rate + chance(id + salt);
    float drop = floor(clock);
    float age = clock - drop;
    if (chance(id + vec2(drop * 0.731, salt)) > roadRain.x)
        return vec2(0.0);
    // Far enough in that no ring reaches the cell's edge
    vec2 centre = 0.35 + 0.3 * vec2(chance(id + vec2(drop * 1.37, 3.1)), chance(id + vec2(7.7, drop * 2.11)));
    vec2 off = (fract(q) - centre) * cell;
    float way = length(off);
    float x = (way - age * 0.16) / 0.024;
    if (abs(x) > 2.6)
        return vec2(0.0);
    float left = (1.0 - age) * (1.0 - age) * smoothstep(0.0, 0.06, age);
    float slope = 0.06 * (3.14159 * cos(3.14159 * x) - 2.0 * x * sin(3.14159 * x)) * exp(-x * x) * left;
    return slope * off / max(way, 1e-4);
}

/// @param pixel its width on the ground (m): far away the rings give way to the roughness
vec2 ripples(vec2 ground, Water w, float pixel) {
    bool finer = roadRain.z > 1.5;
    float strength = roadRain.x * (w.puddle + (finer ? 0.4 * w.film * w.wet * (1.0 - w.puddle) : 0.0)) *
                     (1.0 - smoothstep(0.012, 0.03, pixel));
    if (strength <= 0.01)
        return vec2(0.0);
    vec2 slope = rings(ground, 0.7, 1.25, 0.0);
    if (finer)
        slope += rings(ground, 0.53, 1.6, 17.3);
    return slope * strength;
}

/// Which way to look in the car's surroundings for what the road mirrors at `place`
vec3 towardsMirrored(vec3 place, vec3 n, vec3 toEye, float roughness) {
    vec3 way = reflect(-toEye, n);
    way.y = max(way.y, 0.0);
    vec3 from = place - roadAround.xyz;
    float b = dot(from, way);
    float c = dot(from, from) - AROUND * AROUND;
    vec3 there = c < 0.0 ? from + (sqrt(b * b - c) - b) * way : way;
    float r2 = roughness * roughness;
    return mix(normalize(there), n, r2 * r2);
}

/// What rain does to the ground, walls and grass beside the road: darker, richer in colour and smoother
/// @param look Material::wet
void soak(vec4 look, vec3 n, inout vec3 colour, inout float roughness) {
    // Level ground gets all of it, a wall a third, what faces down none
    float wet = roadWater.x * (0.35 + 0.65 * smoothstep(-0.1, 0.8, n.y)) * smoothstep(-0.6, -0.2, n.y);
    float soft = look.z > 1.5   ? 1.0
                 : look.z > 0.5 ? smoothstep(0.012, 0.05, colour.g - max(colour.r, colour.b))
                                : 0.0;
    colour = max(mix(vec3(brightness(colour)), colour, 1.0 + 0.25 * wet), 0.0) *
             mix(1.0, mix(look.x, SOFT_COLOUR, soft), wet);
    roughness = mix(roughness, min(roughness, mix(look.y, SOFT_ROUGHNESS, soft)), wet);
}
