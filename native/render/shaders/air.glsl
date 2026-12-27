// How the web version shows its physical sky (physical-sky.ts); included after atmosphere.glsl, and read as C++ by
// tests/atmosphere_test.cpp

/// As in air_look.hpp
struct AirLook {
    vec4 toSun; // Where it really is; w: brings the sky to the brightness the rest of the scene is lit for
    float height; // Of the eye, in kilometres
    float veil; // How far clouds grey it
    float deck; // How far rain makes it one even grey, and how bright that is
    float deckLight;
    float night;
    float stars;
    float sunDisc; // 1 with the sun itself, 0 with only the glow around it
};

const vec3 GROUND_SEEN = vec3(0.042311410620809675, 0.03954623527673284, 0.033104766570885055);
const vec3 CLOUD_GREY = vec3(0.6866853124353135, 0.7230551289219693, 0.7605245046752924);
const vec3 EYE = vec3(0.2126, 0.7152, 0.0722);
const float MOST = 30.0;

/// Without the night's own light
vec3 dayLight(vec3 direction, AirLook look) {
    vec3 light = airLight(look.height, direction, look.toSun.xyz, GROUND_SEEN) * look.toSun.w;
    light = mix(light, CLOUD_GREY * dot(light, EYE), look.veil);
    if (look.deck > 0.0) {
        // From every direction the same, as the clouds are lit
        float deck = dot(skyLightOn(look.height, look.toSun.y), EYE) * 0.5 * look.deckLight;
        light = mix(light, CLOUD_GREY * deck, look.deck * smoothstep(-0.02, 0.02, direction.y));
    }
    return light;
}

/// As in air_look.hpp
struct HazeLook {
    vec4 toSun; // w: brings the haze's light to the scene's brightness
    float height;
    float strength;
    float grey;
};

/// The eye's height for hazeBefore: where it or what it sees is lower than the circuit's start, both are lifted, as
/// the tables end at the ground (the web has no haze there)
float overGround(float height, vec3 direction, float far) {
    return max(max(height, -direction.y * far), 0.0);
}

/// What becomes of light that comes from a distance (km)
Air hazeBefore(vec3 direction, float far, HazeLook look) {
    vec3 toSun = look.toSun.xyz;
    Ray ray = Ray(look.height, direction.y, toSun.y, dot(direction, toSun), meetsGround(look.height, direction.y));
    Air air = airBetween(ray, far);
    // Nothing nearby is hazy, the car's own parts least of all
    float strength = look.strength * smoothstep(0.01, 0.04, far);
    vec3 light = max(air.light, vec3(0.0)) * look.toSun.w;
    air.light = mix(light, CLOUD_GREY * dot(light, EYE), look.grey) * strength;
    air.left = mix(vec3(1.0), clamp(air.left, 0.0, 1.0), strength);
    return air;
}
