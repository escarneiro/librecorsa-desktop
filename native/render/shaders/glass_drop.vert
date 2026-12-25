#version 460

// A drop on the water map, from src/lib/render/windscreen-water.ts
layout(push_constant) uniform Map {
    /// The glass's width and height (m)
    vec2 extent;
    float largest;
    /// 1 for a visor's, which are out of focus
    float soft;
};
layout(location = 0) in vec4 drop;
layout(location = 1) in vec2 stretch;
layout(location = 0) out vec2 outAt;
layout(location = 1) out vec2 outWay;
/// Its height, how long its tail is, and what its outline is chosen by
layout(location = 2) out vec3 outShape;

void main() {
    float drawnOut = length(stretch);
    vec2 way = drawnOut > 1e-4 ? stretch / drawnOut : vec2(0.0, 1.0);
    vec2 side = vec2(way.y, -way.x);
    vec2 corner = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1) * 2.0 - 1.0;
    float tail = 1.0 + 1.85 * drawnOut;
    float along = corner.y > 0.0 ? corner.y : corner.y * tail;
    vec2 at = drop.xy + (side * corner.x + way * along) * drop.z * 1.12;
    outAt = vec2(corner.x, along) * 1.12;
    outWay = way;
    outShape = vec3(drop.z / largest, tail, drop.w * 12.566);
    gl_Position = vec4(at / extent * 2.0 - 1.0, 0.0, 1.0);
}
