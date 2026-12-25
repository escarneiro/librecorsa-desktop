// The light that the air scatters: Eric Bruneton's "Precomputed Atmospheric Scattering", as the web version's physical
// sky has it (@takram/three-atmosphere, MIT, Shota Matsuda), looked up in atmosphere.bin. Included by
// atmosphere_tables.glsl, and read as C++ by tests/atmosphere_test.cpp.
//
// Heights and distances are in kilometres. The ground is a ball, and what stands on it here is near enough to its top for
// +y to be up everywhere.
//
// Copyright (c) 2017 Eric Bruneton
// Copyright (c) 2008 INRIA
// All rights reserved.
//
// Redistribution and use in source and binary forms, with or without
// modification, are permitted provided that the following conditions
// are met:
// 1. Redistributions of source code must retain the above copyright
//    notice, this list of conditions and the following disclaimer.
// 2. Redistributions in binary form must reproduce the above copyright
//    notice, this list of conditions and the following disclaimer in the
//    documentation and/or other materials provided with the distribution.
// 3. Neither the name of the copyright holders nor the names of its
//    contributors may be used to endorse or promote products derived from
//    this software without specific prior written permission.
//
// THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS "AS IS"
// AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
// IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
// ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE
// LIABLE FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR
// CONSEQUENTIAL DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF
// SUBSTITUTE GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
// INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN
// CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE)
// ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF
// THE POSSIBILITY OF SUCH DAMAGE.

const float GROUND = 6360.0;
const float TOP = 6420.0;
/// From the ground to the top of the air, looking level
const float LEVEL = 875.6711711595855;
const vec3 SUNLIGHT = vec3(1.474, 1.8504, 1.91198);
const float SUN_RADIUS = 0.004675; // Radians
/// To the brightness that an eye sees in each colour
const vec3 SUN_SEEN = vec3(1.2974946163191667, 0.9238892587295342, 0.877936935279534);
const vec3 SKY_SEEN = vec3(1.5184762243168863, 0.941739297541823, 0.8625578365364781);
/// How much more haze scatters than molecules do, where the table only has the red of it
const vec3 HAZE_FOR_AIR = vec3(1.0, 0.4279392240743472, 0.17528700906344412);
const float HAZE_G = 0.8;
const float ONE_OVER_PI = 0.3183098861837907;

// The scattering's table: by the angle to the sun (x, in steps), the sun's height (x, within them), how steeply the
// ray goes (y, half of it for those that meet the ground) and the height (z, of which atmosphere.bin has the lowest)
const float HEIGHTS = 32.0;
const float HEIGHTS_KEPT = 13.0;
const float SLOPES = 64.0;
const float SUN_HEIGHTS = 32.0;
const float SUN_ANGLES = 8.0;

/// A place in the air and a way to look from it
struct Ray {
    float height;
    float up; // The sine of its angle over the horizon
    float sunUp;
    float toSun; // The cosine of its angle to the sun
    bool meetsGround;
};

float middleOf(float share, float texels) {
    return 0.5 / texels + share * (1.0 - 1.0 / texels);
}

/// How far a level ray from a height goes to where it touches the ground
float levelFrom(float height) {
    return sqrt(max(height * (2.0 * GROUND + height), 0.0));
}

float distanceToTop(float height, float up) {
    float level = levelFrom(height);
    float along = (GROUND + height) * up;
    return max(-along + sqrt(max(along * along + LEVEL * LEVEL - level * level, 0.0)), 0.0);
}

bool meetsGround(float height, float up) {
    float along = (GROUND + height) * up;
    float level = levelFrom(height);
    return up < 0.0 && along * along >= level * level;
}

float distanceToGround(float height, float up) {
    float along = (GROUND + height) * up;
    float level = levelFrom(height);
    return max(-along - sqrt(max(along * along - level * level, 0.0)), 0.0);
}

/// The share of light that comes through all the air from a height on
vec3 leftFromTop(float height, float up) {
    float level = levelFrom(height);
    float least = TOP - GROUND - height;
    float share = (distanceToTop(height, up) - least) / (level + LEVEL - least);
    return transmittanceAt(vec2(middleOf(share, 256.0), middleOf(level / LEVEL, 64.0)));
}

/// The height that a ray reaches after a distance
float heightAfter(Ray ray, float far) {
    float level = levelFrom(ray.height);
    float over = max(level * level + far * (far + 2.0 * (GROUND + ray.height) * ray.up), 0.0);
    return min(over / (sqrt(GROUND * GROUND + over) + GROUND), TOP - GROUND);
}

/// The same ray from further on
Ray after(Ray ray, float far) {
    Ray there = ray;
    there.height = heightAfter(ray, far);
    float from = GROUND + ray.height;
    float to = GROUND + there.height;
    there.up = clamp((from * ray.up + far) / to, -1.0, 1.0);
    there.sunUp = (from * ray.sunUp + far * ray.toSun) / to;
    return there;
}

