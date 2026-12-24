// The light of a car's headlamps: the web's headlight-profile.ts, and Three.js's spot light

struct Headlamp {
    // Its place, and how far it reaches (m); 0 for none
    vec4 at;
    // Where it is aimed, and the cosine of the angle where its light ends
    vec4 aim;
    // Its light at 1 m, and the cosine of the angle where its soft edge begins
    vec4 light;
};

/// How bright a dipped beam is this far to the right of its middle and over it, against its brightest place: tangents, in
/// degrees. It ends at a line a little over its middle that rises towards the kerb, and fades towards the car.
float lowBeam(float across, float up) {
    float under = 0.5 + clamp((across - 1.0) * 0.27, 0.0, 1.2) - up;
    float edge = smoothstep(-0.35, 0.55, under);
    float fades = 1.0 / (1.0 + pow(max(under - 0.8, 0.0) / 3.0, 2.6));
    float bright = (across - 1.5) / 9.0;
    float wide = across / (22.0 + 1.2 * max(under, 0.0));
    // A little gets over the line
    float stray = 0.03 * exp(-(up * up) / 144.0) * exp(-(across * across) / 900.0);
    return edge * fades * (0.6 * exp(-bright * bright) + 0.4 * exp(-wide * wide)) + stray * (1.0 - edge);
}

/// What is left of a lamp's light after this way (m)
float reaches(float way, float range) {
    float window = way / range;
    window *= window;
    window = clamp(1.0 - window * window, 0.0, 1.0);
    return window * window / max(pow(way, 0.8), 0.01);
}

/// The share of a lamp's light that a place gets, `toLamp` from it. The beam's up is the world's.
float headlampShare(Headlamp lamp, vec3 toLamp, float way) {
    vec3 aim = lamp.aim.xyz;
    vec3 ray = toLamp * (-1.0 / way);
    float ahead = dot(ray, aim);
    float cone = smoothstep(lamp.aim.w, lamp.light.w, ahead);
    if (cone <= 0.0)
        return 0.0;
    vec3 toRight = normalize(cross(aim, vec3(0.0, 1.0, 0.0)));
    float along = 57.29578 / max(ahead, 1e-3);
    return cone * reaches(way, lamp.at.w) * lowBeam(dot(ray, toRight) * along, dot(ray, cross(toRight, aim)) * along);
}
