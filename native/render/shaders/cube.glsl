// Where a pixel of a cube map looks. Faces are in Vulkan's order: +x, -x, +y, -y, +z, -z.
vec3 cubeDirection(ivec3 pixel, int size) {
    vec2 p = (vec2(pixel.xy) + 0.5) / float(size) * 2.0 - 1.0;
    switch (pixel.z) {
    case 0:
        return normalize(vec3(1.0, -p.y, -p.x));
    case 1:
        return normalize(vec3(-1.0, -p.y, p.x));
    case 2:
        return normalize(vec3(p.x, 1.0, p.y));
    case 3:
        return normalize(vec3(p.x, -1.0, -p.y));
    case 4:
        return normalize(vec3(p.x, -p.y, 1.0));
    default:
        return normalize(vec3(-p.x, -p.y, -1.0));
    }
}