/// The share of light that comes through the air of a ray as far as a distance
vec3 leftAfter(Ray ray, Ray there) {
    if (ray.meetsGround)
        return min(leftFromTop(there.height, -there.up) / leftFromTop(ray.height, -ray.up), vec3(1.0));
    return min(leftFromTop(ray.height, ray.up) / leftFromTop(there.height, there.up), vec3(1.0));
}

/// The share of the sun's light that reaches a height; it sets over the width of its disc
vec3 leftOfSun(float height, float sunUp) {
    float horizon = GROUND / (GROUND + height);
    float dip = -sqrt(max(1.0 - horizon * horizon, 0.0));
    float width = horizon * SUN_RADIUS;
    return leftFromTop(height, sunUp) * smoothstep(-width, width, sunUp - dip);
}

/// What the air along a ray scatters towards its start: rgb of its molecules, a the red of its haze
vec4 scatteredAlong(Ray ray) {
    float level = levelFrom(ray.height);
    float slope;
    if (ray.meetsGround) {
        float longer = level - ray.height;
        float share = longer <= 0.0 ? 0.0 : (distanceToGround(ray.height, ray.up) - ray.height) / longer;
        slope = 0.5 - 0.5 * middleOf(share, SLOPES);
    } else {
        float least = TOP - GROUND - ray.height;
        slope = 0.5 + 0.5 * middleOf((distanceToTop(ray.height, ray.up) - least) / (level + LEVEL - least), SLOPES);
    }
    const float least = TOP - GROUND;
    // At the lowest sun that the table has, 30 degrees under the horizon
    const float lowest = 7.868812160331445;
    float a = (distanceToTop(0.0, ray.sunUp) - least) / (LEVEL - least);
    float sun = middleOf(max(1.0 - a / lowest, 0.0) / (1.0 + a), SUN_HEIGHTS);
    float height = (0.5 + level / LEVEL * (HEIGHTS - 1.0)) / HEIGHTS_KEPT;
    float angle = (ray.toSun + 1.0) * 0.5 * (SUN_ANGLES - 1.0);
    float whole = floor(angle);
    return mix(scatteringAt(vec3((whole + sun) / SUN_ANGLES, slope, height)),
               scatteringAt(vec3((whole + 1.0 + sun) / SUN_ANGLES, slope, height)), angle - whole);
}

/// All of the light in it, by the angle to the sun
vec3 scatteredLight(vec4 scattered, float haze, float toSun) {
    vec3 air = scattered.rgb;
    vec3 ofHaze = air.r < 1e-5 ? vec3(0.0) : air * (scattered.a / air.r * haze) * HAZE_FOR_AIR;
    float both = 1.0 + toSun * toSun;
    float forAir = 3.0 / 16.0 * ONE_OVER_PI * both;
    float forHaze = 3.0 / 8.0 * ONE_OVER_PI * (1.0 - HAZE_G * HAZE_G) / (2.0 + HAZE_G * HAZE_G) * both /
                    pow(1.0 + HAZE_G * HAZE_G - 2.0 * HAZE_G * toSun, 1.5);
    return (air * forAir + ofHaze * forHaze) * SKY_SEEN;
}

/// What the air between two places adds to the light of the farther one, and the share of that which it leaves
struct Air {
    vec3 light;
    vec3 left;
};
Air airBetween(Ray ray, float far) {
    // Just over the horizon the table is too coarse
    if (!ray.meetsGround) {
        float horizon = GROUND / (GROUND + ray.height);
        ray.up = max(ray.up, -sqrt(max(1.0 - horizon * horizon, 0.0)) + 0.004);
    }
    Ray there = after(ray, far);
    Air air;
    air.left = leftAfter(ray, there);
    vec4 here = scatteredAlong(ray);
    vec4 beyond = scatteredAlong(there);
    vec4 between = vec4(here.rgb - air.left * beyond.rgb, here.a - air.left.r * beyond.a);
    air.light = scatteredLight(between, smoothstep(0.0, 0.01, ray.sunUp), ray.toSun);
    return air;
}

/// Of the whole sky on a level place
vec3 skyLightOn(float height, float sunUp) {
    return irradianceAt(vec2(middleOf(sunUp * 0.5 + 0.5, 64.0), middleOf(height / (TOP - GROUND), 16.0))) * SKY_SEEN;
}

/// The sky, or the ground far below it, without the sun itself
/// @param ground the share of light that it gives back
vec3 airLight(float height, vec3 direction, vec3 toSun, vec3 ground) {
    Ray ray = Ray(height, direction.y, toSun.y, dot(direction, toSun), meetsGround(height, direction.y));
    if (!ray.meetsGround)
        return scatteredLight(scatteredAlong(ray), 1.0, ray.toSun);
    float far = distanceToGround(height, direction.y);
    vec3 normal = normalize(vec3(direction.x * far, GROUND + height + direction.y * far, direction.z * far));
    vec3 sun = SUNLIGHT * SUN_SEEN * leftOfSun(height, toSun.y) * max(dot(normal, toSun), 0.0);
    vec3 sky = skyLightOn(height, toSun.y) * ((1.0 + normal.y) * 0.5);
    Air air = airBetween(ray, far);
    return ground * (sun + sky) * ONE_OVER_PI * air.left + air.light;
}
