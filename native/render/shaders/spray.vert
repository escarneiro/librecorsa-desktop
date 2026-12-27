#version 460

// A puff of the water that tyres throw up, facing the camera, from src/lib/render/tyre-spray.ts
layout(set = 0, binding = 0) uniform Spray { // SprayFrame
    mat4 toPicture;
    vec4 right;
    vec4 up;
    vec4 eye;
    vec4 around;
    vec4 toSun;
    vec4 sun;
    vec4 glow;
    vec4 haze;
    vec4 beamAt[4];
    vec4 beamAim[4];
};
layout(location = 0) in vec4 atSize;
/// Its alpha, turn, the road's height under it, and how much of the car's rear lamps
layout(location = 1) in vec4 puff;
layout(location = 0) out vec2 outAt;
layout(location = 1) out vec4 outColour;
/// How high over the road, in parts of the height where it is whole
layout(location = 2) out float outHeight;
layout(location = 3) out vec2 outDrift;

const vec3 MIST = vec3(0.86, 0.89, 0.92);

/// A headlight's light on it: drops send it on mostly forwards, so it glows looking into the lamps, and little along
/// one's own beam
vec3 beamLight(vec3 at, vec3 looking, vec4 from, vec4 aim) {
    if (from.w <= 0.0)
        return vec3(0.0);
    vec3 way = at - from.xyz;
    float far = length(way);
    if (far > from.w || far < 0.05)
        return vec3(0.0);
    float cone = smoothstep(0.8, 0.95, dot(way / far, aim.xyz));
    float left = 1.0 - far / from.w;
    float onwards = 0.3 + 1.7 * pow(max(-dot(looking, aim.xyz), 0.0), 4.0);
    return vec3(1.0, 0.96, 0.88) * (aim.w * cone * left * left * onwards);
}

void main() {
    outAt = vec2(gl_VertexIndex & 1, gl_VertexIndex >> 1) - 0.5;
    float c = cos(puff.y);
    float s = sin(puff.y);
    vec2 beside = mat2(c, s, -s, c) * outAt * atSize.w;
    vec3 at = atSize.xyz + right.xyz * beside.x + up.xyz * beside.y;
    gl_Position = toPicture * vec4(at, 1.0);
    outHeight = (at.y - puff.z) / (0.2 + 0.3 * atSize.w);
    outDrift = vec2(s, c) * 0.37;

    vec3 way = atSize.xyz - eye.xyz;
    float far = length(way);
    vec3 looking = way / max(far, 1e-4);
    vec3 light = around.rgb + sun.rgb * (0.2 + 1.6 * pow(max(dot(looking, toSun.xyz), 0.0), 5.0));
    vec3 beams = vec3(0.0);
    for (int i = 0; i < 4; i++)
        beams += beamLight(atSize.xyz, looking, beamAt[i], beamAim[i]);
    vec3 colour = (light + beams * right.w) * MIST + glow.rgb * puff.w;
    // w is how far into the picture its middle is
    float into = (toPicture * vec4(atSize.xyz, 1.0)).w;
    float hazy = into * haze.a;
    // Never one that fills the lens
    outColour = vec4(mix(haze.rgb, colour, exp(-hazy * hazy)), puff.x * smoothstep(0.4, 1.8, into));
}
