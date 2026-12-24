#version 460

// Smooths what occlusion.frag found along one way, but not over the edges of things
layout(set = 0, binding = 0) uniform sampler2D found;
layout(push_constant) uniform Way {
    vec2 onePixel;
};
layout(location = 0) in vec2 at; // -1 to 1
layout(location = 0) out vec2 outFound;

const int REACH = 4;
/// What is nearer or farther by this share of the distance is something else
const float SAME = 0.04;

void main() {
    vec2 uv = at * 0.5 + 0.5;
    vec2 own = textureLod(found, uv, 0.0).rg;
    float tolerance = own.g * SAME + 0.05;
    float sum = own.r;
    float weights = 1.0;
    for (int i = 1; i <= REACH; i++) {
        float weight = exp(-float(i * i) / float(REACH * REACH) * 2.0);
        for (int side = -1; side <= 1; side += 2) {
            vec2 other = textureLod(found, uv + onePixel * float(i * side), 0.0).rg;
            float w = weight * max(0.0, 1.0 - abs(other.g - own.g) / tolerance);
            sum += other.r * w;
            weights += w;
        }
    }
    outFound = vec2(sum / weights, own.g);
}
