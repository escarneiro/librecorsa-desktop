#version 460

// What cars leave on the road, laid into the picture of its squares (road_marks.hpp)
layout(location = 0) in vec2 place; // 0 to 1 across the picture and down
layout(location = 1) in vec4 adds;
layout(location = 0) out vec4 outAdds;

void main() {
    outAdds = adds;
    gl_Position = vec4(place * 2.0 - 1.0, 0.0, 1.0);
}
