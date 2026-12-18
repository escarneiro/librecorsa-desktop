constexpr const char* kOddSurfaces = R"({"road":{"friction":"0.5","wetFriction":0.9,"validTrack":0,"extra":3,"bumpRise":0.5},"kerb":{"bumpHeightM":0.016,"bumpLengthM":1,"bumpRise":0.8125,"validTrack":false},"sausage":null,"runoff":5,"pitlane":{"validTrack":true,"maxRiseM":0.25,"vibration":null},"grass":[1,2],"gravel":{"rollingResistance":0.75,"friction":0.25,"vibration":0.35,"bumpHeightM":0.011,"bumpLengthM":1.7,"bumpRise":0.6},"constructor":{"friction":0.1},"snow":{"friction":0.2}})";
// Made by tools/ground-reference.ts with Node 26.12.0, V8 14.6.202.34-node.39: don't edit
constexpr int kReferenceCount = 100000;
constexpr Reference kReferences[] = {
    {"usualSurfaces", 0xd2c77481u, 0x31f66242u},
    {"oddSurfaces", 0xbf7718beu, 0x3edec5ebu},
    {"testPadSurfaces", 0xc48209e5u, 0xcf0d181cu},
    {"ploughDrag", 0xe63a1252u, 0x1cfed136u},
    {"kerbHeight", 0x0aee4e15u, 0xa564b2fdu},
    {"bumpAt", 0x840e3598u, 0x687769bcu},
    {"meshGround", 0x3c46c586u, 0xbc269286u},
    {"meshGroundEach", 0x3f00416du, 0x55a5878fu},
    {"groundWithoutKerbs", 0x64abc059u, 0x707d4c59u},
    {"testPadGround", 0x2ebcb13fu, 0x51b00d2au},
    {"hillyGround", 0x91a4a981u, 0x72106f82u},
    {"wallFaces", 0x2066f2d9u, 0x177f1f70u},
    {"nearWalls", 0x8f5e4551u, 0x06501458u},
    {"convexHull", 0xc7ba734fu, 0x9b817c6bu},
    {"outlineEdges", 0x9d395a2au, 0xce6b9c95u},
    {"cornerContact", 0xabf3c3f9u, 0x94d9d4abu},
    {"endInOutline", 0x09cb1fc5u, 0xacfaa192u},
    {"firstCrossing", 0xb58a41f8u, 0x2119f816u},
};
