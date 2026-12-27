// The web version's night-sky.ts: a real night sky is never black

const vec3 NIGHT_HORIZON = vec3(0.028, 0.038, 0.064);
const vec3 NIGHT_ZENITH = vec3(0.007, 0.01, 0.024);

vec3 nightGlow(vec3 direction) {
    return mix(NIGHT_HORIZON, NIGHT_ZENITH, smoothstep(-0.04, 0.55, direction.y));
}
