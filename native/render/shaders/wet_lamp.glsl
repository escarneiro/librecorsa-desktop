// Lamps in a wet road: their streaks towards the eye, and what headlamps light on it. From src/lib/render/asphalt-sheen.ts
// and wet-road-lamps.ts.

struct WetLamp {
    // Its place, and its radius (m)
    vec4 at;
    vec4 light;
    // Where it shines, and the cosine of the angle where that ends; -2 there for all around
    vec4 aim;
};

struct WetBeam {
    // Its place, and its strength at 1 m
    vec4 at;
    // Where it is aimed, and how far it reaches (m)
    vec4 aim;
};

/// A streak is this many times longer towards the eye than across
const float STREAK = 5.0;
const float POOL_STREAK = 3.0;
/// The water's rough share, that sends a beam's light back: its roughness on a film and where water stands, and what
/// heavy rain adds
const float FILM_SHEEN = 0.42;
const float PUDDLE_SHEEN = 0.3;
const float RAIN_SHEEN = 0.08;
/// How much of the water's shine that is, and the beams' colour
const vec3 POOL_LIGHT = vec3(0.92, 0.95, 1.0) * 0.12;
/// Cosines of the angles where a beam ends, and of where its soft edge begins
const float POOL_ENDS = 0.8365;
const float POOL_WHOLE = 0.9187;
/// And of a plain cone's
const float CONE_WHOLE = 0.98684;
/// The other cars' light
const vec3 OTHERS_LIGHT = vec3(0.921582, 0.947307, 1.0);

/// The axes of a highlight drawn out towards the eye
struct Streak {
    vec3 n;
    vec3 toEye;
    vec3 along;
    vec3 across;
};

Streak streakOn(vec3 n, vec3 toEye) {
    vec3 along = toEye - n * dot(toEye, n);
    along = dot(along, along) > 1e-8 ? normalize(along) : vec3(1.0, 0.0, 0.0);
    return Streak(n, toEye, along, cross(n, along));
}

/// How strongly the water's little facets face halfway between the light and the eye
float streakFacing(Streak s, vec3 halfway, float longways, float sideways) {
    float x = dot(halfway, s.along) / longways;
    float y = dot(halfway, s.across) / sideways;
    float z = dot(halfway, s.n);
    float all = x * x + y * y + z * z;
    return 1.0 / (3.141592653589793 * sideways * longways * all * all);
}

/// Water's, seen at this cosine
float waterReflects(float cosine) {
    return 0.02 + 0.98 * pow(1.0 - clamp(cosine, 0.0, 1.0), 5.0);
}

/// A lamp mirrored by the water at `place`
vec3 lampStreak(WetLamp lamp, Streak s, vec3 place, float roughness) {
    vec3 toLamp = lamp.at.xyz - place;
    float way2 = max(dot(toLamp, toLamp), 0.04);
    float way = sqrt(way2);
    toLamp /= way;
    if (dot(s.n, toLamp) <= 0.0)
        return vec3(0.0);
    float cone = lamp.aim.w < -1.5
                     ? 1.0
                     : smoothstep(lamp.aim.w, mix(lamp.aim.w, 1.0, 0.5), dot(-toLamp, lamp.aim.xyz));
    // A larger lamp's is broader and dimmer
    float sideways = min(1.0, max(roughness * roughness, 0.002) + 0.5 * lamp.at.w / way);
    float longways = min(1.0, sideways * STREAK);
    vec3 halfway = normalize(toLamp + s.toEye);
    float facing = streakFacing(s, halfway, longways, sideways);
    float seen = max(dot(s.n, s.toEye), 0.08);
    return lamp.light.rgb * (cone * facing * waterReflects(dot(s.toEye, halfway)) / (4.0 * seen * way2));
}

/// As lowBeam in headlamp.glsl, nearly, but cheaper and without what gets over its line
float bell(float x) {
    float x2 = x * x;
    return 1.0 / (1.0 + x2 * (1.0 + 0.5 * x2));
}

