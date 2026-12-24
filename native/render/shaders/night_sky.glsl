#include "night_glow.glsl"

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
