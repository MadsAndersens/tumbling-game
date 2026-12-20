#include "hud.hpp"
#include <stb_easy_font.h>

namespace {
const char* kVS = R"GLSL(
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec4 aCol;
uniform vec2 uSize;
out vec4 vCol;
void main() { vCol = aCol; gl_Position = vec4(aPos.x / uSize.x * 2.0 - 1.0, 1.0 - aPos.y / uSize.y * 2.0, 0.0, 1.0); }
)GLSL";
const char* kFS = R"GLSL(
in vec4 vCol;
out vec4 fragColor;
void main() { fragColor = vCol; }
)GLSL";
}  // namespace

bool Hud::init() {
    prog_ = gfx::compileProgram(kVS, kFS);
    glGenVertexArrays(1, &vao_);
    glGenBuffers(1, &vbo_);
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(V), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(V), (void*)(2 * sizeof(float)));
    glBindVertexArray(0);
    return true;
}

void Hud::begin(int w, int h) { w_ = w; h_ = h; tri_.clear(); }

void Hud::panel(float x, float y, float w, float h, float r, float g, float b, float a) {
    const V v0{x, y, r, g, b, a}, v1{x + w, y, r, g, b, a}, v2{x + w, y + h, r, g, b, a}, v3{x, y + h, r, g, b, a};
    tri_.insert(tri_.end(), {v0, v1, v2, v0, v2, v3});
}

void Hud::text(float x, float y, const std::string& s, float scale, float r, float g, float b, float a) {
    static char buf[200000];
    const int quads = stb_easy_font_print(0, 0, const_cast<char*>(s.c_str()), nullptr, buf, sizeof buf);
    const float* f = reinterpret_cast<const float*>(buf);
    for (int q = 0; q < quads; ++q) {
        V v[4];
        for (int k = 0; k < 4; ++k) {
            const float* p = f + (q * 4 + k) * 4;   // x, y, z, colour (4 bytes)
            v[k] = {x + p[0] * scale, y + p[1] * scale, r, g, b, a};
        }
        tri_.insert(tri_.end(), {v[0], v[1], v[2], v[0], v[2], v[3]});
    }
}

float Hud::textWidth(const std::string& s, float scale) const {
    return float(stb_easy_font_width(const_cast<char*>(s.c_str()))) * scale;
}

void Hud::end() {
    if (tri_.empty()) return;
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(prog_);
    glUniform2f(glGetUniformLocation(prog_, "uSize"), float(w_), float(h_));
    glBindVertexArray(vao_);
    glBindBuffer(GL_ARRAY_BUFFER, vbo_);
    glBufferData(GL_ARRAY_BUFFER, tri_.size() * sizeof(V), tri_.data(), GL_STREAM_DRAW);
    glDrawArrays(GL_TRIANGLES, 0, GLsizei(tri_.size()));
    glDisable(GL_BLEND);
}
