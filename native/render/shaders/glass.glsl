// The panes of glass in the interface (render/glass.hpp), shared by the shaders that blur behind them

const int MOST_PANES = 16;

layout(std140, set = 1, binding = 1) uniform Panes {
    /// x: how many
    ivec4 paneCount;
    /// Window pixels: left, top, right, bottom
    vec4 paneRect[MOST_PANES];
    /// What of the pane can be seen, as rect
    vec4 paneClip[MOST_PANES];
    /// x: corner radius in pixels, y: opacity
    vec4 paneLook[MOST_PANES];
};

/// How much of this pixel is behind glass, 0 to 1
float underGlass(vec2 pixel) {
    float most = 0.0;
    for (int i = 0; i < paneCount.x; i++) {
        vec4 clip = paneClip[i];
        if (any(lessThan(pixel, clip.xy)) || any(greaterThanEqual(pixel, clip.zw)))
            continue;
        vec4 rect = paneRect[i];
        float radius = paneLook[i].x;
        vec2 centre = 0.5 * (rect.xy + rect.zw);
        vec2 half_ = 0.5 * (rect.zw - rect.xy);
        // Distance outside the rounded rectangle; negative inside
        vec2 q = abs(pixel - centre) - half_ + radius;
        float outside = length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - radius;
        most = max(most, clamp(0.5 - outside, 0.0, 1.0) * paneLook[i].y);
    }
    return most;
}
