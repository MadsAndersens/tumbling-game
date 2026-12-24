// 2D overlay: lettering from real fonts (distance fields, sharp at any size),
// panels with rounded corners, lines and keycaps. Everything of a frame goes
// into one batch and is drawn in the order it was added.
#pragma once
#include <string>
#include <vector>
#include "gfx.hpp"

struct Ink {
    float r = 1, g = 1, b = 1, a = 1;
    Ink alpha(float f) const { return {r, g, b, a * f}; }
};

class Hud {
public:
    // Body: Barlow SemiBold. Narrow: Barlow Condensed SemiBold, for tables and
    // small labels. Display: Barlow Condensed ExtraBold Italic, for titles.
    enum class Face { Body, Narrow, Display };
    enum class Align { Left, Center, Right };

    bool init();
    void begin(int w, int h);
    // A box; the corners are rounded a little unless it spans the screen.
    void panel(float x, float y, float w, float h, float r, float g, float b, float a);
    // Text at pixel position (top-left origin). scale = pixels per unit, where
    // a capital is 7 units high and starts at y.
    void text(float x, float y, const std::string& s, float scale = 2.f, float r = 1, float g = 1, float b = 1, float a = 1);
    float textWidth(const std::string& s, float scale = 2.f) const;

    // The same with a choice of face, by size: px = size of the type (em), y =
    // the baseline. Returns the width.
    float type(float x, float y, const std::string& s, float px, Face f, Ink c, Align al = Align::Left);
    float width(const std::string& s, float px, Face f) const;
    // Breaks at spaces to fit into w; returns the lines.
    std::vector<std::string> wrap(const std::string& s, float w, float px, Face f) const;
    void box(float x, float y, float w, float h, float radius, Ink c);
    void frame(float x, float y, float w, float h, float radius, float line, Ink c);   // outline only
    void line(float x0, float y0, float x1, float y1, float w, Ink c);                 // round ends
    void triangle(float x0, float y0, float x1, float y1, float x2, float y2, Ink c);
    void shade(float x, float y, float w, float h, Ink left, Ink right);               // blends from left to right
    // A key as on the keyboard: "Space", "Shift", "Left", "Up", "Down", "Right"
    // or a letter. h = its height, returns its width. down = pressed.
    float keycap(float x, float y, float h, const std::string& key, bool down, float alpha = 1);
    float keycapWidth(float h, const std::string& key) const;
    void end();
    int width() const { return w_; }
    int height() const { return h_; }

private:
    // kind 0: flat. 1: glyph (u, v = atlas). 2: rounded box (u, v = from its
    // middle; hw, hh, radius, line = 0 for filled)
    struct V { float x, y, r, g, b, a, u, v, hw, hh, rad, line, kind; };
    struct Glyph { float u0 = 0, v0 = 0, u1 = 0, v1 = 0, x0 = 0, y0 = 0, x1 = 0, y1 = 0, adv = 0; bool has = false; };   // sizes for an em of 1
    struct Font { std::vector<unsigned char> data; std::vector<Glyph> glyphs; std::vector<float> kern; };
    const Glyph& glyph(const Font& f, int cp) const;
    void quad(const V (&v)[4]);
    std::vector<V> tri_;
    Font font_[3];
    GLuint prog_ = 0, vao_ = 0, vbo_ = 0, atlas_ = 0;
    int w_ = 0, h_ = 0;
};
