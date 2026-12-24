#version 460

// Taken away from the whole picture of the road's marks
layout(push_constant) uniform Constants {
    vec4 fades;
};
layout(location = 0) out vec4 outFades;

void main() {
    outFades = fades;
}
