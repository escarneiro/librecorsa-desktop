#version 460

// How much of the light from all around reaches each place, from the depths of the picture: the web's screen-ao.ts
layout(set = 0, binding = 0) uniform sampler2D depths; // Nearest / distance; 0 for the sky
layout(push_constant) uniform View {
    vec2 metres; // Right and up, from a place in the picture (-1 to 1) at a distance of 1 m
    float shift; // The picture's middle lies this far right of where the camera looks
    float nearest;
    float pixels; // For a metre at a distance of 1 m
    int samples;
};
layout(location = 0) out vec2 outFound;

/// What stands within this takes light (m), but never more than this share of the picture's height
const float RADIUS = 1.0;
const float MOST_OF_HEIGHT = 0.12;
const float STRENGTH = 2.0;
/// Creases shallower than this don't count (m, more from afar), nor what rises less steeply (sine)
const float SHALLOW = 0.03;
const float FLAT = 0.22;
const float TURNS = 7.0;
const float FULL_CIRCLE = 6.2831853;
const float SKY = 65000.0;

ivec2 size = textureSize(depths, 0);

float depthAt(ivec2 pixel) {
    return texelFetch(depths, clamp(pixel, ivec2(0), size - 1), 0).r;
}

/// Seen from the camera: right, up, towards the eye
vec3 placeOf(ivec2 pixel, float depth) {
    vec2 at = (vec2(pixel) + 0.5) / vec2(size) * 2.0 - 1.0;
    float far = nearest / max(depth, 1e-9);
    return vec3((at.x - shift) * metres.x, -at.y * metres.y, -1.0) * far;
}

vec3 placeAt(ivec2 pixel) {
    return placeOf(pixel, depthAt(pixel));
}

void main() {
    // This is half the size
    ivec2 pixel = ivec2(floor(gl_FragCoord.xy * vec2(size) / vec2((size + 1) / 2)));
    float depth = depthAt(pixel);
    if (depth <= 1e-7) {
        outFound = vec2(1.0, SKY);
        return;
    }
    vec3 place = placeOf(pixel, depth);
    float far = -place.z;
    float reach = min(RADIUS * pixels / far, MOST_OF_HEIGHT * float(size.y));
    if (reach < 1.0) {
        outFound = vec2(1.0, far);
        return;
    }
    // Which way the surface faces: from the flatter side of each pair, or a silhouette would tilt it
    vec3 right = placeAt(pixel + ivec2(1, 0));
    vec3 left = placeAt(pixel - ivec2(1, 0));
    vec3 down = placeAt(pixel + ivec2(0, 1));
    vec3 up = placeAt(pixel - ivec2(0, 1));
    vec3 across = abs(right.z - place.z) < abs(place.z - left.z) ? right - place : place - left;
    vec3 along = abs(down.z - place.z) < abs(place.z - up.z) ? down - place : place - up;
    vec3 n = normalize(cross(across, along));
    if (dot(n, place) > 0.0)
        n = -n;

    // Along a spiral, turned by another angle for each pixel
    float turned = fract(52.9829189 * fract(dot(gl_FragCoord.xy, vec2(0.06711056, 0.00583715)))) * FULL_CIRCLE;
    float shallow = SHALLOW * (1.0 + far * 0.05);
    float sum = 0.0;
    for (int i = 0; i < samples; i++) {
        float share = (float(i) + 0.5) / float(samples);
        float angle = share * TURNS * FULL_CIRCLE + turned;
        vec2 there = vec2(pixel) + 0.5 + vec2(cos(angle), sin(angle)) * share * reach;
        ivec2 at = ivec2(floor(there));
        if (any(lessThan(at, ivec2(0))) || any(greaterThanEqual(at, size)))
            continue;
        float other = depthAt(at);
        if (other <= 1e-7)
            continue;
        vec3 to = placeOf(at, other) - place;
        float squared = dot(to, to);
        float near = max(RADIUS * RADIUS - squared, 0.0);
        sum += near * near * near * max((dot(to, n) - FLAT * sqrt(squared) - shallow) / (squared + 0.01), 0.0);
    }
    float radius2 = RADIUS * RADIUS;
    float lit = 1.0 - sum * STRENGTH * 5.0 / (radius2 * radius2 * radius2 * float(samples));
    outFound = vec2(max(0.0, lit), far);
}
