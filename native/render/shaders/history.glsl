// What was found before, brought no farther from what is found now than its neighbours are from each other (variance
// clipping, by Marco Salvi; and Playdead's temporal reprojection, MIT; LICENSE.clouds)

/// @param sum of the pixel and its neighbours, and of their squares
/// @param wide how many standard deviations it may be away
vec4 clipHistory(vec4 before, vec4 now, vec4 sum, vec4 squares, float count, float wide) {
    vec4 mean = sum / count;
    vec4 room = sqrt(max(squares / count - mean * mean, vec4(0.0))) * wide;
    vec4 low = mean - room;
    vec4 high = mean + room;
    vec3 middle = 0.5 * (high.rgb + low.rgb);
    vec3 reach = 0.5 * (high.rgb - low.rgb) + 1e-7;
    vec4 off = before - vec4(middle, mean.a);
    vec3 share = abs(off.rgb / reach);
    float most = max(share.x, max(share.y, share.z));
    return most > 1.0 ? vec4(middle, mean.a) + off / most : before;
}
