#include "gfx.hpp"
#include <cstdio>
#include <utility>
#include <stdexcept>

namespace gfx {

M4 perspective(float fovy, float aspect, float zn, float zf) {
    M4 r;
    const float f = 1.f / std::tan(fovy / 2);
    r(0, 0) = f / aspect;
    r(1, 1) = f;
    r(2, 2) = (zf + zn) / (zn - zf);
    r(2, 3) = 2 * zf * zn / (zn - zf);
    r(3, 2) = -1;
    return r;
}
M4 ortho(float l, float rr, float b, float t, float zn, float zf) {
    M4 r = M4::identity();
    r(0, 0) = 2 / (rr - l); r(1, 1) = 2 / (t - b); r(2, 2) = -2 / (zf - zn);
    r(0, 3) = -(rr + l) / (rr - l); r(1, 3) = -(t + b) / (t - b); r(2, 3) = -(zf + zn) / (zf - zn);
    return r;
}
M4 lookAt(const V3& eye, const V3& at, const V3& up) {
    const V3 f = normalize(at - eye), s = normalize(cross(f, up)), u = cross(s, f);
    M4 r = M4::identity();
    r(0, 0) = s.x; r(0, 1) = s.y; r(0, 2) = s.z;
    r(1, 0) = u.x; r(1, 1) = u.y; r(1, 2) = u.z;
    r(2, 0) = -f.x; r(2, 1) = -f.y; r(2, 2) = -f.z;
    r(0, 3) = -dot(s, eye); r(1, 3) = -dot(u, eye); r(2, 3) = dot(f, eye);
    return r;
}
M4 inverse(const M4& a) {      // Gauss-Jordan in double: used to follow pixels back to the last frame
    double m[4][8];
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) { m[r][c] = a(r, c); m[r][c + 4] = r == c; }
    for (int c = 0; c < 4; ++c) {
        int p = c;
        for (int r = c + 1; r < 4; ++r) if (std::fabs(m[r][c]) > std::fabs(m[p][c])) p = r;
        for (int k = 0; k < 8; ++k) std::swap(m[c][k], m[p][k]);
        const double d = m[c][c];
        if (d == 0) return M4::identity();
        for (int k = 0; k < 8; ++k) m[c][k] /= d;
        for (int r = 0; r < 4; ++r) if (r != c) { const double f = m[r][c]; for (int k = 0; k < 8; ++k) m[r][k] -= f * m[c][k]; }
    }
    M4 o;
    for (int r = 0; r < 4; ++r) for (int c = 0; c < 4; ++c) o(r, c) = float(m[r][c + 4]);
    return o;
}
M4 translate(const V3& t) { M4 r = M4::identity(); r(0, 3) = t.x; r(1, 3) = t.y; r(2, 3) = t.z; return r; }
M4 scale(const V3& s) { M4 r = M4::identity(); r(0, 0) = s.x; r(1, 1) = s.y; r(2, 2) = s.z; return r; }

static GLuint compile(GLenum type, const std::string& src) {
    GLuint s = glCreateShader(type);
    const char* c = src.c_str();
    glShaderSource(s, 1, &c, nullptr);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[4096];
        glGetShaderInfoLog(s, sizeof log, nullptr, log);
        std::fprintf(stderr, "shader error:\n%s\n", log);
        throw std::runtime_error("shader compile failed");
    }
    return s;
}

GLuint compileProgram(const std::string& vs, const std::string& fs, const std::string& defines) {
    const std::string head = "#version 330 core\n" + defines + "\n";
    GLuint p = glCreateProgram();
    GLuint a = compile(GL_VERTEX_SHADER, head + vs), b = compile(GL_FRAGMENT_SHADER, head + fs);
    glAttachShader(p, a);
    glAttachShader(p, b);
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        char log[4096];
        glGetProgramInfoLog(p, sizeof log, nullptr, log);
        std::fprintf(stderr, "link error:\n%s\n", log);
        throw std::runtime_error("program link failed");
    }
    glDeleteShader(a);
    glDeleteShader(b);
    return p;
}

Mesh upload(const std::vector<Vertex>& v, const std::vector<unsigned>& idx) {
    Mesh m;
    glGenVertexArrays(1, &m.vao);
    glBindVertexArray(m.vao);
    glGenBuffers(1, &m.vbo);
    glBindBuffer(GL_ARRAY_BUFFER, m.vbo);
    glBufferData(GL_ARRAY_BUFFER, v.size() * sizeof(Vertex), v.data(), GL_STATIC_DRAW);
    glGenBuffers(1, &m.ebo);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ebo);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, idx.size() * sizeof(unsigned), idx.data(), GL_STATIC_DRAW);
    const GLsizei st = sizeof(Vertex);
    glEnableVertexAttribArray(0); glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, st, (void*)offsetof(Vertex, p));
    glEnableVertexAttribArray(1); glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, st, (void*)offsetof(Vertex, n));
    glEnableVertexAttribArray(2); glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, st, (void*)offsetof(Vertex, c));
    glEnableVertexAttribArray(5); glVertexAttribPointer(5, 2, GL_FLOAT, GL_FALSE, st, (void*)offsetof(Vertex, uv));
    m.count = (GLsizei)idx.size();
    glBindVertexArray(0);
    return m;
}

