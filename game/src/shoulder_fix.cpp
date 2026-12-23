#include "shoulder_fix.hpp"

#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <utility>

namespace {

// Rotation entries plus the products of its columns z.z and z.x: enough to
// follow both where the arm points and how it is turned.
void features(const tumble::Mat3& R, float* f) {
    int k = 0;
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) f[k++] = float(R(r, c));
    for (int r = 0; r < 3; ++r)
        for (int c = r; c < 3; ++c) f[k++] = float(R(r, 2) * R(c, 2));
    for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) f[k++] = float(R(r, 2) * R(c, 0));
}

struct Reader {
    const std::vector<char>& d;
    size_t at = 0;
    bool ok = true;
    template <class T> std::vector<T> many(size_t n) {
        std::vector<T> v;
        if (!ok || n > (d.size() - at) / sizeof(T)) { ok = false; return v; }
        v.resize(n);
        if (n) std::memcpy(v.data(), d.data() + at, n * sizeof(T));
        at += n * sizeof(T);
        return v;
    }
    uint32_t u32() { const auto v = many<uint32_t>(1); return ok ? v[0] : 0; }
};

}  // namespace

bool ShoulderFix::load(const std::string& path, FigureMesh& mesh, std::string* err) {
    auto fail = [&](const char* why) { parts_.clear(); if (err) *err = path + ": " + why; return false; };
    parts_.clear();
    std::ifstream in(path, std::ios::binary);
    if (!in) return fail("not found");
    const std::vector<char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    Reader r{data};
    const auto magic = r.many<char>(4);
    if (!r.ok || std::memcmp(magic.data(), "TSC1", 4) != 0) return fail("not a shoulder correction file");
    const uint32_t K = r.u32(), nParts = r.u32();
    if (K == 0 || K > 64 || nParts > 8) return fail("damaged header");
    const auto bind = r.many<float>(2 * kFeat);
    const auto coefs = r.many<float>(4 * kFeat * K);   // position l, r, then normal l, r
    if (!r.ok) return fail("cut short");
    std::memcpy(bindFeat_, bind.data(), sizeof bindFeat_);

    for (uint32_t p = 0; p < nParts; ++p) {
        const auto name = r.many<char>(16);
        const uint32_t total = r.u32();
        if (!r.ok) return fail("cut short");
        FigurePart* fp = nullptr;
        for (auto& q : mesh.parts)
            if (q.name == std::string(name.data(), strnlen(name.data(), 16))) fp = &q;
        if (!fp) return fail("made for a figure with other parts");
        GLint bytes = 0;
        Part part;
        part.name = fp->name;
        part.vboPos = fp->vbo[0];
        part.vboNrm = fp->vbo[1];
        glBindBuffer(GL_ARRAY_BUFFER, part.vboPos);
        glGetBufferParameteriv(GL_ARRAY_BUFFER, GL_BUFFER_SIZE, &bytes);
        if (size_t(bytes) != size_t(total) * 3 * sizeof(float)) return fail("made for another glb (vertex count differs)");
        part.pos.resize(size_t(total) * 3);
        part.nrm.resize(size_t(total) * 3);
        glGetBufferSubData(GL_ARRAY_BUFFER, 0, bytes, part.pos.data());
        glBindBuffer(GL_ARRAY_BUFFER, part.vboNrm);
        glGetBufferSubData(GL_ARRAY_BUFFER, 0, bytes, part.nrm.data());
        for (int arm = 0; arm < 2; ++arm) {
            Patch& pa = part.arm[arm];
            const uint32_t n = r.u32();
            const auto v = r.many<uint32_t>(n);
            for (uint32_t i : v)
                if (i >= total) return fail("vertex number out of range");
            pa.vertex.assign(v.begin(), v.end());
            for (Basis* b : {&pa.pos, &pa.nrm}) {
                const float* c = coefs.data() + (b == &pa.nrm ? 2 + arm : arm) * kFeat * K;
                b->K = int(K);
                b->coef.assign(c, c + kFeat * K);
                const auto scale = r.many<float>(K);
                const auto q = r.many<int16_t>(size_t(K) * n * 3);
                if (!r.ok) return fail("cut short");
                b->shape.resize(q.size());
                for (size_t i = 0; i < q.size(); ++i) b->shape[i] = q[i] * scale[i / (size_t(n) * 3)];
            }
        }
        part.outPos = part.pos;
        part.outNrm = part.nrm;
        for (const auto& [vbo, src] : {std::pair<GLuint, std::vector<float>*>{part.vboPos, &part.pos}, {part.vboNrm, &part.nrm}}) {
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            glBufferData(GL_ARRAY_BUFFER, bytes, src->data(), GL_STREAM_DRAW);
        }
        parts_.push_back(std::move(part));
    }
    return true;
}

