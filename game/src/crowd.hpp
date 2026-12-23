// People in the hall: coaches, officials and athletes round the floor, judges, spectators.
#pragma once
#include <string>
#include <vector>
#include "env.hpp"

class Crowd {
public:
    bool init(std::string* err);          // loads and places everybody (hall frame)
    void draw(const FrameCtx& f);         // main pass (HDR, depth test on)
    void drawDepth(const gfx::M4& vp, const gfx::V3& hallOff);   // hall shadow map (rendered once)
private:
    std::vector<EnvPiece> pieces_;
    GLuint prog_ = 0, depthProg_ = 0;
};
