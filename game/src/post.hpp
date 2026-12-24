// The lens and the picture: everything after the scene is drawn in HDR.
// Contact shade (SSAO), motion blur, depth of field, bloom, exposure, tone
// curve, grade, sharpening, and scaling up to the window.
#pragma once
#include "gfx.hpp"

struct PostSettings {
    int quality = 1;          // 0 low, 1 medium, 2 high
    float exposure = 1.f;
    float focus = 6.f;        // m
    float dof = 1.f;          // 0 = everything sharp
    float shutter = 0.f;      // share of the last frame's movement that smears (0 = no motion blur)
    float znear = 0.3f, zfar = 200.f;
    float fovy = 0.5f;
    gfx::M4 reproject;        // clip space now -> clip space of the last frame
};

class Post {
public:
    void init();
    void resize(int rw, int rh);              // size the scene is drawn at
    // target the athlete's movement is drawn into (xy = uv per frame, z = depth), w = 1 where he is
    GLuint velocityFbo() const { return vel_.fbo; }
    int velW() const { return vel_.w; }
    int velH() const { return vel_.h; }
    // color/depth: resolved HDR scene; writes the finished picture into the window (w x h)
    void run(GLuint color, GLuint depth, const PostSettings& s, int w, int h);

private:
    struct Tex { GLuint fbo = 0, tex = 0; int w = 0, h = 0; };
    static Tex make(int w, int h, GLint fmt, bool linear, bool depth = false);
    static void drop(Tex& t);
    void pass(const Tex& t, GLuint prog);
    static void bind(GLuint prog, int unit, const char* name, GLuint tex);
    GLuint ao_ = 0, aoBlur_ = 0, velTile_ = 0, velMax_ = 0, lens_[2] = {0, 0}, field_ = 0, down_ = 0, up_ = 0, final_ = 0, vao_ = 0;
    static constexpr int kMips = 6;
    Tex vel_, fieldT_, tileA_, tileB_, aoA_, aoB_, lensT_, bloom_[kMips];
    GLuint velDepth_ = 0;
    int w_ = 0, h_ = 0;
};
