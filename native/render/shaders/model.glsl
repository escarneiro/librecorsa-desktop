// What model.vert and model.frag share with model_view.cpp

layout(set = 0, binding = 0) uniform Frame {
    mat4 viewProjection;
};

struct Material {
    vec4 baseColour;
    float alphaCutoff; // Less alpha than this is a hole; negative for materials without any
    float blend;       // 1 if alpha shows what is behind, 0 if it means nothing
};
layout(set = 0, binding = 1, std430) readonly buffer Materials {
    Material materials[];
};

layout(push_constant) uniform Part {
    mat4 world;
    uint material;
};
