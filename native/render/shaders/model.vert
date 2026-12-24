#version 460
#extension GL_GOOGLE_include_directive : require
#include "model.glsl"
#include "skin.glsl"

layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;
layout(location = 0) out vec3 outNormal;
layout(location = 1) out vec2 outUv;
layout(location = 2) out vec3 outPlace;
layout(location = 3) out float outThere;
layout(location = 4) out vec3 outAtPart;

void main() {
    mat4 now = placeNow();
    vec3 at = position;
    vec3 facing = normal;
    if (tyre != kNoTyre) {
        ShapedTyre shaped = shapedTyre(tyres[tyre], position, normal);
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
