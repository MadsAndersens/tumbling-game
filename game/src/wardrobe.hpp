// Dresses the figure: clothes cut from the body's own surface, skin tone, hair
// colour and other heads.
//
// The clothes are one second skin, a few millimetres outside the first, with the
// same bones and the same shoulder correction, so they move exactly with the
// body. Which part of it is there, in which colour, is drawn into its textures
// when the look changes (kOutfitFS: every edge is a function of the place on the
// standing body). Faces with no cloth, and skin well under cloth, are not drawn.
#pragma once
#include <string>
#include "figure_mesh.hpp"
#include "shoulder_fix.hpp"
#include "tumbler.hpp"

class Wardrobe {
public:
    // Puts the look on a figure just loaded with FigureMesh::load. Slow the first
    // time (tenths of a second), then some milliseconds per change.
    // looksDir: figure/out/looks.
    bool dress(FigureMesh& fig, ShoulderFix& fix, const Look& look, const std::string& looksDir, std::string* err);
    void forget();                 // another figure was loaded

    // The hair mask of the body's own head (red = hair).
    GLuint hairMask(int body, const std::string& looksDir);

private:
    void build(const FigureMesh& fig);
    void sew(FigureMesh& fig, ShoulderFix& fix, const Look& look);
    void tint(FigureMesh& fig, const Look& look, const std::string& looksDir);
    bool putHead(FigureMesh& fig, const Look& look, const std::string& looksDir, std::string* err);
    struct Tint { bool atlas = false, thin = false, skin = false, hair = false; float skinFrom[3], skinTo[3], hairFrom[3], hairTo[3]; };
    GLuint tinted(GLuint base, GLuint mask, const Tint& t, GLuint& into);

    bool built_ = false;
    std::vector<float> cloth_, clothN_;        // the second skin, 3 per vertex of the body
    std::vector<unsigned> weld_;               // vertices at the same place share a number
    std::vector<char> bare_;                   // per face: part of the head a wig head replaces
    GLuint bakeVao_ = 0, bakeVbo_[4] = {}, bakeEbo_ = 0;
    GLsizei bakeCount_ = 0, glbBodyFaces_ = 0;
    GLuint outfitProg_ = 0, tintProg_ = 0, quadVao_ = 0, fbo_ = 0;
    GLuint outBase_ = 0, outNormal_ = 0, outOrm_ = 0, skinTex_ = 0, headTex_ = 0, hairTex_ = 0;
    GLuint bodyBase_ = 0, bodyMask_ = 0, white_ = 0;
    int maskOf_ = -1;                                     // the body bodyMask_ belongs to
    float skinMean_[3] = {};                              // linear mean colour of the body's skin
    std::string headFile_;                                // the head on him now, empty = his own
    float headSkin_[3] = {}, headHair_[3] = {};           // its mean colours
    Look worn_;
};
