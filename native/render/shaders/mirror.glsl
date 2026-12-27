// The mirrors' own maths, from the web version's mirror-reflection.ts and virtual-mirror.ts

/// Where in the picture of what is behind the car a point of a mirror's glass looks (car_mirrors.cpp's mirrorLookup)
/// @param eye the driver's; w is how far away things are shown exactly where they are
/// @param window what the picture shows a metre away from its camera: left, bottom, right, top
/// @returns from its top left, 0 to 1
vec2 seenInMirror(vec3 place, vec3 normal, vec4 eye, vec3 camera, vec4 window) {
    vec3 facing = normalize(normal + vec3(0.0, 0.0, 1e-6));
    vec3 ray = normalize(place - eye.xyz);
    vec3 at = place + (ray - facing * (2.0 * dot(ray, facing))) * eye.w - camera;
    vec2 behind = at.xy / max(-at.z, 1e-3);
    vec2 share = clamp((behind - window.xy) / (window.zw - window.xy), 0.0, 1.0);
    return vec2(share.x, 1.0 - share.y);
}

/// How far outside a box with round corners, which has its middle at 0; negative inside
float outsideBox(vec2 at, vec2 halfSize, float radius) {
    vec2 q = abs(at) - halfSize + radius;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
}

/// The HUD's mirror this far outside its edge (negative inside): a dark rim with a lighter line in it
/// @param light what the mirror shows there
vec3 framed(vec3 light, float outside) {
    float rim = smoothstep(-3.0, -1.5, outside);
    float line = smoothstep(-4.5, -3.0, outside) * (1.0 - rim);
    return mix(mix(light, vec3(0.006), rim), vec3(0.6), line * 0.25);
}