void ShoulderFix::follow(const std::string& leader, const FigurePart& fp, const std::vector<unsigned>& to, std::vector<float> pos, std::vector<float> nrm) {
    for (size_t i = 0; i < parts_.size(); ++i)
        if (parts_[i].name == fp.name) { parts_.erase(parts_.begin() + long(i)); break; }
    const Part* from = nullptr;
    for (const auto& p : parts_) if (p.name == leader) from = &p;
    if (!from || pos.empty()) return;
    Part part;
    part.name = fp.name;
    part.vboPos = fp.vbo[0];
    part.vboNrm = fp.vbo[1];
    for (int arm = 0; arm < 2; ++arm) {
        const Patch& a = from->arm[arm];
        Patch& b = part.arm[arm];
        std::vector<size_t> kept;
        for (size_t i = 0; i < a.vertex.size(); ++i)
            if (a.vertex[i] < to.size() && to[a.vertex[i]] != ~0u) { kept.push_back(i); b.vertex.push_back(to[a.vertex[i]]); }
        for (auto [src, dst] : {std::pair<const Basis*, Basis*>{&a.pos, &b.pos}, {&a.nrm, &b.nrm}}) {
            dst->K = src->K;
            dst->coef = src->coef;
            dst->shape.reserve(size_t(src->K) * kept.size() * 3);
            for (int k = 0; k < src->K; ++k)
                for (size_t i : kept)
                    for (int c = 0; c < 3; ++c) dst->shape.push_back(src->shape[(size_t(k) * a.vertex.size() + i) * 3 + c]);
        }
    }
    part.outPos = part.pos = std::move(pos);
    part.outNrm = part.nrm = std::move(nrm);
    parts_.push_back(std::move(part));
}

void ShoulderFix::apply(const tumble::Mat3& Rthorax, const tumble::Mat3& RarmL, const tumble::Mat3& RarmR) {
    if (parts_.empty()) return;
    float feat[2][kFeat];
    features(Rthorax.transpose() * RarmL, feat[0]);
    features(Rthorax.transpose() * RarmR, feat[1]);
    for (int s = 0; s < 2; ++s)
        for (int i = 0; i < kFeat; ++i) feat[s][i] -= bindFeat_[s][i];

    for (Part& part : parts_) {
        for (int s = 0; s < 2; ++s) {
            const Patch& pa = part.arm[s];
            const size_t n = pa.vertex.size();
            auto run = [&](const Basis& b, const std::vector<float>& bind, std::vector<float>& out) {
                for (unsigned v : pa.vertex)
                    for (int c = 0; c < 3; ++c) out[v * 3 + c] = bind[v * 3 + c];
                for (int k = 0; k < b.K; ++k) {
                    float w = 0;
                    for (int i = 0; i < kFeat; ++i) w += feat[s][i] * b.coef[i * b.K + k];
                    const float* d = b.shape.data() + size_t(k) * n * 3;
                    for (size_t i = 0; i < n; ++i)
                        for (int c = 0; c < 3; ++c) out[pa.vertex[i] * 3 + c] += w * d[i * 3 + c];
                }
            };
            run(pa.pos, part.pos, part.outPos);
            run(pa.nrm, part.nrm, part.outNrm);
        }
        glBindBuffer(GL_ARRAY_BUFFER, part.vboPos);
        glBufferData(GL_ARRAY_BUFFER, part.outPos.size() * sizeof(float), part.outPos.data(), GL_STREAM_DRAW);
        glBindBuffer(GL_ARRAY_BUFFER, part.vboNrm);
        glBufferData(GL_ARRAY_BUFFER, part.outNrm.size() * sizeof(float), part.outNrm.data(), GL_STREAM_DRAW);
    }
    glBindBuffer(GL_ARRAY_BUFFER, 0);
}
