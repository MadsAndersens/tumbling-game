// Minimal 2D overlay: translucent panels and text (stb_easy_font).
#pragma once
#include <string>
#include <vector>
#include "gfx.hpp"

class Hud {
public:
    bool init();
    void begin(int w, int h);
    void panel(float x, float y, float w, float h, float r, float g, float b, float a);
    // Text at pixel position (top-left origin), scale = pixel size of one font unit.
    void text(float x, float y, const std::string& s, float scale = 2.f, float r = 1, float g = 1, float b = 1, float a = 1);
    float textWidth(const std::string& s, float scale = 2.f) const;
    void end();

private:
    struct V { float x, y, r, g, b, a; };
    std::vector<V> tri_;
    GLuint prog_ = 0, vao_ = 0, vbo_ = 0;
    int w_ = 0, h_ = 0;
};
