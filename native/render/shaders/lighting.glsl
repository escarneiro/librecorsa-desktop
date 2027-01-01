// Three.js's MeshPhysicalMaterial (MIT, three.js authors), as far as every surface has it. Needs PI and `surroundings`,
// Environment::surroundings.

/// Smoother than this, the sun's highlight would be too small to see
const float SMOOTHEST = 0.045;

float square(float x) {
    return x * x;
}

/// How much is reflected: f0 seen squarely, f90 at a glancing angle
vec3 fresnel(vec3 f0, float f90, float cosine) {
    float glancing = exp2((-5.55473 * cosine - 6.98316) * cosine);
    return f0 * (1.0 - glancing) + f90 * glancing;
}

/// The sun's highlight
vec3 highlight(vec3 n, vec3 toEye, vec3 toSun, vec3 f0, float f90, float roughness) {
    float alpha2 = square(square(max(roughness, SMOOTHEST)));
    vec3 halfway = normalize(toSun + toEye);
    float nl = clamp(dot(n, toSun), 0.0, 1.0);
    float nv = clamp(dot(n, toEye), 0.0, 1.0);
    float nh = clamp(dot(n, halfway), 0.0, 1.0);
    float vh = clamp(dot(toEye, halfway), 0.0, 1.0);
    float visible = 0.5 / max(nl * sqrt(alpha2 + (1.0 - alpha2) * square(nv)) +
                                  nv * sqrt(alpha2 + (1.0 - alpha2) * square(nl)),
                              1e-6);
    float spread = alpha2 / (PI * square(square(nh) * (alpha2 - 1.0) + 1.0));
    return fresnel(f0, f90, vh) * visible * spread;
}

/// What a surface reflects of its surroundings, before it takes its share
vec3 reflected(vec3 n, vec3 toEye, float roughness) {
    vec3 direction = normalize(mix(reflect(-toEye, n), n, square(square(roughness))));
    float last = float(textureQueryLevels(surroundings) - 1);
    return textureLod(surroundings, direction, last * roughness * (2.0 - roughness)).rgb;
}

/// The same in a door mirror's glass: squeezed towards the horizon behind the car and above it, or from above the glass
/// would show the dark ground alone (the web's MIRROR_GLASS_PATCH)
vec3 liftedReflection(vec3 n, vec3 toEye, float roughness) {
    vec3 direction = reflect(-toEye, n);
    direction = normalize(vec3(direction.x, direction.y * 0.2 + 0.12, direction.z));
    float last = float(textureQueryLevels(surroundings) - 1);
    return textureLod(surroundings, direction, last * roughness * (2.0 - roughness)).rgb;
}

struct Scattered {
    vec3 once;
    vec3 more; // Light that met the surface several times
};

Scattered scatter(vec2 table, vec3 f0, float f90) {
    Scattered s;
    s.once = f0 * table.x + f90 * table.y;
    float lost = 1.0 - table.x - table.y;
    vec3 average = f0 + (1.0 - f0) * 0.047619;
    s.more = s.once * average / (1.0 - lost * average) * lost;
    return s;
}
