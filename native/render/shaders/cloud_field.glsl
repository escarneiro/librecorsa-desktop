// What clouds.glsl looks up, as in cloud_field.hpp. Read as C++ too, by tests/cloud_march_test.cpp.

/// Between two heights (m); one from 0 to 0 isn't there
struct CloudLayer {
    float from;
    float to;
    float density;
    float shape; // How much the shapes and their detail take away
    float detail;
    float power; // Of the pattern: how much of the sky it covers
    float bias; // How high in the layer it is widest
    float soft; // How soft its edges are
};

struct CloudField {
    CloudLayer layers[4];
    // From the world's directions to the globe's, row by row; w: where the shapes start
    vec4 globeX;
    vec4 globeY;
    vec4 globeZ;
    vec4 detail; // Where their detail starts; w: how far the shapes have been carried down (m)
    vec4 pattern; // x: repeats, yz: where it starts, w: how much of it is clouds
    vec4 heights; // The lowest and the highest cloud (m), and those of the layers that throw shadows
    vec4 throwing; // 1 for each of those
    vec4 toSun;
};

/// How finely the clouds are looked through
struct CloudCare {
    float steps;
    float shortest; // The first step (m)
    float farthest; // (m)
    float leastLeft; // With less light than this left, the rest isn't looked at
    float toSun; // Steps from each place towards the sun, and to the ground
    float toGround;
    float detailed; // 1 with the fine detail of their shapes
    float unused;
};

/// One of the maps from the sun: its middle and half its width (m), and what part of the view it is for
struct CloudMap {
    vec4 place;
    vec4 span;
};
struct CloudMaps {
    // The maps' own directions; w of `right`: how many there are, 0 for none
    vec4 right;
    vec4 up;
    vec4 eye; // w: nearest (m)
    vec4 ahead; // w: farthest (m)
    CloudMap maps[3];
};
