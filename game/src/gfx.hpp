// Small float math and OpenGL helpers for the game renderer.
// World frame is the physics frame: x = direction of travel, y = left, z = up, metres.
#pragma once
#include <glad/gl.h>
#include <array>
#include <cmath>
#include <string>
#include <vector>

namespace gfx {

struct V3 {
    float x = 0, y = 0, z = 0;
    V3() = default;
    V3(float a, float b, float c) : x(a), y(b), z(c) {}
    V3 operator+(const V3& o) const { return {x + o.x, y + o.y, z + o.z}; }
    V3 operator-(const V3& o) const { return {x - o.x, y - o.y, z - o.z}; }
    V3 operator*(float s) const { return {x * s, y * s, z * s}; }
    V3 operator-() const { return {-x, -y, -z}; }
    V3& operator+=(const V3& o) { x += o.x; y += o.y; z += o.z; return *this; }
};
inline float dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3 cross(const V3& a, const V3& b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float length(const V3& a) { return std::sqrt(dot(a, a)); }
inline V3 normalize(const V3& a) { float l = length(a); return l > 0 ? a * (1.f / l) : a; }
inline V3 lerp(const V3& a, const V3& b, float t) { return a + (b - a) * t; }

// Column-major 4x4, element (r, c) at m[c * 4 + r] (OpenGL layout).
struct M4 {
    std::array<float, 16> m{};
    static M4 identity() { M4 r; r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1; return r; }
    float& operator()(int r, int c) { return m[c * 4 + r]; }
    float operator()(int r, int c) const { return m[c * 4 + r]; }
    M4 operator*(const M4& o) const {
        M4 r;
        for (int c = 0; c < 4; ++c)
            for (int rr = 0; rr < 4; ++rr) {
                float s = 0;
                for (int k = 0; k < 4; ++k) s += (*this)(rr, k) * o(k, c);
                r(rr, c) = s;
            }
        return r;
    }
    V3 point(const V3& p) const {
        float w = m[3] * p.x + m[7] * p.y + m[11] * p.z + m[15];
        return V3{m[0] * p.x + m[4] * p.y + m[8] * p.z + m[12], m[1] * p.x + m[5] * p.y + m[9] * p.z + m[13],
                  m[2] * p.x + m[6] * p.y + m[10] * p.z + m[14]} * (1.f / w);
    }
    const float* data() const { return m.data(); }
};
M4 perspective(float fovyRad, float aspect, float zn, float zf);
M4 ortho(float l, float r, float b, float t, float zn, float zf);
M4 lookAt(const V3& eye, const V3& at, const V3& up);
M4 inverse(const M4& m);
M4 translate(const V3& t);
M4 scale(const V3& s);

// ---- GL objects --------------------------------------------------------
GLuint compileProgram(const std::string& vs, const std::string& fs, const std::string& defines = "");

// Interleaved static vertex: position, normal, colour (rgb linear), uv.
struct Vertex { float p[3], n[3], c[3], uv[2]; };

struct Mesh {
    GLuint vao = 0, vbo = 0, ebo = 0;
    GLsizei count = 0;
    void draw() const { glBindVertexArray(vao); glDrawElements(GL_TRIANGLES, count, GL_UNSIGNED_INT, nullptr); }
};
Mesh upload(const std::vector<Vertex>& v, const std::vector<unsigned>& idx);

// Simple builder for boxes and subdivided quads.
struct MeshBuilder {
    std::vector<Vertex> v;
    std::vector<unsigned> i;
    // Axis-aligned box [lo, hi] with colour; uv in metres on each face.
    void box(V3 lo, V3 hi, V3 col, bool top = true, bool bottom = false);
    // Quad grid on z = const plane (normal +z), nx * ny cells.
    void gridZ(float x0, float x1, float y0, float y1, float z, int nx, int ny, V3 col);
    // Quad with arbitrary corners (p0..p3 counter-clockwise seen from the normal side).
    void quad(V3 p0, V3 p1, V3 p2, V3 p3, V3 col);
    Mesh build() const { return upload(v, i); }
};

// Framebuffers
struct Target {
    GLuint fbo = 0, color = 0, depth = 0;
    int w = 0, h = 0, samples = 0;
};
Target makeHdrTarget(int w, int h, int samples);   // RGBA16F colour + depth renderbuffer
Target makeShadowTarget(int size);                 // depth texture only
void destroy(Target& t);

}  // namespace gfx
