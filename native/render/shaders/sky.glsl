// A clear sky: Three.js's Sky (MIT, three.js authors; after Preetham, Shirley and Smits, "A Practical Analytic Model
// for Daylight") with the settings and the limits of the web version's golden-hour-environment.ts

const float PI = 3.141592653589793;

const float TURBIDITY = 2.8;
const float RAYLEIGH = 1.8;
const float MIE_COEFFICIENT = 0.005;
const float MIE_G = 0.8;
/// Brings the sky to the brightness the rest of the scene is lit for
const float SCALE = 0.15;
const float SUN_DISC_MOST = 30.0;

/// Light that comes from a direction
/// @param sunDisc 1 with the sun itself, 0 with only the glow around it
vec3 skyLight(vec3 direction, vec3 toSun, float sunDisc) {
    // What the air takes out of the light and scatters, for each colour: molecules, then haze
    const vec3 betaR = vec3(5.804542996261093e-6, 1.3562911419845635e-5, 3.0265902468824876e-5) * RAYLEIGH;
    const vec3 betaM = 0.434 * (0.2 * TURBIDITY * 10e-18) *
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
    return ((light + 0.1 * left) * 0.04 + sun + vec3(0.0, 0.0003, 0.00075)) * SCALE;
}
