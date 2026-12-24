// A clear sky: Three.js's Sky (MIT, three.js authors; after Preetham, Shirley and Smits, "A Practical Analytic Model
// for Daylight") with the settings and the limits of the web version's golden-hour-environment.ts

const float PI = 3.141592653589793;

const float MIE_COEFFICIENT = 0.005;
const float MIE_G = 0.8;
const float SUN_DISC_MOST = 30.0;

/// As in daylight.hpp
struct SkyLook {
    vec4 toSun; // w: brings the sky to the brightness the rest of the scene is lit for
    float turbidity;
    float rayleigh;
    float night;
    float stars;
    float veil;
};

// The web's night-sky.ts: a real night sky is never black
const vec3 NIGHT_HORIZON = vec3(0.028, 0.038, 0.064);
const vec3 NIGHT_ZENITH = vec3(0.007, 0.01, 0.024);

/// One star in about one square in seventy, on a grid over all directions
/// @param pixel the angle that a pixel spans
vec3 starLight(vec3 direction, float pixel) {
    if (direction.y <= 0.03)
        return vec3(0.0);
    vec3 square = floor(direction * 360.0);
    vec3 chance = fract(sin(vec3(dot(square, vec3(127.1, 311.7, 74.7)), dot(square, vec3(269.5, 183.3, 246.1)),
                                 dot(square, vec3(113.5, 271.9, 124.6)))) *
                        43758.5453);
    if (chance.x <= 0.989)
        return vec3(0.0);
    vec3 star = normalize((square + 0.15 + 0.7 * fract(chance * 7.31)) / 360.0);
    float away = length(direction - star) / max(pixel, 1e-6);
    // Most are faint and a few bright; some warmer, some cooler; fewer towards the horizon
    float bright = 0.05 + 0.9 * pow(chance.y, 9.0);
    vec3 tint = mix(vec3(0.75, 0.85, 1.0), vec3(1.0, 0.88, 0.72), chance.z);
    return tint * (bright * exp(-away * away * 1.4) * smoothstep(0.03, 0.25, direction.y));
}

/// Light that comes from a direction
/// @param sunDisc 1 with the sun itself, 0 with only the glow around it
/// @param pixel the angle that a pixel spans, for the stars; 0 for none
vec3 skyLight(vec3 direction, SkyLook look, float sunDisc, float pixel) {
    vec3 toSun = look.toSun.xyz;
    // What the air takes out of the light and scatters, for each colour: molecules, then haze
    vec3 betaR = vec3(5.804542996261093e-6, 1.3562911419845635e-5, 3.0265902468824876e-5) * look.rayleigh;
    vec3 betaM = 0.434 * (0.2 * look.turbidity * 10e-18) *
                       vec3(1.8399918514433978e14, 2.7798023919660528e14, 4.0790479543861094e14) * MIE_COEFFICIENT;
    const float cutoff = 1.6110731556870734;
    float sunStrength = 1000.0 * max(0.0, 1.0 - exp(-(cutoff - acos(clamp(toSun.y, -1.0, 1.0))) / 1.5));

    // How much air there is in this direction
    float zenith = acos(max(0.0, direction.y));
    float inverse = 1.0 / (cos(zenith) + 0.15 * pow(93.885 - zenith * 180.0 / PI, -1.253));
    vec3 left = exp(-(betaR * 8.4e3 * inverse + betaM * 1.25e3 * inverse));

    float cosTheta = dot(direction, toSun);
    float c = cosTheta * 0.5 + 0.5;
    float phaseR = 3.0 / (16.0 * PI) * (1.0 + c * c);
    float g2 = MIE_G * MIE_G;
    float phaseM = 1.0 / (4.0 * PI) * (1.0 - g2) / pow(1.0 - 2.0 * MIE_G * cosTheta + g2, 1.5);
    vec3 scattered = sunStrength * (betaR * phaseR + betaM * phaseM) / (betaR + betaM);
    vec3 light = pow(scattered * (1.0 - left), vec3(1.5));
    light *= mix(vec3(1.0), sqrt(scattered * left), clamp(pow(1.0 - toSun.y, 5.0), 0.0, 1.0));

    float disc = clamp((cosTheta - 0.999956676946448) * 50000.0, 0.0, 1.0) * sunDisc;
    vec3 sun = min(760.0 * disc * min(sunStrength * left, 80.0), vec3(SUN_DISC_MOST));
    vec3 sky = ((light + 0.1 * left) * 0.04 + sun + vec3(0.0, 0.0003, 0.00075)) * look.toSun.w;
    // Rain clouds close the sky: its blue goes to a cool grey as bright
    sky = mix(sky, dot(sky, vec3(0.2126, 0.7152, 0.0722)) * vec3(0.93, 0.96, 1.0), look.veil);
    sky += mix(NIGHT_HORIZON, NIGHT_ZENITH, smoothstep(-0.04, 0.55, direction.y)) * look.night;
    if (look.stars > 0.002 && pixel > 0.0)
        sky += starLight(direction, pixel) * look.stars;
    return sky;
}
