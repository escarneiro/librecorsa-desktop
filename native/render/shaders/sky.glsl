// The plain sky and its flat clouds: Three.js's Sky (MIT, three.js authors; after Preetham, Shirley and Smits, "A Practical Analytic Model
// for Daylight") with the settings and the limits of the web version's golden-hour-environment.ts

#include "night_sky.glsl"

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
    float cover;
    float density;
    float clock;
};

/// Which way it goes up at a corner of a grid
vec2 slopeAt(vec2 corner) {
    vec3 p = fract(corner.xyx * vec3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yzx + 33.33);
    return fract((p.xx + p.yz) * p.zy) * 2.0 - 1.0;
}

/// Hills and hollows about 1 apart, from -1 to 1
float hills(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    float a = dot(slopeAt(i), f);
    float b = dot(slopeAt(i + vec2(1.0, 0.0)), f - vec2(1.0, 0.0));
    float c = dot(slopeAt(i + vec2(0.0, 1.0)), f - vec2(0.0, 1.0));
    float d = dot(slopeAt(i + vec2(1.0, 1.0)), f - vec2(1.0, 1.0));
    return mix(mix(a, b, u.x), mix(c, d, u.x), u.y) * 1.6;
}

/// Clouds painted on a ceiling, laid over the sky's light
/// @param glow what the air scatters towards the eye, `left` what it lets through
vec3 flatClouds(vec3 sky, vec3 direction, SkyLook look, vec3 glow, vec3 left, float sunStrength, float cosTheta) {
    vec2 at = direction.xz / (direction.y * 0.55) * 0.2 + look.clock * 0.02;
    float drift = look.clock * 0.006;
    float noise = 0.0;
    vec2 p = at;
    for (int i = 0; i < 4; i++) {
        noise += hills(p) / float(1 << i);
        p = p * 2.0 + drift;
    }
    noise = clamp(noise * 0.7 + 0.5, 0.0, 1.0);
    float covered = clamp(look.cover + hills(at * 0.3) * 0.37 * 0.6, 0.0, 1.0);
    float depth = max(noise - (1.0 - covered), 0.0);
    float overHorizon = smoothstep(0.0, 0.06, direction.y);
    float inside = smoothstep(0.0, 0.3, depth) * overHorizon;

    // Darker inside, and bright at the rims towards the sun
    float beer = exp(-4.0 * depth);
    float shade = mix(0.45, 1.0, clamp(beer * (1.0 - beer * beer) * 2.6, 0.0, 1.0));
    float silver = clamp(0.51 / pow(1.49 - 1.4 * cosTheta, 1.5), 0.0, 3.0) * inside * (1.0 - inside) * 4.0;
    vec3 sun = sunStrength * left * 0.22 * 0.04;
    vec3 cloud = glow * 0.04 + vec3(0.0, 0.0003, 0.00075) + sun * (shade + silver * 0.6);
    cloud *= max(smoothstep(-0.08, 0.3, look.toSun.y), 0.03);

    float alpha = (1.0 - exp(-12.0 * depth * look.density)) * overHorizon;
    sky -= 0.1 * left * 0.04 * alpha;
    return mix(sky, mix(sky, cloud, left), alpha);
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
    vec3 sky = (light + 0.1 * left) * 0.04 + sun + vec3(0.0, 0.0003, 0.00075);
    if (look.cover > 0.0 && direction.y > 0.0)
        sky = flatClouds(sky, direction, look, light, left, sunStrength, cosTheta);
    sky *= look.toSun.w;
    // Rain clouds close the sky: its blue goes to a cool grey as bright
    sky = mix(sky, dot(sky, vec3(0.2126, 0.7152, 0.0722)) * vec3(0.93, 0.96, 1.0), look.veil);
    sky += nightGlow(direction) * look.night;
    if (look.stars > 0.002 && pixel > 0.0)
        sky += starLight(direction, pixel) * look.stars;
    return sky;
}
