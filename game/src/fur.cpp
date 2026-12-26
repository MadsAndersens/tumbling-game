#include "fur.hpp"
#include <algorithm>

void Fur::grow(const FigurePart& part, GLuint mask, bool onAtlas) {
    atlas = onAtlas;
    texBase = part.texBase;
    texMask = mask;
    count = 0;
    if (!mask) return;
    GLint w = 0, h = 0, bytes = 0;
    glBindTexture(GL_TEXTURE_2D, mask);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_WIDTH, &w);
    glGetTexLevelParameteriv(GL_TEXTURE_2D, 0, GL_TEXTURE_HEIGHT, &h);
    if (w < 1 || h < 1) return;
    std::vector<unsigned char> px(size_t(w) * h * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glGetTexImage(GL_TEXTURE_2D, 0, GL_RGBA, GL_UNSIGNED_BYTE, px.data());
    auto read = [&](GLuint buffer, auto& to) {
        glBindBuffer(GL_ARRAY_BUFFER, buffer);
        glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &bytes);
        to.resize(size_t(bytes) / 4);
        glGetBufferSubData(GL_ARRAY_BUFFER, 0, bytes, to.data());
    };
    std::vector<float> uv;
    std::vector<unsigned> faces, hair;
    read(part.vbo[5], uv);
    read(part.ebo, faces);
    faces.resize(size_t(part.count));
    auto covered = [&](unsigned v) {
        const float u = atlas ? uv[v * 2] * 2 - 1 : uv[v * 2];
        if (u < 0) return false;
        const int x = std::clamp(int(u * float(w)), 0, w - 1), y = std::clamp(int(uv[v * 2 + 1] * float(h)), 0, h - 1);
        return px[(size_t(y) * w + x) * 4] > 40;
    };
    for (size_t f = 0; f + 2 < faces.size(); f += 3)
        if (covered(faces[f]) || covered(faces[f + 1]) || covered(faces[f + 2])) hair.insert(hair.end(), &faces[f], &faces[f] + 3);
    if (!vao) { glGenVertexArrays(1, &vao); glGenBuffers(1, &ebo_); }
    glBindVertexArray(vao);
    static const int comps[11] = {3, 3, 3, 4, 4, 2, 4, 4, 3, 3, 3};
    for (int b = 0; b < 11; ++b) {
        if (!part.vbo[b]) { glDisableVertexAttribArray(GLuint(b)); continue; }
        glBindBuffer(GL_ARRAY_BUFFER, part.vbo[b]);
        glEnableVertexAttribArray(GLuint(b));
        glVertexAttribPointer(GLuint(b), comps[b], GL_FLOAT, GL_FALSE, 0, nullptr);
    }
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(hair.size() * sizeof(unsigned)), hair.data(), GL_STATIC_DRAW);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    count = GLsizei(hair.size());
}
