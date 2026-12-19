#version 440

// CSS's box-shadow on a rounded box: blurred, offset and spread, drawn only outside the box (or, inset, only inside
// it). The blurred rounded box follows the method of Evan Wallace's "Fast Rounded Rectangle Shadows" (2016): exact
// across, a few samples down.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    /// This item's size
    vec2 itemSize;
    /// The box casting it, in this item: left, top, right, bottom
    vec4 box;
    /// Its corner radius
    float radius;
    /// x, y: offset; z: standard deviation of the blur (half the CSS blur radius); w: spread
    vec4 shadow;
    /// Not multiplied by its alpha
    vec4 colour;
    /// 1 for an inset shadow
    float inset;
};

/// Distance outside a rounded box; negative inside
float outside(vec2 p, vec4 b, float r) {
    vec2 centre = 0.5 * (b.xy + b.zw);
    vec2 half_ = max(0.5 * (b.zw - b.xy), vec2(0.0));
    r = min(r, min(half_.x, half_.y));
    vec2 q = abs(p - centre) - half_ + r;
    return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - r;
}

float coverage(vec2 p, vec4 b, float r) {
    return clamp(0.5 - outside(p, b, r), 0.0, 1.0);
}

vec2 erf2(vec2 x) {
    vec2 s = sign(x);
    vec2 a = abs(x);
    x = 1.0 + (0.278393 + (0.230389 + 0.078108 * (a * a)) * a) * a;
    x *= x;
    return s - s / (x * x);
}

float gaussian(float x, float sigma) {
    return exp(-(x * x) / (2.0 * sigma * sigma)) / (2.50662827463 * sigma);
}

/// The blurred box across, at height y from its centre
float acrossAt(float x, float y, float sigma, float corner, vec2 half_) {
    float delta = min(half_.y - corner - abs(y), 0.0);
    float curved = half_.x - corner + sqrt(max(0.0, corner * corner - delta * delta));
    vec2 integral = 0.5 + 0.5 * erf2((x + vec2(-curved, curved)) * (0.70710678 / sigma));
    return integral.y - integral.x;
}

float blurredBox(vec2 p, vec4 b, float sigma, float corner) {
    vec2 centre = 0.5 * (b.xy + b.zw);
    vec2 half_ = max(0.5 * (b.zw - b.xy), vec2(0.0));
    corner = min(corner, min(half_.x, half_.y));
    p -= centre;
    float low = p.y - half_.y;
    float high = p.y + half_.y;
    float start = clamp(-3.0 * sigma, low, high);
    float end = clamp(3.0 * sigma, low, high);
    float step_ = (end - start) / 4.0;
    float y = start + step_ * 0.5;
    float value = 0.0;
    for (int i = 0; i < 4; i++) {
        value += acrossAt(p.x, p.y - y, sigma, corner, half_) * gaussian(y, sigma) * step_;
        y += step_;
    }
    return value;
}

/// The shadow's shape, blurred or not
float shape(vec2 p, vec4 b, float r) {
    return shadow.z > 0.0 ? blurredBox(p, b, shadow.z, r) : coverage(p, b, r);
}

void main() {
    vec2 p = qt_TexCoord0 * itemSize;
    float s = shadow.w;
    float a;
    if (inset > 0.5) {
        // Inside the box, where the box moved by the offset and shrunk by the spread doesn't reach
        vec4 hole = box + vec4(shadow.xy, shadow.xy) + vec4(s, s, -s, -s);
        a = coverage(p, box, radius) * (1.0 - shape(p, hole, max(radius - s, 0.0)));
    } else {
        vec4 caster = box + vec4(shadow.xy, shadow.xy) + vec4(-s, -s, s, s);
        a = shape(p, caster, radius + s) * (1.0 - coverage(p, box, radius));
    }
    a *= colour.a * qt_Opacity;
    fragColor = vec4(colour.rgb * a, a);
}
