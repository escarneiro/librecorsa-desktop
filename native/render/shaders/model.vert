#version 460
#extension GL_GOOGLE_include_directive : require
#ifdef FIELD
#define THIS_CAR seen[gl_InstanceIndex]
#endif
#ifdef COPIES
#define THIS_COPY gl_InstanceIndex
#endif
#include "model.glsl"
#include "skin.glsl"
#ifdef COLOURS
// For models with coloured vertices (ModelParts::coloured), two numbers in each
layout(set = 0, binding = 11, std430) readonly buffer Colours {
    uvec2 colours[];
};
const int NO_COLOURS = -2147483647 - 1;
layout(location = 6) out vec4 outTint;
#endif

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;
layout(location = 0) out vec3 outNormal;
layout(location = 1) out vec2 outUv;
layout(location = 2) out vec3 outPlace;
layout(location = 3) out float outThere;
layout(location = 4) out vec3 outAtPart;
#ifdef FIELD
layout(location = 5) flat out uint outCar;
#endif
#ifdef COPIES
layout(location = 7) out float outShown;
#endif

void main() {
#ifdef FIELD
    outCar = THIS_CAR;
    // Not there on this car: its triangles are drawn nowhere
    if (shareOfPart() == 0.0) {
        outNormal = outPlace = outAtPart = vec3(0.0);
        outUv = vec2(0.0);
        outThere = 0.0;
#ifdef COLOURS
        outTint = vec4(0.0);
#endif
        gl_Position = vec4(2.0, 2.0, 2.0, 1.0);
        return;
    }
#endif
#ifdef COLOURS
    outTint = vec4(1.0);
    if (toColours != NO_COLOURS) {
        uvec2 c = colours[gl_VertexIndex + toColours];
        outTint = vec4(unpackUnorm2x16(c.x), unpackUnorm2x16(c.y));
    }
#endif
    mat4 now = placeNow();
#ifdef COPIES
    outTint *= vec4(copies[seen[THIS_COPY].x].colour.rgb, 1.0);
    // How much of it its level draws (the web's lod-fade.ts): the scene's distance, in the mirrors too
    vec4 range = ranges[seen[THIS_COPY].y];
    float away = distance(now[3].xyz, view.xyz) * view.w;
    outShown = min(smoothstep(range.x, range.y, away), 1.0 - smoothstep(range.z, range.w, away));
#endif
    vec3 at = position;
    vec3 facing = normal;
    if (tyreOfPart() != kNoTyre) {
        ShapedTyre shaped = shapedTyre(shapeOfTyre(), position, normal);
        at = shaped.place;
        facing = shaped.normal;
    }
    // Directions on a surface keep at right angles to it even where the world matrix stretches it
    mat3 w = mat3(now);
    outNormal = mat3(cross(w[1], w[2]), cross(w[2], w[0]), cross(w[0], w[1])) * facing;
    outUv = uv;
    outAtPart = position * length(w[0]);
    vec4 place = now * vec4(at, 1.0);
    outThere = 1.0;
    float cable = materials[material].ground.w;
    if (cable > 0.0) {
        // Far away it would come and go between the pixels: never thinner than one, but as much fainter (the web's wire-aa.ts)
        float radius = max(cable, 0.5 * eye.w * max(dot(back.xyz, eye.xyz - place.xyz), 0.01));
        vec3 outwards = w * normal;
        place.xyz += outwards * ((radius - cable) / max(length(outwards), 1e-6));
        outThere = cable / radius;
    }
    outPlace = place.xyz;
    gl_Position = viewProjection * place;
}
