// Renderer: gym hall, rod floor track, landing mat, skinned gymnast, lighting.
#pragma once
#include <cstdlib>
#include <string>
#include <vector>
#include "crowd.hpp"
#include "env.hpp"
#include "figure_mesh.hpp"
#include "shoulder_fix.hpp"
#include "game.hpp"
#include "gfx.hpp"
#include "tumble_figure/bone_pose.hpp"

struct Camera {
    gfx::V3 eye{0, 8, 1.6}, at{0, 0, 1.1};
    float fovy = 0.6f;
    float znear = 0.1f;   // everything nearer than this is cut away
};

struct Layout {
    // Track geometry along x (physics frame), top surface at z = 0.
    float trackEnd = 0.35f;       // x where the track meets the landing mat
    float trackLen = 26.f;        // FIG: 26 m x 2 m
    float runUp = 14.f;           // run-up strip in front of it; the run starts 15 m before the hands of the round-off
    float runUpWid = 1.5f;        // run-up strip is narrower than the 2 m track
    float matLen = 6.f, matWid = 3.f, matThick = 0.3f;   // FIG landing area 6 x 3 x 0.3 m
    float platform = 0.3f;        // height of the track above the hall floor [FIG max 0.3]
};

class Renderer {
public:
    bool init(std::string* err);
    void resize(int w, int h);
    // Draw a frame for sample s seen from camera c into the default framebuffer.
    void draw(const Sample& s, const Camera& c);
    int width() const { return w_; }
    int height() const { return h_; }
    Layout layout;
    gfx::V3 keyDir = gfx::normalize(gfx::V3{0.15f, 0.45f, 1.0f});   // towards the overhead arena lights, a little on the camera side
    void setLayout(const Layout& l) { layout = l; buildEnvironment(); }
    // Read the default framebuffer (RGB, bottom-up).
    std::vector<unsigned char> readPixels() const;

private:
    void buildEnvironment();
    void setFrameUniforms(GLuint prog, const Sample& s, const Camera& c, const gfx::M4& vp, const gfx::M4& lightVP);
    tumble::Body body_;
    tumble_figure::BindFrames bind_;
    FigureMesh figure_;
    ShoulderFix shoulderFix_;
    std::vector<EnvPiece> env_, hall_;   // track and mats (follow the layout); the hall (built once)
    Crowd crowd_;
    GLuint litProg_ = 0, skinProg_ = 0, shadowSkinProg_ = 0, postProg_ = 0, skyProg_ = 0;
    float ambFig_ = std::getenv("TUMBLE_AMB") ? float(std::atof(std::getenv("TUMBLE_AMB"))) : 0.8f;   // figure ambient scale
    gfx::Target hdr_, resolve_, shadow_;
    GLuint fsVao_ = 0;
    int w_ = 0, h_ = 0;
    std::array<gfx::M4, tumble_figure::kNumBones> bones_;
};
