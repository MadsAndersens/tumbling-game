#include "crowd.hpp"
#include "shaders.hpp"
#include <cgltf.h>
#include <stb_image.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>

using namespace gfx;

// Static hall people (figure/out/props/*.glb, Rocketbox MIT): read once, the
// base-colour texture baked into vertex colours (they are seen at a distance),
// alpha-masked hair cards kept where the texture is opaque. Placed with a yaw
// about z; glb is Y-up facing +Z with feet at y = 0.
namespace {
struct PropMesh { std::vector<float> p, n, c; std::vector<unsigned> idx; bool ok = false; };
const PropMesh& loadProp(const std::string& file) {
    static std::map<std::string, PropMesh> cache;
    auto it = cache.find(file);
    if (it != cache.end()) return it->second;
    PropMesh& m = cache[file];
    const std::string path = std::string(FIGURE_GLB).substr(0, std::string(FIGURE_GLB).find_last_of('/') + 1) + "props/" + file;
    cgltf_options opt{};
    cgltf_data* d = nullptr;
    if (cgltf_parse_file(&opt, path.c_str(), &d) != cgltf_result_success) { std::fprintf(stderr, "props: cannot read %s\n", path.c_str()); return m; }
    if (cgltf_load_buffers(&opt, d, path.c_str()) != cgltf_result_success || d->meshes_count == 0) { cgltf_free(d); return m; }
    const cgltf_primitive& pr = d->meshes[0].primitives[0];
    const cgltf_accessor *pos = nullptr, *nrm = nullptr, *uv = nullptr;
    for (cgltf_size k = 0; k < pr.attributes_count; ++k) {
        const auto& at = pr.attributes[k];
        if (at.type == cgltf_attribute_type_position) pos = at.data;
        else if (at.type == cgltf_attribute_type_normal) nrm = at.data;
        else if (at.type == cgltf_attribute_type_texcoord && at.index == 0) uv = at.data;
    }
    if (!pos || !nrm || !pr.indices) { cgltf_free(d); return m; }
    int w = 0, h = 0, nc = 0;
    unsigned char* px = nullptr;
    float cutoff = -1;
    if (pr.material) {
        const auto& tv = pr.material->pbr_metallic_roughness.base_color_texture;
        if (tv.texture && tv.texture->image && tv.texture->image->buffer_view) {
            const auto* bv = tv.texture->image->buffer_view;
            px = stbi_load_from_memory(static_cast<const unsigned char*>(bv->buffer->data) + bv->offset, (int)bv->size, &w, &h, &nc, 4);
        }
        if (pr.material->alpha_mode == cgltf_alpha_mode_mask) cutoff = pr.material->alpha_cutoff;
    }
    const size_t n = pos->count;
    m.p.resize(n * 3); m.n.resize(n * 3); m.c.assign(n * 3, 0.5f);
    std::vector<float> alpha(n, 1.f);
    for (size_t i = 0; i < n; ++i) {
        float a[3], b[3], t[2] = {0, 0};
        cgltf_accessor_read_float(pos, i, a, 3);
        cgltf_accessor_read_float(nrm, i, b, 3);
        if (uv) cgltf_accessor_read_float(uv, i, t, 2);
        m.p[i * 3] = a[0]; m.p[i * 3 + 1] = -a[2]; m.p[i * 3 + 2] = a[1];   // Y-up -> Z-up
        m.n[i * 3] = b[0]; m.n[i * 3 + 1] = -b[2]; m.n[i * 3 + 2] = b[1];
        if (px) {
            const int x = std::clamp(int(t[0] * w), 0, w - 1), y = std::clamp(int(t[1] * h), 0, h - 1);
            const unsigned char* q = px + 4 * (size_t(y) * w + x);
            for (int k = 0; k < 3; ++k) { const float v = q[k] / 255.f; m.c[i * 3 + k] = v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f); }
            alpha[i] = q[3] / 255.f;
        }
    }
    for (cgltf_size k = 0; k + 2 < pr.indices->count; k += 3) {
        unsigned t[3];
        for (int j = 0; j < 3; ++j) t[j] = (unsigned)cgltf_accessor_read_index(pr.indices, k + j);
        if (cutoff >= 0 && (alpha[t[0]] + alpha[t[1]] + alpha[t[2]]) / 3 < cutoff) continue;
        m.idx.insert(m.idx.end(), t, t + 3);
    }
    if (px) stbi_image_free(px);
    cgltf_free(d);
    m.ok = true;
    return m;
}
void addProp(gfx::MeshBuilder& b, const std::string& file, gfx::V3 at, float yaw) {
    const PropMesh& m = loadProp(file);
    if (!m.ok) return;
    // the glb faces +Z (Y-up) = -Y here; yaw 0 faces -y, rotate about z
    const float cy = std::cos(yaw), sy = std::sin(yaw);
    const unsigned base = (unsigned)b.v.size();
    for (size_t i = 0; i < m.p.size() / 3; ++i) {
        gfx::Vertex v{};
        const float x = m.p[i * 3], y = m.p[i * 3 + 1], nx = m.n[i * 3], ny = m.n[i * 3 + 1];
        v.p[0] = at.x + cy * x - sy * y; v.p[1] = at.y + sy * x + cy * y; v.p[2] = at.z + m.p[i * 3 + 2];
        v.n[0] = cy * nx - sy * ny; v.n[1] = sy * nx + cy * ny; v.n[2] = m.n[i * 3 + 2];
        for (int k = 0; k < 3; ++k) v.c[k] = m.c[i * 3 + k];
        b.v.push_back(v);
    }
    for (unsigned t : m.idx) b.i.push_back(base + t);
}
}   // namespace

