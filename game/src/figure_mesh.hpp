// The skinned gymnast (figure/out/gymnast.glb). Its 24 bones are driven every
// frame from the physics segment frames (tumble_figure::skinMatrices), so no
// animation clips are used.
#pragma once
#include <string>
#include <vector>
#include "gfx.hpp"

// The body skin as loaded, kept in memory: clothes are cut from it (wardrobe.cpp).
struct SkinSurface {
    std::vector<float> pos, nrm, joints, weights, uv, tangent;   // 3, 3, 4, 4, 2, 4 per vertex, physics frame
    std::vector<unsigned> faces;                                 // all of them, also those under the glb's own kit
};

struct FigurePart {
    std::string name;          // body, singlet, shorts, hair, eyes
    GLuint vao = 0, vbo[11] = {}, ebo = 0;   // pos, nrm, col, joints, weights, uv, tangent,
                                           // hand morphs: dFlat(+side), dFist, nFlat, nFist
    GLsizei count = 0;
    gfx::V3 base{1, 1, 1};     // linear base colour
    float roughness = 0.6f;
    bool vertexColor = false;
    bool doubleSided = false;
    bool hidden = false;       // not worn now (wardrobe.cpp)
    // glTF textures (0 = absent: the factors above are used instead)
    GLuint texBase = 0;        // sRGB colour; body alpha = subsurface/thinness mask
    GLuint texNormal = 0;      // tangent-space, OpenGL green-up
    GLuint texORM = 0;         // R = AO, G = roughness, B = metallic
    GLuint texMask = 0;        // heads from make_heads.py: r hair, g eyes and mouth, b how far light passes
    GLuint owned[4] = {0, 0, 0, 0};   // the pictures load() made (the ones above may be changed)
    float normalScale = 1.f, aoStrength = 1.f;
    float alphaCutoff = -1.f;  // >= 0: alphaMode MASK
    bool hasTangents = false;
    bool hasHandMorphs = false;   // hand_flat_l/r, hand_fist_l/r targets (figure v6+)
};

struct FigureMesh {
    std::vector<FigurePart> parts;
    gfx::V3 lo, hi;            // bind-pose bounds
    std::string notes;         // "extras" of the file, JSON
    SkinSurface skin;          // of the part "body"
    bool load(const std::string& glbPath, std::string* err);
    void unload();             // frees what load() put on the graphics card
};
