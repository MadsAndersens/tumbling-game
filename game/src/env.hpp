// What the hall, the track and the people share with the renderer.
// Hall frame: x = 0 where the track meets the landing mat, the run-up comes
// from -x (it starts at kHallStart), y = left of the athlete, z = 0 on top of
// the track, the hall floor at kFloorZ. The renderer places it in the world.
#pragma once
#include <functional>
#include <vector>
#include "gfx.hpp"

enum Material { MatPlain = 0, MatTrack = 1, MatLanding = 2, MatFloor = 3, MatWall = 4, MatEmissive = 5, MatSafety = 6, MatSkirt = 7, MatLED = 8, MatCrowd = 9, MatCurtain = 10, MatTex = 11,
                MatFreeTrack = 12, MatSplash = 13, MatBed = 14 };

constexpr float kFloorZ = -0.3f;      // hall floor under the 0.3 m track platform
constexpr float kHallStart = -40.f;   // start of the run-up strip
constexpr float kHallMatEnd = 6.f;    // far end of the landing mat
constexpr float kLongestBack = 41.f;  // how far back from x = 0 a freestyle setup may start: people stand behind

struct EnvPiece {
    gfx::Mesh mesh;
    int material = MatPlain;
    float roughness = 0.8f;
    GLuint tex = 0;             // MatTex: base colour (sRGB texture), no cut-outs: discard is expensive on Apple GPUs
    float emissive = 0.f;       // MatTex: how much of the texture glows (screens, lit print)
    bool twoSided = true;
    bool castShadow = true;     // drawn into the hall's shadow map
    bool gives = false;         // sides of the air track: they go down with its top, by uv.y
    // Equipment of a setup (equipment.cpp): which piece it belongs to, and for the surface he
    // stands on (bends) where it gives, how far round him and how near its edge it is held.
    int piece = -1;
    int lane = -1;              // walking about: which of the setups there it is part of
    bool bends = false, foam = false;   // both: the soft mat; foam alone: its sides, that go down with it by uv.y
    float x0 = 0, x1 = 0, half = 0, spread = 0, rim = 0;
    float length = 0;           // of a track, for the marks near its end (0: the layout's)
};

// Everything a separate drawer (the crowd) needs for one frame.
struct FrameCtx {
    gfx::M4 vp;                 // world to clip
    gfx::V3 eye;
    gfx::V3 hallOff;            // world = hall frame + hallOff
    double time = 0;            // seconds, runs on while the game is open
    float cheer = 0;            // 0 calm .. 1 everybody up (after a landing)
    int quality = 1;            // 0 low, 1 medium, 2 high
    std::function<void(GLuint)> setLighting;   // sets every kCommon uniform on a program (after glUseProgram)
};

gfx::V3 srgb(float r, float g, float b);   // sRGB 0..1 to linear
void setM4(GLuint p, const char* n, const gfx::M4& m);
void setV3(GLuint p, const char* n, const gfx::V3& v);
void setF(GLuint p, const char* n, float v);
void setI(GLuint p, const char* n, int v);