namespace {
const char* kPeopleVS = R"GLSL(
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNrm;
layout(location = 2) in vec3 aCol;
uniform mat4 uVP;
uniform vec3 uHallOff;
out vec3 vPos; out vec3 vNrm; out vec3 vCol;
void main() {
    vPos = aPos + uHallOff; vNrm = aNrm; vCol = aCol;
    gl_Position = uVP * vec4(vPos, 1.0);
}
)GLSL";
const char* kPeopleFS = R"GLSL(
in vec3 vPos; in vec3 vNrm; in vec3 vCol;
out vec4 fragColor;
void main() { fragColor = vec4(hallLight(vPos, normalize(vNrm), vCol, 0.8, 1.0), 1.0); }
)GLSL";
const char* kDepthFS = "void main() {}\n";

void placePeople(std::vector<EnvPiece>& out) {
    const float x0 = kHallStart, x1 = 0.f, xm = kHallMatEnd, floorZ = kFloorZ;
    const float hallX0 = x0 - 12, hallX1 = xm + 16, hallY = 22, hallH = 14;
    (void)hallH; (void)hallY; (void)hallX0; (void)hallX1; (void)x1;
    // People round the floor: officials, coaches and camera crew, as simple
    // standing figures (legs, torso, head); judges seated at a table beside
    // the landing mat; broadcast cameras on tripods.
    {
        MeshBuilder b;
        unsigned seed = 12345u;
        auto rnd = [&]() { seed = seed * 1664525u + 1013904223u; return float((seed >> 8) & 0xffff) / 65535.f; };
        auto person = [&](float x, float y, V3 top, V3 legs, float h, bool seated) {
            const float s = h / 1.78f, w = 0.20f * s, d = 0.12f * s;
            const V3 skin = srgb(0.55f + 0.25f * rnd(), 0.38f + 0.15f * rnd(), 0.28f + 0.12f * rnd());
            const float hip = seated ? floorZ + 0.48f : floorZ + 0.90f * s;
            if (seated) b.box({x - w, y - d, floorZ}, {x + w, y + d, floorZ + 0.46f}, legs);
            else {
                b.box({x - w, y - d, floorZ}, {x - 0.02f, y + d, hip}, legs);
                b.box({x + 0.02f, y - d, floorZ}, {x + w, y + d, hip}, legs);
            }
            const float sh = hip + 0.58f * s;
            b.box({x - w - 0.03f, y - d - 0.02f, hip}, {x + w + 0.03f, y + d + 0.02f, sh}, top);
            b.box({x - 0.07f * s, y - 0.08f * s, sh + 0.02f}, {x + 0.07f * s, y + 0.08f * s, sh + 0.24f * s}, skin);
            b.box({x - 0.075f * s, y - 0.085f * s, sh + 0.20f * s}, {x + 0.075f * s, y + 0.085f * s, sh + 0.26f * s}, srgb(0.05f + 0.3f * rnd(), 0.04f, 0.03f));
        };
        const V3 navy = srgb(0.08f, 0.10f, 0.22f), dark = srgb(0.06f, 0.06f, 0.07f), royal = srgb(0.10f, 0.25f, 0.65f);
        // officials and coaches in a loose group behind the start of the run-up,
        // out of the line from the side cameras to the athlete
        for (int i = 0; i < 14; ++i) {
            const float x = x0 - 1.8f - 0.36f * i - 0.3f * rnd(), y = 2.6f + 2.6f * rnd();
            const float pick = rnd();
            const V3 top = pick < 0.3f ? royal : pick < 0.55f ? navy : pick < 0.75f ? srgb(0.85f, 0.85f, 0.85f) : srgb(0.2f + 0.6f * rnd(), 0.15f + 0.3f * rnd(), 0.1f + 0.3f * rnd());
            static const char* standing[4] = {"coach_m_blue.glb", "coach_m_red.glb", "coach_f_hoodie.glb", "official_m_suit.glb"};
            if (!std::getenv("TUMBLE_BLOCK_PEOPLE")) addProp(b, standing[i % 4], {x, y, floorZ}, 0.6f + 0.8f * rnd());
            else person(x, y, top, dark, 1.65f + 0.2f * rnd(), false);
        }
        // a few along the far side and beside the mat
        for (int i = 0; i < 4; ++i) {   // in front of the boards, facing the track
            static const char* f[4] = {"official_m_suit.glb", "coach_m_red.glb", "coach_f_hoodie.glb", "coach_m_blue.glb"};
            const float x = x0 + 6.f + 7.0f * i + rnd(), y = -6.9f + 0.2f * rnd();
            if (!std::getenv("TUMBLE_BLOCK_PEOPLE")) addProp(b, f[i], {x, y, floorZ}, 3.1416f + 0.3f * (rnd() - 0.5f));
            else person(x, y, i % 2 ? navy : royal, dark, 1.7f, false);
        }
        // judges' table beside the landing mat (blue skirted), five judges
        {
            const float tx0 = x1 - 3.0f, tx1 = x1 + 3.0f, ty = 5.2f;
            b.box({tx0, ty - 0.4f, floorZ}, {tx1, ty + 0.4f, floorZ + 0.66f}, srgb(0.08f, 0.20f, 0.55f));
            b.box({tx0 - 0.05f, ty - 0.45f, floorZ + 0.66f}, {tx1 + 0.05f, ty + 0.45f, floorZ + 0.70f}, srgb(0.9f, 0.9f, 0.92f));
            for (int j = 0; j < 5; ++j) {
                const float x = tx0 + 0.6f + j * 1.2f;
                if (!std::getenv("TUMBLE_BLOCK_PEOPLE")) {
                    addProp(b, j % 2 ? "judge_m_seated.glb" : "judge_f_seated.glb", {x, ty + 0.60f, floorZ}, 0.0f);
                    b.box({x - 0.22f, ty + 0.50f, floorZ}, {x + 0.22f, ty + 0.95f, floorZ + 0.40f}, srgb(0.06f, 0.06f, 0.07f));   // chair seat
                    b.box({x - 0.22f, ty + 0.90f, floorZ + 0.40f}, {x + 0.22f, ty + 0.96f, floorZ + 0.90f}, srgb(0.06f, 0.06f, 0.07f));   // chair back
                } else person(x, ty + 0.85f, j == 2 ? royal : navy, dark, 1.75f, true);
                b.box({x - 0.18f, ty - 0.25f, floorZ + 0.70f}, {x + 0.18f, ty + 0.05f, floorZ + 0.71f}, srgb(0.15f, 0.15f, 0.17f));   // tablet
            }
        }
        // broadcast cameras on tripods
        auto tripod = [&](float x, float y, float h, float yaw) {
            const V3 m = srgb(0.08f, 0.08f, 0.09f);
            for (int k = 0; k < 3; ++k) {
                const float a = yaw + 2.094f * k, fx = x + 0.45f * std::cos(a), fy = y + 0.45f * std::sin(a);
                const float nx = -std::sin(a) * 0.02f, ny = std::cos(a) * 0.02f;
                b.quad({fx - nx, fy - ny, floorZ}, {fx + nx, fy + ny, floorZ}, {x + nx, y + ny, floorZ + h}, {x - nx, y - ny, floorZ + h}, m);
                b.quad({fx + nx, fy + ny, floorZ}, {fx - nx, fy - ny, floorZ}, {x - nx, y - ny, floorZ + h}, {x + nx, y + ny, floorZ + h}, m);
            }
            b.box({x - 0.22f, y - 0.12f, floorZ + h}, {x + 0.22f, y + 0.12f, floorZ + h + 0.26f}, srgb(0.05f, 0.05f, 0.06f));
            b.box({x - 0.32f, y - 0.07f, floorZ + h + 0.06f}, {x - 0.22f, y + 0.07f, floorZ + h + 0.2f}, srgb(0.02f, 0.02f, 0.02f));
        };
        tripod(xm + 2.6f, 2.6f, 1.3f, 0.3f);
        tripod(xm + 2.6f, -2.8f, 1.3f, -0.4f);
        tripod(x1 - 6.0f, -4.6f, 1.4f, 1.0f);   // far side: never between the broadcast camera and the athlete
        tripod(x0 + 1.0f, -4.6f, 1.2f, 2.0f);
        if (!std::getenv("TUMBLE_BLOCK_PEOPLE")) addProp(b, "coach_m_blue.glb", {xm + 3.2f, 2.9f, floorZ}, 2.4f);   // camera operator
        else person(xm + 3.2f, 2.9f, dark, dark, 1.8f, false);
        out.push_back({b.build(), MatPlain, 0.8f});
    }
}
}  // namespace

bool Crowd::init(std::string* err) {
    try {
        prog_ = compileProgram(kPeopleVS, std::string(kCommon) + kPeopleFS);
        depthProg_ = compileProgram(kPeopleVS, kDepthFS);
    } catch (const std::exception& e) {
        if (err) *err = e.what();
        return false;
    }
    placePeople(pieces_);
    return true;
}

void Crowd::draw(const FrameCtx& f) {
    glUseProgram(prog_);
    f.setLighting(prog_);
    setM4(prog_, "uVP", f.vp);
    setV3(prog_, "uHallOff", f.hallOff);
    glDisable(GL_CULL_FACE);
    for (const auto& p : pieces_) p.mesh.draw();
}

void Crowd::drawDepth(const M4& vp, const V3& hallOff) {
    glUseProgram(depthProg_);
    setM4(depthProg_, "uVP", vp);
    setV3(depthProg_, "uHallOff", hallOff);
    glDisable(GL_CULL_FACE);
    for (const auto& p : pieces_) p.mesh.draw();
}
