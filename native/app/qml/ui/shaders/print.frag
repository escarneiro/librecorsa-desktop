#version 440

// What is printed over a broadcast's cards: thin slanted lines, or a grid of dots over a fading light

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    /// This item's size
    vec2 itemSize;
    /// Not multiplied by its alpha
    vec4 colour;
    /// 1 for the dots over a light, 2 for dots alone, 0 for the lines
    float dots;
    /// Of the top right corner
    float corner;
};

void main() {
    vec2 p = qt_TexCoord0 * itemSize;
    float a;
    if (dots > 1.5) {
        // A radial one of 6 px
        a = 1.0 - smoothstep(1.2, 1.7, length(mod(p, 6.0) - 3.0));
    } else if (dots > 0.5) {
        // CSS's linear-gradient(155deg, colour, transparent 76%) under a radial one of 7 px
        const float turn = radians(155.0);
        vec2 way = vec2(sin(turn), -cos(turn));
        float length_ = abs(itemSize.x * way.x) + abs(itemSize.y * way.y);
        float along = dot(p - 0.5 * itemSize, way) / length_ + 0.5;
        float light = 1.0 - clamp(along / 0.76, 0.0, 1.0);
        float dot_ = 1.0 - smoothstep(1.25, 1.7, length(mod(p, 7.0) - 3.5));
        a = 1.0 - (1.0 - light) * (1.0 - dot_);
    } else {
        // Every 11 px along the way of -52 degrees, 1 px wide
        const float turn = radians(-52.0);
        float along = mod(dot(p, vec2(sin(turn), -cos(turn))), 11.0);
        a = clamp(1.0 - abs(along - 0.5), 0.0, 1.0);
    }
    vec2 past = vec2(p.x - (itemSize.x - corner), corner - p.y);
    if (past.x > 0.0 && past.y > 0.0)
        a *= clamp(corner - length(past) + 0.5, 0.0, 1.0);
    a *= colour.a * qt_Opacity;
    fragColor = vec4(colour.rgb * a, a);
}
