// The skinned gymnast (figure/out/gymnast.glb). Its 24 bones are driven every
// frame from the physics segment frames (tumble_figure::skinMatrices), so no
// animation clips are used.
#pragma once
#include <string>
#include <vector>
#include "gfx.hpp"

struct FigurePart {
    std::string name;          // body, singlet, shorts, hair, eyes
    GLuint vao = 0, vbo[11] = {}, ebo = 0;   // pos, nrm, col, joints, weights, uv, tangent,
                                           // hand morphs: dFlat(+side), dFist, nFlat, nFist
    GLsizei count = 0;
    gfx::V3 base{1, 1, 1};     // linear base colour
    float roughness = 0.6f;
    bool vertexColor = false;
    bool doubleSided = false;
    // glTF textures (0 = absent: the factors above are used instead)
    GLuint texBase = 0;        // sRGB colour; body alpha = subsurface/thinness mask
    GLuint texNormal = 0;      // tangent-space, OpenGL green-up
    GLuint texORM = 0;         // R = AO, G = roughness, B = metallic
    float normalScale = 1.f, aoStrength = 1.f;
    float alphaCutoff = -1.f;  // >= 0: alphaMode MASK
    bool hasTangents = false;
    bool hasHandMorphs = false;   // hand_flat_l/r, hand_fist_l/r targets (figure v6+)
};

struct FigureMesh {
    std::vector<FigurePart> parts;
    gfx::V3 lo, hi;            // bind-pose bounds
    bool load(const std::string& glbPath, std::string* err);
};
