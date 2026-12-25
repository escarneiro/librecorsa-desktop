// Clouds with depth, as the web version's @takram/three-clouds has them (MIT; LICENSE.clouds): four layers of a pattern
// of cells, from which shapes and their fine detail are taken away, looked through step by step.
//
// To be included after atmosphere.glsl and cloud_field.glsl, with these in place: `field`, `care` and `sunMaps`, and
//   vec4 cellsAt(vec2 at, float blur)   the pattern of cells
//   float shapeAt(vec3 at)
//   float detailAt(vec3 at)
//   vec4 sunMapAt(vec2 at, int which)
// Read as C++ by tests/cloud_march_test.cpp.
//
// Places are in the world, in metres. The globe is a ball whose top is the world's origin; how high something is comes
// out precisely, although a float can't tell metres apart at the globe's radius.

const float GLOBE = 6360000.0;
const float SHAPE_REPEAT = 0.0003;
const float DETAIL_REPEAT = 0.006;
const float LEAST = 1e-4; // Less cloud than this is none
const float LONGEST_STEP = 1000.0;
const float LONGER = 1.01; // Each step than the one before
const float FIRST_TO_SUN = 100.0;
const float OVER_FOUR_PI = 0.07957747154594767;
const float TWO_PI = 6.283185307179586;
const int OCTAVES = 8;
const float ALBEDO = 0.3;
// The haze among the clouds
const float HAZE_DENSITY = 3e-5;
const float HAZE_THINS = 1e-3;
const float HAZE_SCATTERS = 0.9 / 1.4;
// The clouds' soft shadows with a low sun, in the maps' pixels
const float SUN_MAP_PIXEL = 1.0 / 256.0;
const int SUN_MAP_SAMPLES = 8;
const float WIDEST = 6.0;

float share(float x, float from, float to) {
    return clamp((x - from) / (to - from), 0.0, 1.0);
}

float part(vec4 v, int which) {
    return which == 0 ? v.r : which == 1 ? v.g : which == 2 ? v.b : v.a;
}

vec3 onGlobe(vec3 v) {
    return vec3(field.globeX.x * v.x + field.globeX.y * v.y + field.globeX.z * v.z,
                field.globeY.x * v.x + field.globeY.y * v.y + field.globeY.z * v.z,
                field.globeZ.x * v.x + field.globeZ.y * v.y + field.globeZ.z * v.z);
}

float heightOf(vec3 at) {
    float over = dot(at, at) + 2.0 * GLOBE * at.y;
    return over / (sqrt(GLOBE * GLOBE + over) + GLOBE);
}

vec3 upAt(vec3 at, float height) {
    return vec3(at.x, at.y + GLOBE, at.z) * (1.0 / (GLOBE + height));
}

const float MISSED = -1e9;

/// How far a ray goes until it leaves the ball that reaches up to a height; negative if that was before its start, or if
/// it misses it
float outOf(vec3 from, float height, vec3 way, float to) {
    float along = dot(from, way) + GLOBE * way.y;
    float outside = (height - to) * (2.0 * GLOBE + height + to);
    float under = along * along - outside;
    if (under < 0.0)
        return MISSED;
    float root = sqrt(under);
    return along > 0.0 ? -outside / (along + root) : root - along;
}
/// And until it first meets that ball, from above it
float into(vec3 from, float height, vec3 way, float to) {
    float along = dot(from, way) + GLOBE * way.y;
    float outside = (height - to) * (2.0 * GLOBE + height + to);
    float under = along * along - outside;
    if (under < 0.0 || along >= 0.0)
        return MISSED;
    return outside / (sqrt(under) - along);
}

