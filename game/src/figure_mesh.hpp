// The skinned gymnast (figure/out/gymnast.glb). Its 24 bones are driven every
// frame from the physics segment frames (tumble_figure::skinMatrices), so no
// animation clips are used.
#pragma once
#include <string>
#include <vector>
#include "gfx.hpp"

struct FigurePart {
    std::string name;          // body, singlet, shorts, hair, eyes
    GLuint vao = 0, vbo[5] = {}, ebo = 0;
    GLsizei count = 0;
    gfx::V3 base{1, 1, 1};     // linear base colour
    float roughness = 0.6f;
    bool vertexColor = false;
    bool doubleSided = false;
};

struct FigureMesh {
    std::vector<FigurePart> parts;
    gfx::V3 lo, hi;            // bind-pose bounds
    bool load(const std::string& glbPath, std::string* err);
};