void MeshBuilder::quad(V3 p0, V3 p1, V3 p2, V3 p3, V3 col) {
    const V3 n = normalize(cross(p1 - p0, p3 - p0));
    // uv: metres along the two edge directions
    const V3 eu = normalize(p1 - p0), ev = normalize(p3 - p0);
    const unsigned b = (unsigned)v.size();
    for (const V3& p : {p0, p1, p2, p3}) {
        Vertex q{};
        q.p[0] = p.x; q.p[1] = p.y; q.p[2] = p.z;
        q.n[0] = n.x; q.n[1] = n.y; q.n[2] = n.z;
        q.c[0] = col.x; q.c[1] = col.y; q.c[2] = col.z;
        q.uv[0] = dot(p, eu); q.uv[1] = dot(p, ev);
        v.push_back(q);
    }
    for (unsigned k : {0u, 1u, 2u, 0u, 2u, 3u}) i.push_back(b + k);
}

void MeshBuilder::box(V3 lo, V3 hi, V3 c, bool top, bool bottom) {
    const float x0 = lo.x, y0 = lo.y, z0 = lo.z, x1 = hi.x, y1 = hi.y, z1 = hi.z;
    if (top) quad({x0, y0, z1}, {x1, y0, z1}, {x1, y1, z1}, {x0, y1, z1}, c);
    if (bottom) quad({x0, y0, z0}, {x0, y1, z0}, {x1, y1, z0}, {x1, y0, z0}, c);
    quad({x0, y0, z0}, {x1, y0, z0}, {x1, y0, z1}, {x0, y0, z1}, c);   // -y
    quad({x1, y1, z0}, {x0, y1, z0}, {x0, y1, z1}, {x1, y1, z1}, c);   // +y
    quad({x0, y1, z0}, {x0, y0, z0}, {x0, y0, z1}, {x0, y1, z1}, c);   // -x
    quad({x1, y0, z0}, {x1, y1, z0}, {x1, y1, z1}, {x1, y0, z1}, c);   // +x
}

void MeshBuilder::gridZ(float x0, float x1, float y0, float y1, float z, int nx, int ny, V3 c) {
    const unsigned b = (unsigned)v.size();
    for (int j = 0; j <= ny; ++j)
        for (int k = 0; k <= nx; ++k) {
            Vertex q{};
            q.p[0] = x0 + (x1 - x0) * k / nx; q.p[1] = y0 + (y1 - y0) * j / ny; q.p[2] = z;
            q.n[2] = 1;
            q.c[0] = c.x; q.c[1] = c.y; q.c[2] = c.z;
            q.uv[0] = q.p[0]; q.uv[1] = q.p[1];
            v.push_back(q);
        }
    for (int j = 0; j < ny; ++j)
        for (int k = 0; k < nx; ++k) {
            unsigned a = b + j * (nx + 1) + k, bb = a + 1, cc = a + nx + 2, d = a + nx + 1;
            for (unsigned x : {a, bb, cc, a, cc, d}) i.push_back(x);
        }
}

Target makeHdrTarget(int w, int h, int samples) {
    Target t; t.w = w; t.h = h; t.samples = samples;
    glGenFramebuffers(1, &t.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    if (samples > 1) {
        glGenRenderbuffers(1, &t.color);
        glBindRenderbuffer(GL_RENDERBUFFER, t.color);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_RGBA16F, w, h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, t.color);
    } else {
        glGenTextures(1, &t.color);
        glBindTexture(GL_TEXTURE_2D, t.color);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16F, w, h, 0, GL_RGBA, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, t.color, 0);
    }
    if (samples > 1) {
        glGenRenderbuffers(1, &t.depth);
        glBindRenderbuffer(GL_RENDERBUFFER, t.depth);
        glRenderbufferStorageMultisample(GL_RENDERBUFFER, samples, GL_DEPTH_COMPONENT24, w, h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, t.depth);
    } else {   // depth as a texture, so post-processing can read it (depth of field)
        glGenTextures(1, &t.depth);
        glBindTexture(GL_TEXTURE_2D, t.depth);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, w, h, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, t.depth, 0);
    }
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) throw std::runtime_error("hdr fbo incomplete");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return t;
}

Target makeShadowTarget(int size) {
    Target t; t.w = t.h = size;
    glGenFramebuffers(1, &t.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, t.fbo);
    glGenTextures(1, &t.depth);
    glBindTexture(GL_TEXTURE_2D, t.depth);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, size, size, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_MODE, GL_COMPARE_REF_TO_TEXTURE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_COMPARE_FUNC, GL_LEQUAL);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
    const float border[4] = {1, 1, 1, 1};
    glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, border);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, t.depth, 0);
    glDrawBuffer(GL_NONE);
    glReadBuffer(GL_NONE);
    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) throw std::runtime_error("shadow fbo incomplete");
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    return t;
}

void destroy(Target& t) {
    if (t.fbo) glDeleteFramebuffers(1, &t.fbo);
    if (t.samples > 1) {
        if (t.color) glDeleteRenderbuffers(1, &t.color);
        if (t.depth) glDeleteRenderbuffers(1, &t.depth);
    } else {
        if (t.color) glDeleteTextures(1, &t.color);
        if (t.depth) glDeleteTextures(1, &t.depth);
    }
    t = Target{};
}

}  // namespace gfx
