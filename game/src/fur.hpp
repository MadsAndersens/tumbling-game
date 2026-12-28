// Short hair with depth: the scalp drawn again in thin layers, each a little further
// out and with fewer hairs left (shell texturing, Lengyel et al. 2001). Only for heads
// whose hair is painted on the skin; those with loose strands have cards for it.
#pragma once
#include <string>
#include "figure_mesh.hpp"

class Fur {
public:
    // mask: red = how much hair. atlas: the head is the right half of the part's texture sheet.
    void grow(const FigurePart& part, GLuint mask, bool atlas);
    void shave() { count = 0; }
    GLuint vao = 0;                // the part's own vertices, only the faces with hair
    GLsizei count = 0;
    GLuint texBase = 0, texMask = 0;
    bool atlas = false;

private:
    GLuint ebo_ = 0;
};
