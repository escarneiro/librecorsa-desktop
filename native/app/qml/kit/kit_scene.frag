#version 440

// The kit's ground (the web's Scene in kit/sections/CoreSection.tsx): a circuit at dusk, floodlights off to the sides.
// Its layers as the browser draws them: Tailwind's gradients run in Oklab with premultiplied alpha, and each layer is
// laid over the ones below in sRGB values.

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec2 itemSize;
    float radius;
};

vec3 linearFrom(vec3 c) {
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), greaterThan(c, vec3(0.04045)));
}
vec3 srgbFrom(vec3 c) {
    c = max(c, vec3(0.0));
    return mix(c * 12.92, 1.055 * pow(c, vec3(1.0 / 2.4)) - 0.055, greaterThan(c, vec3(0.0031308)));
}
vec3 oklabFrom(vec3 srgb) {
    vec3 c = linearFrom(srgb);
    vec3 lms = mat3(0.4122214708, 0.2119034982, 0.0883024619, 0.5363325363, 0.6806995451, 0.2817188376,
                    0.0514459929, 0.1073969566, 0.6299787005) * c;
    lms = pow(max(lms, vec3(0.0)), vec3(1.0 / 3.0));
    return mat3(0.2104542553, 1.9779984951, 0.0259040371, 0.7936177850, -2.4285922050, 0.7827717662, -0.0040720468,
                0.4505937099, -0.8086757660) * lms;
}
vec3 srgbFromOklab(vec3 lab) {
    vec3 lms = mat3(1.0, 1.0, 1.0, 0.3963377774, -0.1055613458, -0.0894841775, 0.2158037573, -0.0638541728,
                    -1.2914855480) * lab;
    lms = lms * lms * lms;
    return srgbFrom(mat3(4.0767416621, -1.2684380046, -0.0041960863, -3.3077115913, 2.6097574011, -0.7034186147,
                         0.2309699292, -0.3413193965, 1.7076147010) * lms);
}

/// Between two colours with alpha, in Oklab with premultiplied alpha; sRGB out, not premultiplied
vec4 between(vec4 a, vec4 b, float t) {
    float alpha = mix(a.a, b.a, t);
    if (alpha <= 0.0)
        return vec4(0.0);
    vec3 lab = mix(oklabFrom(a.rgb) * a.a, oklabFrom(b.rgb) * b.a, t) / alpha;
    return vec4(srgbFromOklab(lab), alpha);
}

/// Over what is below, in sRGB values
vec3 over(vec3 below, vec4 c) {
    return mix(below, c.rgb, c.a);
}

const vec3 TITANIUM = vec3(0x1b, 0x1f, 0x2b) / 255.0;
const vec3 CARBON = vec3(0x11, 0x13, 0x1a) / 255.0;
const vec3 VOID = vec3(0x08, 0x09, 0x0d) / 255.0;
const vec3 CYAN = vec3(0x00, 0xe5, 0xff) / 255.0;
const vec3 AMBER = vec3(0xff, 0xb3, 0x00) / 255.0;
const vec3 FOG = vec3(0xc5, 0xcb, 0xd8) / 255.0;

/// How far along an elliptical radial gradient at `centre` (sized farthest-corner) this point is
float radialAt(vec2 p, vec2 centre, vec2 size) {
    vec2 side = max(centre, size - centre);
    vec2 r = side * sqrt(2.0);
    return length((p - centre) / r);
}

float erf_(float x) {
    float s = sign(x);
    float a = abs(x);
    float t = 1.0 + (0.278393 + (0.230389 + 0.078108 * (a * a)) * a) * a;
    t *= t;
    return s - s / (t * t);
}

void main() {
    vec2 p = qt_TexCoord0 * itemSize;
    vec2 size = itemSize;

    // from-titanium via-carbon to-void, top to bottom
    float y = p.y / size.y;
    vec3 c = y < 0.5 ? between(vec4(TITANIUM, 1.0), vec4(CARBON, 1.0), y / 0.5).rgb
                     : between(vec4(CARBON, 1.0), vec4(VOID, 1.0), (y - 0.5) / 0.5).rgb;
    // Cyan from the top left, gone at 40 %; amber from the bottom right, gone at 45 %
    float t = radialAt(p, size * vec2(0.12, 0.0), size);
    c = over(c, between(vec4(CYAN, 0.16), vec4(0.0), clamp(t / 0.4, 0.0, 1.0)));
    t = radialAt(p, size * vec2(0.92, 1.0), size);
    c = over(c, between(vec4(AMBER, 0.14), vec4(0.0), clamp(t / 0.45, 0.0, 1.0)));
    // A soft fog disc, 288 px wide, 96 px above the top, its right edge at three quarters; blurred by 64 px
    vec2 disc = vec2(size.x * 0.75 - 144.0, -96.0 + 144.0);
    float glow = 0.5 + 0.5 * erf_((144.0 - length(p - disc)) / (64.0 * 1.41421356));
    c = over(c, vec4(FOG, 0.06 * glow));
    // A 1 px line at 62 % down
    float lineTop = floor(size.y * 0.62);
    if (p.y >= lineTop && p.y < lineTop + 1.0)
        c = over(c, vec4(1.0, 1.0, 1.0, 0.08));
    // The bottom two fifths darken towards the bottom
    float fromBottom = (size.y - p.y) / (size.y * 0.4);
    if (fromBottom < 1.0)
        c = over(c, between(vec4(VOID, 0.9), vec4(0.0), clamp(fromBottom, 0.0, 1.0)));

    // Rounded corners
    vec2 q = abs(p - 0.5 * size) - 0.5 * size + radius;
    float outside = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
    float a = clamp(0.5 - outside, 0.0, 1.0) * qt_Opacity;
    fragColor = vec4(c * a, a);
}
