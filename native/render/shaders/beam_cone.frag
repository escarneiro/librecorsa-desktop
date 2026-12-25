#version 460

layout(location = 0) in float along;
layout(location = 1) in float facing;
layout(location = 2) in float overRoad;
layout(location = 3) in float strength;
layout(location = 0) out vec4 outColour;

const vec3 LAMP = vec3(1.0, 0.95, 0.86);

void main() {
    // Bright near the lamp but no point at it, soft at its edges and before the road
    float shine = strength * smoothstep(0.0, 0.06, along) * pow(max(1.0 - along, 0.0), 3.0) *
                  pow(max(facing, 0.0), 1.4) * smoothstep(0.0, 0.5, overRoad);
    if (shine < 0.002)
        discard;
    outColour = vec4(LAMP * shine, 0.0);
}
