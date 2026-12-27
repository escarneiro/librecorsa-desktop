#version 460

// A headlight's beam in the rain (src/lib/render/headlight-cones.ts): an open cone, SIDES round and RINGS long
layout(push_constant) uniform View {
    mat4 toPicture;
    /// And how quickly the haze hides things, for each metre
    vec4 eye;
};
layout(location = 0) in mat4 toWorld;
/// Its strength, and how high the road is
layout(location = 4) in vec2 cone;
layout(location = 0) out float outAlong;
layout(location = 1) out float outFacing;
layout(location = 2) out float outOverRoad;
layout(location = 3) out float outStrength;

const int SIDES = 20;
const int RINGS = 6;
const ivec2 CORNERS[6] = {{0, 0}, {1, 0}, {1, 1}, {0, 0}, {1, 1}, {0, 1}};

void main() {
    int square = gl_VertexIndex / 6;
    ivec2 corner = CORNERS[gl_VertexIndex % 6];
    float turned = float(square % SIDES + corner.x) / float(SIDES) * 6.28318530718;
    float along = float(square / SIDES + corner.y) / float(RINGS);
    vec3 away = vec3(sin(turned), -cos(turned), 0.0);
    vec4 at = toWorld * vec4(away.xy * along, along, 1.0);
    vec3 normal = normalize(mat3(toWorld) * normalize(vec3(away.xy, -1.0)));
    vec3 toEye = eye.xyz - at.xyz;
    float far = length(toEye);
    outAlong = along;
    outFacing = abs(dot(normal, toEye / max(far, 1e-4)));
    outOverRoad = at.y - cone.y;
    // None right before the lens
    outStrength = cone.x * smoothstep(1.0, 4.0, far) * exp(-eye.w * eye.w * far * far);
    gl_Position = toPicture * at;
}