/// The place in the pattern of cells over a place: the web's cube around the globe, of which every circuit has the same
/// side over it
vec2 patternAt(vec3 up) {
    vec3 n = onGlobe(up);
    float x = n.y * n.y;
    float y = n.z * n.z;
    float q = 2.0 * y - 2.0 * x - 3.0;
    float u = sqrt(1.5 + x - y - 0.5 * sqrt(q * q - 24.0 * x)) * (n.y > 0.0 ? 1.0 : -1.0);
    float v = sqrt(6.0 / (3.0 - u * u)) * n.z;
    return vec2((u * 0.5 + 0.5) * field.pattern.x + field.pattern.y,
                (v * 0.5 + 0.5) * field.pattern.x + field.pattern.z);
}

/// Where in each layer a place is, and how much of a cloud the pattern has there
struct Cells {
    float share[4];
    float cover[4];
    bool any;
};
Cells cellsOver(vec3 up, float height, float blur, bool throwing) {
    Cells found;
    bool within = false;
    for (int i = 0; i < 4; i++) {
        found.share[i] = 0.0;
        found.cover[i] = 0.0;
        within = within || (height > field.layers[i].from && height < field.layers[i].to);
    }
    found.any = false;
    if (!within)
        return found;
    vec4 cells = cellsAt(patternAt(up), blur);
    for (int i = 0; i < 4; i++) {
        CloudLayer layer = field.layers[i];
        if (height <= layer.from || height >= layer.to || (throwing && part(field.throwing, i) < 0.5))
            continue;
        float at = (height - layer.from) / (layer.to - layer.from);
        // Rounded towards the top
        float bulge = clamp(pow(at, layer.bias) * 2.0 - 1.0, -1.0, 1.0);
        float least = 1.0 - field.pattern.w * (1.0 - bulge * bulge);
        float cell = mix(pow(part(cells, i), layer.power), 1.0, layer.soft);
        found.share[i] = at;
        found.cover[i] = clamp((cell - least) / layer.soft, 0.0, 1.0);
        found.any = found.any || found.cover[i] > LEAST;
    }
    return found;
}

/// How much light the clouds stop in a metre there, and how high in them it is, for the sky's light on them
struct Cloud {
    float density;
    float up;
};
Cloud cloudIn(Cells cells, vec3 at, float height, float blur, float jitter) {
    vec3 on = onGlobe(at);
    vec3 sunk = onGlobe(vec3(at.x, at.y - height, at.z)) * (field.detail.w / (GLOBE + height));
    float shape = 1.0 - shapeAt((on - sunk) * SHAPE_REPEAT + vec3(field.globeX.w, field.globeY.w, field.globeZ.w));
    bool detailed = care.detailed > 0.5 && blur * 0.5 + (jitter - 0.5) * 0.5 < 0.5;
    float fine = detailed ? detailAt(on * DETAIL_REPEAT + vec3(field.detail.x, field.detail.y, field.detail.z)) : 0.0;
    float wisps = fine * fine * fine;
    wisps = wisps * wisps;
    Cloud cloud;
    cloud.density = 0.0;
    cloud.up = 0.0;
    for (int i = 0; i < 4; i++) {
        CloudLayer layer = field.layers[i];
        float taken = shape * layer.shape;
        float left = clamp((cells.cover[i] - taken) / max(1.0 - taken, 1e-5), 0.0, 1.0);
        if (left <= 0.0)
            continue;
        if (detailed) {
            // Wisps at the bottom, fluff at the top
            float away = mix(wisps, 1.0 - fine, share(cells.share[i], 0.2, 0.4)) * layer.detail * 0.5;
            left = clamp((left * 2.0 - away) / (1.0 - away), 0.0, 1.0);
        }
        left = clamp(left * layer.density * (0.75 * cells.share[i] + 0.25), 0.0, 1.0);
        cloud.density += left;
        cloud.up += left * (cells.share[i] * 0.5 + 0.5);
    }
    cloud.up = cloud.up / max(cloud.density, 1e-9);
    return cloud;
}

