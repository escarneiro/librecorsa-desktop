// The maps of how much cloud the sun shines through; included after clouds.glsl, and read as C++ by
// tests/cloud_march_test.cpp. Steps lie on planes that stay where they are when the maps move (Structured Volume
// Sampling, by Huw Bowles et al., MIT; LICENSE.clouds).

const float TAIL = 2.0;

float firstOf(float selected, float yes, float no) {
    return selected > 0.0 ? yes : no;
}
float signOf(float x) {
    return x < 0.0 ? -1.0 : 1.0;
}

/// Which way the planes face: one of the three corners of an icosahedron around a direction, by chance, the nearer ones
/// more often
vec3 planesFor(vec3 way, float jitter) {
    const float a = 0.85065080835204;
    const float b = 0.5257311121191336;
    const float t = 0.6180339887498948;
    const float s = 0.38196601125010515;
    vec3 d = vec3(abs(way.x), abs(way.y), abs(way.z));
    float first = d.x + d.y * s - d.z * t;
    float second = d.y - d.x * t + d.z * s;
    float third = d.x * s - d.y * t + d.z;
    vec3 sides = vec3(signOf(way.x), signOf(way.y), signOf(way.z));
    vec3 p = vec3(firstOf(first, a, -b), firstOf(first, b, 0.0), firstOf(first, 0.0, a)) * sides;
    vec3 q = vec3(firstOf(second, 0.0, a), firstOf(second, a, -b), firstOf(second, b, 0.0)) * sides;
    vec3 r = vec3(firstOf(third, b, 0.0), firstOf(third, 0.0, a), firstOf(third, a, -b)) * sides;
    // Always in the same order, so that the chance falls alike everywhere
    const vec3 order = vec3(0.5, 0.5, 1.0);
    vec3 swap;
    if (dot(p, order) > dot(q, order)) {
        swap = p;
        p = q;
        q = swap;
    }
    if (dot(q, order) > dot(r, order)) {
        swap = q;
        q = r;
        r = swap;
    }
    if (dot(p, order) > dot(q, order)) {
        swap = p;
        p = q;
        q = swap;
    }
    float forP = exp((dot(p, way) - 1.0) * 40.0);
    float forQ = exp((dot(q, way) - 1.0) * 40.0);
    float forR = exp((dot(r, way) - 1.0) * 40.0);
    float at = jitter * (forP + forQ + forR);
    return at < forP ? p : at < forP + forQ ? q : r;
}

/// The ray of sunlight through a place, from where it meets the top of the clouds that throw shadows, and how far it goes
/// among them
struct Sunbeam {
    vec3 from;
    float far;
};
Sunbeam sunbeamAt(vec3 through) {
    vec3 sunward = vec3(field.toSun.x, field.toSun.y, field.toSun.z);
    float height = heightOf(through);
    Sunbeam beam;
    float top = outOf(through, height, sunward, field.heights.a);
    beam.from = through + sunward * top;
    float far = into(beam.from, field.heights.a, sunward * -1.0, field.heights.b);
    beam.far = top == MISSED ? 0.0 : far < 0.0 ? 1e6 : far;
    return beam;
}

/// r: how far the front of the clouds is, g: how much of the light they stop in a metre, b: how much cloud there is in
/// all, a: and still behind that
vec4 cloudsFromSun(Sunbeam beam, float jitter, float blur) {
    vec3 way = vec3(-field.toSun.x, -field.toSun.y, -field.toSun.z);
    vec3 normal = planesFor(onGlobe(way), jitter);
    float apart = clamp(beam.far / care.steps, care.shortest, LONGEST_STEP);
    float steep = dot(onGlobe(way), normal);
    float stride = apart / abs(steep);
    // Where the planes are doesn't depend on the ray: by the globe's middle, but in two parts, for a float's sake
    float past = mod(dot(onGlobe(beam.from), normal) + mod(dot(onGlobe(vec3(0.0, GLOBE, 0.0)), normal), apart), apart);
    float gone = -past / steep;
    if (gone < 0.0)
        gone += stride;
    gone -= stride * jitter;

    float densities = 0.0;
    float thick = 0.0;
    float tail = 0.0;
    float left = 1.0;
    float sum = 0.0;
    float weight = 0.0;
    float met = 0.0;
    int steps = int(care.steps);
    for (int i = 0; i < steps; i++) {
        if (gone > beam.far)
            break;
        vec3 at = beam.from + way * gone;
        float height = heightOf(at);
        Cells cells = cellsOver(upAt(at, height), height, blur, true);
        if (cells.any) {
            float density = cloudIn(cells, at, height, blur, jitter).density;
            if (density > LEAST) {
                densities += density;
                thick += density * stride;
                left *= exp(-density * stride);
                sum += gone * left;
                weight += left;
                met += 1.0;
            }
        }
        if (left <= care.leastLeft) {
            tail = min(TAIL * stride * exp(1.0 - met), stride * 0.5);
            break;
        }
        gone += stride;
    }
    if (met == 0.0)
        return vec4(beam.far, 0.0, 0.0, 0.0);
    // Where nothing is left, the weights are too small for a float
    float front = weight > 0.0 ? min(sum / weight, beam.far) : max(gone, 0.0);
    return vec4(front, densities / met, thick, tail);
}
