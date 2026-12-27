// Included by tone_map.frag, and read as C++ by tests/colour_look_test.cpp

// As in colour_look.hpp: each is a nudge, 0 for none
struct ColourLook {
    /// Added to the dark parts, and to the bright ones
    vec3 shadows;
    /// Red up and blue down
    float warmth;
    vec3 highlights;
    /// Towards magenta, away from green
    float tint;
    float saturation;
    /// Of black
    float lift;
};

/// A colour as the web version's applyLook makes it (grade-lut.ts; the web bakes a table of it)
/// @param c what the screen shows, as the eye sees it (gamma 2.2), 0 to 1
vec3 looked(vec3 c, ColourLook look) {
    c = c + (vec3(1.0) - c) * look.lift;
    c = c + vec3(look.warmth + look.tint * 0.5, -look.tint, -look.warmth + look.tint * 0.5);
    float y = dot(c, vec3(0.2126, 0.7152, 0.0722));
    c = vec3(y) + (c - vec3(y)) * (1.0 + look.saturation);
    c = c + look.shadows * (1.0 - smoothstep(0.05, 0.55, y)) + look.highlights * smoothstep(0.45, 0.95, y);
    return clamp(c, 0.0, 1.0);
}