/// How much cloud there is along a way, in a few steps, each twice as long as the one before
struct Along {
    float thick;
    float far;
};
Along cloudAlong(vec3 from, vec3 way, float steps, float blur, float jitter) {
    Along along;
    along.far = 0.0;
    int count = int(max(steps + 1.0 - blur * steps - jitter, 0.0));
    if (count == 0) {
        along.thick = 0.5;
        return along;
    }
    along.thick = 0.0;
    float stride = FIRST_TO_SUN / float(count);
    float next = stride * jitter;
    for (int i = 0; i < count; i++) {
        along.far = next;
        vec3 at = from + way * next;
        float height = heightOf(at);
        Cells cells = cellsOver(upAt(at, height), height, blur, false);
        if (cells.any)
            along.thick += cloudIn(cells, at, height, blur, jitter).density * stride;
        next += stride;
        stride *= 2.0;
    }
    return along;
}

/// Which of the maps from the sun a place in the view uses, -1 for none: near a map's end, by chance the next one
int sunMapFor(float depth, float jitter) {
    int count = int(sunMaps.right.w);
    int next = -1;
    int before = -1;
    float sure = 0.0;
    for (int i = 0; i < count; i++) {
        float from = sunMaps.maps[i].span.x;
        float to = sunMaps.maps[i].span.y;
        float edge = depth < (from + to) * 0.5 ? from : to;
        float margin = edge * edge * 0.5;
        from -= margin * 0.5;
        to += margin * 0.5;
        bool last = i == count - 1;
        if (depth >= from && (last || depth < to)) {
            before = next;
            next = i;
            sure = clamp((last ? depth - from : min(depth - from, to - depth)) / max(margin, 1e-9), 0.0, 1.0);
        }
    }
    return jitter <= sure ? next : before;
}

/// How much of the farthest map counts at a place on it (0 to 1): the web version's ends at once, a line across the sky
float sunMapShare(vec2 on) {
    float off = max(abs(on.x - 0.5), abs(on.y - 0.5)) * 2.0;
    return clamp((1.0 - off) / 0.4, 0.0, 1.0);
}

/// How much cloud there is between a place and the sun, by those maps
/// @param skip not counting what is nearer than this (m)
/// @param radius of the soft edges, in the maps' pixels
/// @param turn of the samples for them
float cloudToSun(vec3 at, float height, float skip, float radius, int samples, float jitter, float turn) {
    float top = outOf(at, height, vec3(field.toSun.x, field.toSun.y, field.toSun.z), field.heights.a);
    if (sunMaps.right.w < 0.5 || top <= 0.0 || height >= field.heights.a)
        return 0.0;
    vec3 from = at - vec3(sunMaps.eye.x, sunMaps.eye.y, sunMaps.eye.z);
    float depth = dot(from, vec3(sunMaps.ahead.x, sunMaps.ahead.y, sunMaps.ahead.z));
    int which = sunMapFor((depth - sunMaps.eye.w) / (sunMaps.ahead.w - sunMaps.eye.w), jitter);
    if (which < 0)
        return 0.0;
    vec4 place = sunMaps.maps[which].place;
    vec2 on = vec2((dot(at, vec3(sunMaps.right.x, sunMaps.right.y, sunMaps.right.z)) - place.x) / place.z * 0.5 + 0.5,
                   (dot(at, vec3(sunMaps.up.x, sunMaps.up.y, sunMaps.up.z)) - place.y) / place.z * 0.5 + 0.5);
    if (on.x < 0.0 || on.x > 1.0 || on.y < 0.0 || on.y > 1.0)
        return 0.0;
    int count = radius < 0.1 ? 1 : samples;
    float sum = 0.0;
    for (int i = 0; i < count; i++) {
        float off = radius < 0.1 ? 0.0 : sqrt((float(i) + 0.5) / float(count)) * radius * SUN_MAP_PIXEL;
        float angle = float(i) * 2.39996322972865332 + turn;
        vec4 map = sunMapAt(vec2(on.x + cos(angle) * off, on.y + sin(angle) * off), which);
        sum += min(map.b + map.a, map.g * max(top - skip - map.r, 0.0));
    }
    float share = which == int(sunMaps.right.w) - 1 ? sunMapShare(on) : 1.0;
    return sum / float(count) * share;
}