float plainBeam(float across, float up) {
    float under = 0.5 + clamp((across - 1.0) * 0.27, 0.0, 1.2) - up;
    float edge = smoothstep(-0.35, 0.55, under);
    float fades = max(under - 0.8, 0.0) / 3.0;
    return edge / (1.0 + fades * fades) *
           (0.6 * bell((across - 1.5) / 9.0) + 0.4 * bell(across / (22.0 + 1.2 * max(under, 0.0))));
}

/// The light of another car's beam at `place`, spread there as if by matt paper: from src/lib/render/opponent-beams.ts
/// @param shaped with a dipped beam's shape; without it a plain cone, which costs less
float beamLight(WetBeam beam, vec3 n, vec3 place, bool shaped) {
    vec3 toLamp = beam.at.xyz - place;
    float way = length(toLamp);
    float share = way / beam.aim.w;
    if (share >= 1.0 || beam.at.w <= 0.0)
        return 0.0;
    toLamp /= max(way, 1e-3);
    vec3 aim = beam.aim.xyz;
    float ahead = -dot(toLamp, aim);
    if (ahead <= POOL_ENDS)
        return 0.0;
    float lit;
    if (shaped) {
        vec3 toRight = vec3(-aim.z, 0.0, aim.x) * inversesqrt(max(aim.x * aim.x + aim.z * aim.z, 1e-6));
        float degrees = 57.29578 / ahead;
        lit = 2.6 * plainBeam(-dot(toLamp, toRight) * degrees, -dot(toLamp, cross(toRight, aim)) * degrees);
    } else {
        lit = smoothstep(POOL_ENDS, CONE_WHOLE, ahead);
    }
    float window = 1.0 - share * share * share * share;
    return beam.at.w * lit * max(dot(n, toLamp), 0.0) * window * window / pow(max(way, 0.1), 0.8);
}

/// What the water's rough share sends to the eye of the light that a beam puts there. Its own mirror sends it onwards,
/// so that from behind the lamps a wet road would look unlit.
/// @param sheen that share's roughness
float beamPool(WetBeam beam, Streak s, vec3 place, float sheen) {
    vec3 toLamp = beam.at.xyz - place;
    float way = length(toLamp);
    float share = way / beam.aim.w;
    if (share >= 1.0 || beam.at.w <= 0.0)
        return 0.0;
    toLamp /= max(way, 1e-3);
    vec3 aim = beam.aim.xyz;
    float ahead = -dot(toLamp, aim);
    float nl = dot(s.n, toLamp);
    if (ahead <= POOL_ENDS || nl <= 0.0)
        return 0.0;
    vec3 toRight = vec3(-aim.z, 0.0, aim.x) * inversesqrt(max(aim.x * aim.x + aim.z * aim.z, 1e-6));
    float degrees = 57.29578 / ahead;
    float window = 1.0 - share * share * share * share;
    float lit = beam.at.w * 2.6 * plainBeam(-dot(toLamp, toRight) * degrees, -dot(toLamp, cross(toRight, aim)) * degrees) *
                smoothstep(POOL_ENDS, POOL_WHOLE, ahead) * window * window / pow(max(way, 0.1), 0.8);
    // Under the bumper one looks down on it too steeply
    lit *= smoothstep(3.0, 12.0, way);
    float sideways = sheen * sheen;
    float longways = min(1.0, sideways * POOL_STREAK);
    float facing = streakFacing(s, normalize(toLamp + s.toEye), longways, sideways);
    float seen = max(dot(s.n, s.toEye), 0.02);
    float both = sideways * longways;
    float hidden = 2.0 * nl / (nl + sqrt(both + (1.0 - both) * nl * nl)) * 2.0 * seen /
                   (seen + sqrt(both + (1.0 - both) * seen * seen));
    return lit * facing * waterReflects(seen) * hidden / (4.0 * seen);
}
