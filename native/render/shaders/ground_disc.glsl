// The plain ground in the picture that surfaces reflect, as the web version's: a disc this wide and this far below
const float GROUND_RADIUS = 900.0;
const float GROUND_BELOW = 1.5;

bool onGroundDisc(vec3 direction) {
    return length(direction.xz) * GROUND_BELOW < -direction.y * GROUND_RADIUS;
}