/// What lights the clouds: the sun and the whole sky at the lowest and the highest cloud, and at the ground; and how much
/// of the sun's light they scatter to the eye, each time it is scattered once more
struct CloudLight {
    vec3 sunLow;
    vec3 sunHigh;
    vec3 sunGround;
    vec3 skyLow;
    vec3 skyHigh;
    vec3 skyGround;
    float scattered[8];
};

float phase(float g, float toSun) {
    return OVER_FOUR_PI * (1.0 - g * g) / max(pow(1.0 + g * g - 2.0 * g * toSun, 1.5), 1e-7);
}

CloudLight cloudLight(float eyeHeight, float toSun) {
    float up = field.toSun.y;
    vec3 heights = vec3(field.heights.r, field.heights.g, max(eyeHeight, 0.0)) * 0.001;
    vec3 sun = SUNLIGHT * SUN_SEEN;
    CloudLight light;
    light.sunLow = sun * leftOfSun(heights.x, up);
    light.sunHigh = sun * leftOfSun(heights.y, up);
    light.sunGround = sun * leftOfSun(heights.z, up);
    light.skyLow = skyLightOn(heights.x, up) * TWO_PI;
    light.skyHigh = skyLightOn(heights.y, up) * TWO_PI;
    light.skyGround = skyLightOn(heights.z, up) * TWO_PI;
    float less = 1.0;
    for (int i = 0; i < OCTAVES; i++) {
        light.scattered[i] = 0.5 * (phase(0.7 * less, toSun) + phase(-0.2 * less, toSun));
        less *= 0.5;
    }
    return light;
}

/// Light scattered over and over, each time half as much, half as strongly stopped and half as much ahead
float scatteredOften(float thick, CloudLight light) {
    float less = 1.0 / 128.0;
    float left = exp(-thick * less);
    float sum = 0.0;
    for (int i = OCTAVES - 1; i >= 0; i--) {
        sum += less * left * light.scattered[i];
        left *= left;
        less *= 2.0;
    }
    return sum;
}

struct CloudsSeen {
    vec3 light;
    float cover;
    float front; // How far they are (m), or a negative number for none
};

/// Between two distances from the eye
CloudsSeen cloudsBetween(vec3 eye, vec3 way, float near, float far, CloudLight light, float jitter, float turn) {
    vec3 sunward = vec3(field.toSun.x, field.toSun.y, field.toSun.z);
    CloudsSeen seen;
    seen.light = vec3(0.0);
    float left = 1.0;
    float sum = 0.0;
    float weight = 0.0;
    float stride = care.shortest + (LONGER - 1.0) * near;
    float gone = stride * jitter * 2.0;
    int steps = int(care.steps);
    for (int i = 0; i < steps; i++) {
        if (gone > far - near || left <= care.leastLeft)
            break;
        vec3 at = eye + way * (near + gone);
        float height = heightOf(at);
        vec3 up = upAt(at, height);
        float blur = log2(1.0 + gone * 1e-5);
        Cells cells = cellsOver(up, height, blur, false);
        if (!cells.any) {
            stride *= LONGER;
            gone += mix(stride, LONGEST_STEP, min(blur, 1.0));
            continue;
        }
        Cloud cloud = cloudIn(cells, at, height, blur, jitter);
        if (cloud.density > LEAST) {
            Along along = cloudAlong(at, sunward, care.toSun, blur, jitter);
            if (height < field.heights.a)
                along.thick += cloudToSun(at, height, along.far, WIDEST * (1.0 - share(dot(sunward, up), 0.0, 0.1)),
                                          SUN_MAP_SAMPLES, jitter, turn);
            float high = share(height, field.heights.r, field.heights.g);
            vec3 lit = mix(light.sunLow, light.sunHigh, high) * scatteredOften(along.thick, light);
            if (care.toGround > 0.5 && height < field.heights.a && blur < 0.5) {
                float under = cloudAlong(at, up * -1.0, care.toGround, blur, jitter).thick;
                lit += (light.skyGround + light.sunGround * (1.0 - field.pattern.w)) *
                       (ALBEDO * ONE_OVER_PI * OVER_FOUR_PI * exp(-under));
            }
            lit += mix(light.skyLow, light.skyHigh, high) * (OVER_FOUR_PI * cloud.up);
            // Edges are darker where the light hasn't been scattered often yet
            lit = lit * (1.0 - 0.8 * exp(-cloud.density * 150.0));
            float through = exp(-cloud.density * stride);
            seen.light += lit * (left * (1.0 - through));
            left *= through;
            sum += gone * left;
            weight += left;
        }
        stride *= LONGER;
        gone += stride;
    }
    seen.front = weight > 0.0 ? near + sum / weight : -1.0;
    seen.cover = share(1.0 - left, 0.0, 1.0 - care.leastLeft);
    return seen;
}

