// Which part of a streak of rain falls outside a closed car, from src/lib/render/rain-fx.ts

/// @param low @param high of the dry room, and `glass` its windscreen, all in the car's axes (content/cabin.hpp)
/// @returns from where to where along it, 0 at the head and 1 at the tail; both 0 if all of it would be inside
vec2 outsideCabin(vec3 head, vec3 tail, vec3 low, vec3 high, vec4 glass) {
    vec3 way = tail - head;
    float enters = 0.0;
    float leaves = 1.0;
    for (int axis = 0; axis < 3; axis++) {
        if (abs(way[axis]) < 1e-6) {
            if (head[axis] < low[axis] || head[axis] > high[axis])
                return vec2(0.0, 1.0);
        } else {
            float a = (low[axis] - head[axis]) / way[axis];
            float b = (high[axis] - head[axis]) / way[axis];
            enters = max(enters, min(a, b));
            leaves = min(leaves, max(a, b));
        }
    }
    float towards = dot(glass.xyz, way);
    float left = glass.w - dot(glass.xyz, head);
    if (abs(towards) < 1e-6) {
        if (left < 0.0)
            return vec2(0.0, 1.0);
    } else if (towards > 0.0) {
        leaves = min(leaves, left / towards);
    } else {
        enters = max(enters, left / towards);
    }
    if (enters >= leaves)
        return vec2(0.0, 1.0);
    // The longer of the two pieces outside
    float after = 1.0 - leaves;
    if (enters <= 0.02 && after <= 0.02)
        return vec2(0.0, 0.0);
    return enters >= after ? vec2(0.0, enters) : vec2(leaves, 1.0);
}
