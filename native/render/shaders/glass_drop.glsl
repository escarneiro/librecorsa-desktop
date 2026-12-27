// The water map: how high the water stands on the glass (r, as a share of the largest drop) and its slope across and
// up (g, b). What is highest covers the rest, by the depth.

/// The slopes that fit are half of this to either side
const float SLOPES = 3.6;

#ifdef WRITES_WATER
layout(location = 0) out vec4 outWater;

void writeWater(float height, vec2 slope) {
    gl_FragDepth = height;
    outWater = vec4(height, clamp(slope / SLOPES + 0.5, 0.0, 1.0), 1.0);
}
#endif