/// All that the clouds and the haze among them put before what is behind
/// @param wall how far away something solid is (m), 0 for nothing
CloudsSeen cloudsBefore(vec3 eye, vec3 way, float wall, float jitter, float turn) {
    float height = heightOf(eye);
    float over = max(height, 0.0);
    float along = dot(upAt(eye, height), way);
    float toSun = dot(way, vec3(field.toSun.x, field.toSun.y, field.toSun.z));
    CloudLight light = cloudLight(over, toSun);
    float lowest = field.heights.r;
    float highest = field.heights.g;
    float toGround = into(eye, over, way, 0.0);
    bool ground = toGround >= 0.0;
    float most = wall > 0.0 ? wall : 1e9;

    CloudsSeen seen;
    seen.light = vec3(0.0);
    seen.cover = 0.0;
    seen.front = -1.0;
    float near = 0.12;
    float far;
    if (height < lowest) {
        near = ground ? 0.0 : outOf(eye, height, way, lowest);
        far = ground ? -1.0 : min(outOf(eye, height, way, highest), care.farthest);
    } else if (height < highest) {
        far = ground ? into(eye, height, way, lowest) : outOf(eye, height, way, highest);
    } else {
        near = into(eye, height, way, highest);
        far = ground ? into(eye, height, way, lowest) : outOf(eye, height, way, highest);
    }
    far = min(far, most);
    float hazeTo = min(ground ? toGround : max(outOf(eye, height, way, highest), 0.0), most);
    if (near >= 0.0 && far >= near) {
        seen = cloudsBetween(eye, way, near, far, light, jitter, turn);
        if (seen.front >= 0.0) {
            hazeTo = mix(hazeTo, min(seen.front, hazeTo), seen.cover);
            Ray ray = Ray(over * 0.001, along, field.toSun.y, toSun, ground);
            Air air = airBetween(ray, seen.front * 0.001);
            seen.light = seen.light * air.left + air.light * seen.cover;
        }
    }

    float density = share(field.pattern.w, 0.2, 0.4) * HAZE_DENSITY * exp(-over * HAZE_THINS);
    // Thinner upwards, but along the horizon the globe falls away under it
    float level = share(1.0 - along * along, 0.9, 1.0);
    float rises = max((1.0 - level) * along, 1e-5) * HAZE_THINS;
    float haze = 1.0 - exp(-(1.0 - exp(-hazeTo * rises)) * density / rises);
    vec3 hazy = (light.sunGround * light.scattered[0] + light.skyGround * OVER_FOUR_PI) * (haze * HAZE_SCATTERS);
    seen.light = mix(seen.light, hazy, haze);
    seen.cover = seen.cover * (1.0 - haze) + haze;
    return seen;
}
