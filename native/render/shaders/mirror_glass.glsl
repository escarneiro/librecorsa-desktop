// What mirror_glass.vert and mirror_glass.frag share with mirror_glass.cpp. Places are in the car's model.
layout(push_constant) uniform Glass {
    mat4 toPicture;
    // The driver's, and how far away a mirror shows things exactly where they are
    vec4 eye;
    // Of the picture of what is behind, and what it shows a metre away: left, bottom, right, top
    vec4 camera;
    vec4 window;
};
