#include "scene.hpp"
#include "hall.hpp"
#include "shaders.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace gfx;

gfx::V3 srgb(float r, float g, float b) { auto f = [](float c) { return std::pow(c, 2.2f); }; return {f(r), f(g), f(b)}; }

void setM4(GLuint p, const char* n, const M4& m) { glUniformMatrix4fv(glGetUniformLocation(p, n), 1, GL_FALSE, m.data()); }
void setV3(GLuint p, const char* n, const V3& v) { glUniform3f(glGetUniformLocation(p, n), v.x, v.y, v.z); }
void setF(GLuint p, const char* n, float v) { glUniform1f(glGetUniformLocation(p, n), v); }
void setI(GLuint p, const char* n, int v) { glUniform1i(glGetUniformLocation(p, n), v); }

namespace {
V3 toV3(const tumble::Vec3& v) { return {float(v.x), float(v.y), float(v.z)}; }

}  // namespace

bool Renderer::init(std::string* err) {
    try {
        litProg_ = compileProgram(kLitVS, std::string(kCommon) + kLitFS);
        skinProg_ = compileProgram(kSkinVS, std::string(kCommon) + kSkinFS);
        shadowSkinProg_ = compileProgram(kShadowSkinVS, kShadowFS);
        postProg_ = compileProgram(kPostVS, kPostFS);
    } catch (const std::exception& e) {
        if (err) *err = e.what();
        return false;
    }
    {
        const char* glb = std::getenv("TUMBLE_FIGURE_GLB");   // test another figure
        const std::string path = glb ? glb : FIGURE_GLB;
        if (!figure_.load(path, err)) return false;
        // which figure this is (stale copies of the glb have shown an old model)
        std::string names;
        for (const auto& pt : figure_.parts) names += (names.empty() ? "" : ",") + pt.name;
        long bytes = 0;
        if (FILE* f = std::fopen(path.c_str(), "rb")) { std::fseek(f, 0, SEEK_END); bytes = std::ftell(f); std::fclose(f); }
        std::fprintf(stderr, "figure: %s (%.1f MB, %zu parts: %s)\n", path.c_str(), bytes / 1048576.0, figure_.parts.size(), names.c_str());
        std::string why;
        const std::string fix = path.substr(0, path.find_last_of("/\\") + 1) + "shoulder_correction.bin";
        if (!shoulderFix_.load(fix, figure_, &why)) std::fprintf(stderr, "no shoulder correction: %s\n", why.c_str());
    }
    bind_ = tumble_figure::bindFrames(body_);
    shadow_ = makeShadowTarget(2048);
    glGenVertexArrays(1, &fsVao_);
    buildEnvironment();
    buildHall(hall_);
    return crowd_.init(err);
}

void Renderer::resize(int w, int h) {
    if (w == w_ && h == h_) return;
    w_ = w; h_ = h;
    destroy(hdr_);
    destroy(resolve_);
    hdr_ = makeHdrTarget(w, h, 4);
    resolve_ = makeHdrTarget(w, h, 1);
}

void Renderer::buildEnvironment() {
    for (auto& p : env_) { glDeleteVertexArrays(1, &p.mesh.vao); glDeleteBuffers(1, &p.mesh.vbo); glDeleteBuffers(1, &p.mesh.ebo); }
    env_.clear();
    const Layout& L = layout;
    const float x0 = L.trackEnd - L.trackLen - L.runUp, x1 = L.trackEnd, xm = L.trackEnd + L.matLen;
    const float floorZ = -L.platform;
    const float hallX0 = x0 - 12, hallX1 = xm + 16, hallY = 22, hallH = 14;

    // Track + run-up top surface: fine grid so it can dip under the feet. The
    // run-up strip is narrower than the track (it is only run on) and has its
    // own colour in the shader (uv.x < 0).
    const float xs = x1 - L.trackLen, rw = L.runUpWid / 2;
    {
        MeshBuilder b;
        b.gridZ(xs, x1, -1.0f, 1.0f, 0.0f, int((x1 - xs) / 0.05f), 40, srgb(0.80f, 0.27f, 0.14f));
        b.gridZ(x0, xs, -rw, rw, 0.0f, int((xs - x0) / 0.05f), 32, srgb(0.80f, 0.27f, 0.14f));
        for (auto& v : b.v) { v.uv[0] = v.p[0] - xs; v.uv[1] = v.p[1]; }
        env_.push_back({b.build(), MatTrack, 0.9f});
    }
    {   // track skirt (sides and start), red fabric; the run-up's in dark blue
        MeshBuilder b;
        const V3 c = srgb(0.55f, 0.12f, 0.10f);
        b.quad({xs, -1, floorZ}, {x1, -1, floorZ}, {x1, -1, 0}, {xs, -1, 0}, c);
        b.quad({x1, 1, floorZ}, {xs, 1, floorZ}, {xs, 1, 0}, {x1, 1, 0}, c);
        b.quad({xs, 1, floorZ}, {xs, rw, floorZ}, {xs, rw, 0}, {xs, 1, 0}, c);
        b.quad({xs, -rw, floorZ}, {xs, -1, floorZ}, {xs, -1, 0}, {xs, -rw, 0}, c);
        const V3 cb = srgb(0.08f, 0.14f, 0.32f);
        b.quad({x0, -rw, floorZ}, {xs, -rw, floorZ}, {xs, -rw, 0}, {x0, -rw, 0}, cb);
        b.quad({xs, rw, floorZ}, {x0, rw, floorZ}, {x0, rw, 0}, {xs, rw, 0}, cb);
        b.quad({x0, rw, floorZ}, {x0, -rw, floorZ}, {x0, -rw, 0}, {x0, rw, 0}, cb);
        env_.push_back({b.build(), MatSkirt, 1.0f});
    }
    // Landing mat: top grid in mat-local uv (x from the track end, y across).
    {
        MeshBuilder b;
        const int nx = int(L.matLen / 0.03f), ny = int(L.matWid / 0.03f);
        b.gridZ(x1, xm, -L.matWid / 2, L.matWid / 2, 0.0f, nx, ny, srgb(0.92f, 0.87f, 0.70f));
        for (auto& v : b.v) { v.uv[0] = v.p[0] - x1; v.uv[1] = v.p[1]; }
        env_.push_back({b.build(), MatLanding, 0.55f});
        MeshBuilder s;   // sides: vinyl, slightly rounded look via darker band
        const V3 c = srgb(0.70f, 0.14f, 0.12f);
        const float w = L.matWid / 2;
        s.quad({x1, -w, floorZ}, {xm, -w, floorZ}, {xm, -w, 0}, {x1, -w, 0}, c);
        s.quad({xm, w, floorZ}, {x1, w, floorZ}, {x1, w, 0}, {xm, w, 0}, c);
        s.quad({xm, -w, floorZ}, {xm, w, floorZ}, {xm, w, 0}, {xm, -w, 0}, c);
        env_.push_back({s.build(), MatPlain, 0.45f});
    }
    // Safety mats beside the track (FIG safety zone): light grey, 5 cm on the floor.
    {
        MeshBuilder b;
        const V3 c = srgb(0.55f, 0.55f, 0.58f);
        for (float side : {-1.f, 1.f}) {
            const float ya = side < 0 ? -3.0f : 1.0f, yb = side < 0 ? -1.0f : 3.0f;
            for (float x = x0 + 4; x < x1 - 0.1f; x += 2.0f)
                b.box({x + 0.005f, ya + 0.005f, floorZ}, {std::min(x + 2.0f, x1) - 0.005f, yb - 0.005f, floorZ + 0.05f}, c);
        }
        env_.push_back({b.build(), MatSafety, 0.7f});
    }
    // Surround mats round the landing mat: red and white blocks.
    {
        MeshBuilder b;
        const float w = L.matWid / 2;
        int k = 0;
        for (float x = x1 - 2.0f; x < xm + 2.0f - 0.01f; x += 1.0f, ++k)
            for (float side : {-1.f, 1.f}) {
                const V3 c = (k % 2) ? srgb(0.70f, 0.11f, 0.11f) : srgb(0.75f, 0.12f, 0.12f);   // solid red blocks (QA v6)
                const float h = x < x1 ? 0.12f : 0.22f;
                const float ya = side < 0 ? -w - 1.0f : w, yb = side < 0 ? -w : w + 1.0f;
                b.box({x + 0.01f, ya + 0.01f, floorZ}, {x + 0.99f, yb - 0.01f, floorZ + h}, c);
            }
        for (float y = -w - 1.0f; y < w + 1.0f - 0.01f; y += 1.0f, ++k) {
            const V3 c = (k % 2) ? srgb(0.70f, 0.11f, 0.11f) : srgb(0.75f, 0.12f, 0.12f);   // solid red blocks (QA v6)
            b.box({xm + 0.01f, y + 0.01f, floorZ}, {xm + 1.2f, y + 0.99f, floorZ + 0.22f}, c);
        }
        env_.push_back({b.build(), MatSafety, 0.7f});
    }
}

void Renderer::setFrameUniforms(GLuint p, const Sample& s, const Camera& c, const M4& vp, const M4& lightVP) {
    glUseProgram(p);
    setM4(p, "uVP", vp);
    setM4(p, "uLightVP", lightVP);
    setV3(p, "uEye", c.eye);
    setV3(p, "uKeyDir", keyDir);
    {
        static const char* kf = std::getenv("TUMBLE_KEYFIG");   // test: figure key light scale
        const float k = p == skinProg_ ? (kf ? float(std::atof(kf)) : 0.95f) : 1.f;
        setV3(p, "uKeyCol", V3{3.4f * k, 3.25f * k, 3.0f * k});
    }
    setV3(p, "uFillDir", normalize(V3{-0.3f, 1.0f, 0.3f}));
    {
        const float f = p == skinProg_ ? 0.6f : 1.f;   // less fill on the figure: more form (figure thread's light proposal)
        setV3(p, "uFillCol", V3{0.55f * f, 0.57f * f, 0.62f * f});
    }
    setV3(p, "uRimDir", normalize(V3{0.2f, -1.0f, 0.6f}));
    setV3(p, "uRimCol", V3{1.7f, 1.75f, 1.9f});
    setV3(p, "uSkyCol", V3{0.34f, 0.35f, 0.38f});
    setF(p, "uAmbScale", p == skinProg_ ? ambFig_ : 1.f);
    setV3(p, "uGroundCol", V3{0.10f, 0.11f, 0.15f});
    setV3(p, "uFogCol", V3{0.09f, 0.095f, 0.11f});
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, shadow_.depth);
    setI(p, "uShadow", 0);
    // occluder spheres for contact AO: one per segment at its centre
    float occ[16 * 4];
    for (int i = 0; i < tumble::kNumSeg; ++i) {
        const auto& sg = body_.segments()[i];
        const tumble::Vec3 cpos = s.o[i] + s.R[i] * sg.com;
        static const float rad[16] = {0.14f, 0.12f, 0.15f, 0.10f, 0.05f, 0.04f, 0.04f, 0.05f, 0.04f, 0.04f, 0.08f, 0.055f, 0.045f, 0.08f, 0.055f, 0.045f};
        occ[i * 4 + 0] = float(cpos.x); occ[i * 4 + 1] = float(cpos.y); occ[i * 4 + 2] = float(cpos.z); occ[i * 4 + 3] = rad[i];
    }
    glUniform4fv(glGetUniformLocation(p, "uOcc"), 16, occ);
    setI(p, "uNumOcc", 16);
}

void Renderer::draw(const Sample& s, const Camera& c) {
    // ---- bones from the physics frames
    tumble::Kinematics k;
    k.R = s.R;
    k.origin = s.o;
    // Forearm turn (elbow rot): taken off the forearm bone here and given back
    // in the vertex shader, growing from the elbow to the wrist. Palm down is
    // up to about 200 deg from palm up, so the angle is kept on that side of
    // the full circle.
    float turn[4] = {0, 0, 0, 0};
    for (int side = 0; side < 2; ++side) {
        const int ua = side ? tumble::UpperArmR : tumble::UpperArmL, fa = ua + 1;
        const auto q = tumble_figure::detail::quatOf(s.R[ua].transpose() * s.R[fa]);
        double a = 2 * std::atan2(q.z, q.w);                       // about the forearm's long axis
        const double inward = side ? 1 : -1;                       // sign of palm down
        while (a * inward < -1.2) a += inward * 2 * tumble::kPi;
        while (a * inward > 2 * tumble::kPi - 1.2) a -= inward * 2 * tumble::kPi;
        turn[side] = float(a);
        k.R[fa] = s.R[fa] * tumble::rotZ(-a);
    }
    turn[2] = float(1.0 / tumble::norm(bind_.o[tumble::HandL] - bind_.o[tumble::ForearmL]));
    const auto sk = tumble_figure::skinMatrices(k, bind_);
    // Skin matrices are rigid (rotation + translation): convert each to a unit
    // dual quaternion (real = rotation, dual = 0.5 * t * real).
    float mats[tumble_figure::kNumBones * 16];
    for (int i = 0; i < tumble_figure::kNumBones; ++i) std::memcpy(mats + i * 16, sk[i].data(), 64);
    float bones[tumble_figure::kNumBones * 8];
    for (int i = 0; i < tumble_figure::kNumBones; ++i) {
        const auto& m = sk[i];   // column-major
        tumble::Mat3 R;
        for (int r = 0; r < 3; ++r)
            for (int c = 0; c < 3; ++c) R(r, c) = m[c * 4 + r];
        const auto q = tumble_figure::detail::quatOf(R);
        const double n = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        const double qx = q.x / n, qy = q.y / n, qz = q.z / n, qw = q.w / n;
        const double tx = m[12], ty = m[13], tz = m[14];
        // dual = 0.5 * (t, 0) * q
        const double dx = 0.5 * (tx * qw + ty * qz - tz * qy);
        const double dy = 0.5 * (-tx * qz + ty * qw + tz * qx);
        const double dz = 0.5 * (tx * qy - ty * qx + tz * qw);
        const double dw = -0.5 * (tx * qx + ty * qy + tz * qz);
        const float v[8] = {float(qx), float(qy), float(qz), float(qw), float(dx), float(dy), float(dz), float(dw)};
        std::memcpy(bones + i * 8, v, sizeof v);
    }
    {
        // Align every bone's dual quaternion with its parent's (parents first),
        // walking pelvis -> spine, thorax -> shoulder helper -> upper arm ->
        // elbow helper -> forearm -> hand, pelvis -> hip helper -> thigh -> knee
        // helper -> shank -> foot. Adjacent bones on this chain are < 90 deg apart.
        // 24, 25 = toe_l, toe_r (figure v5+, visual toe bend) under the feet.
        static const int parent[28] = {-1, 0, 1, 2, 16, 18, 5, 17, 19, 8, 20, 22, 11, 21, 23, 14,
                                       2, 2, 4, 7, 0, 0, 10, 13, tumble::FootL, tumble::FootR, tumble::Thorax, tumble::Thorax};
        static const int order[28] = {0, 1, 2, 3, 16, 17, 4, 7, 18, 19, 5, 8, 6, 9, 20, 21, 10, 13, 22, 23, 11, 14, 12, 15, 24, 25, 26, 27};
        static_assert(tumble_figure::kNumBones <= 28, "extend the DQS parent table for the new bones");
        for (int i : order) {
            if (i >= tumble_figure::kNumBones) continue;
            const int p = parent[i];
            if (p < 0) continue;
            const float* a = bones + p * 8;
            float* b = bones + i * 8;
            float full[4];
            if (i == tumble::HandL || i == tumble::HandR) {   // the hand agrees with the fully turned end of its forearm
                const int side = i == tumble::HandR;
                const tumble::Vec3 ax = bind_.R[p].col(2);
                const float h = 0.5f * turn[side], sn = std::sin(h), q[4] = {float(ax.x) * sn, float(ax.y) * sn, float(ax.z) * sn, std::cos(h)};
                full[0] = a[3] * q[0] + q[3] * a[0] + a[1] * q[2] - a[2] * q[1];
                full[1] = a[3] * q[1] + q[3] * a[1] + a[2] * q[0] - a[0] * q[2];
                full[2] = a[3] * q[2] + q[3] * a[2] + a[0] * q[1] - a[1] * q[0];
                full[3] = a[3] * q[3] - a[0] * q[0] - a[1] * q[1] - a[2] * q[2];
                a = full;
            }
            if (i == 16 || i == 17) {
                // The shoulder turns through more than 180 deg (arm from behind the back to past
                // the ears). Compared with the chest, the blend would jump to the other way round
                // as the arm passes vertical; compared with an arm held forward (flexion 1.5,
                // abduction 0.3, turn -0.6 rad, chest to shoulder helper, xyzw) it never does.
                const float m = i == 16 ? 1.f : -1.f;
                const float q[4] = {-0.05143691f * m, -0.36460352f, -0.14696713f * m, 0.91805183f};
                full[0] = a[3] * q[0] + q[3] * a[0] + a[1] * q[2] - a[2] * q[1];
                full[1] = a[3] * q[1] + q[3] * a[1] + a[2] * q[0] - a[0] * q[2];
                full[2] = a[3] * q[2] + q[3] * a[2] + a[0] * q[1] - a[1] * q[0];
                full[3] = a[3] * q[3] - a[0] * q[0] - a[1] * q[1] - a[2] * q[2];
                a = full;
            }
            if (a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3] < 0.f)
                for (int k = 0; k < 8; ++k) b[k] = -b[k];
        }
    }

    const float aspect = float(w_) / float(h_);
    const M4 view = lookAt(c.eye, c.at, {0, 0, 1});
    const M4 proj = perspective(c.fovy, aspect, c.znear, 200.f);
    const M4 vp = proj * view;
    // Shadow camera: orthographic box around the athlete along the key light.
    const V3 centre = toV3(s.com);
    const M4 lview = lookAt(centre + keyDir * 8.f, centre, {1, 0, 0});
    const M4 lightVP = ortho(-2.6f, 2.6f, -2.6f, 2.6f, 1.f, 16.f) * lview;
    // hand shapes (figure morph targets): flat and spread as a hand comes
    // down onto the floor and through support, a loose fist in the sprint,
    // relaxed otherwise. Both follow continuous signals, so no easing state.
    float hand[4] = {0, 0, 0, 0};
    {
        auto sm = [](double a, double b, double x) { const double t = std::clamp((x - a) / (b - a), 0.0, 1.0); return float(t * t * (3 - 2 * t)); };
        const float fl = 1 - sm(0.12, 0.40, s.o[tumble::HandL].z), fr = 1 - sm(0.12, 0.40, s.o[tumble::HandR].z);
        const float run = 0.8f * s.fist;
        hand[0] = fl; hand[1] = fr;
        hand[2] = run * (1 - fl); hand[3] = run * (1 - fr);
        if (std::getenv("TUMBLE_NO_HANDS")) hand[0] = hand[1] = hand[2] = hand[3] = 0;
    }

    shoulderFix_.apply(s.R[tumble::Thorax], s.R[tumble::UpperArmL], s.R[tumble::UpperArmR]);

    // ---- shadow pass
    glBindFramebuffer(GL_FRAMEBUFFER, shadow_.fbo);
    glViewport(0, 0, shadow_.w, shadow_.h);
    glClear(GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glUseProgram(shadowSkinProg_);
    const tumble::Vec3 elb[2] = {bind_.o[tumble::ForearmL], bind_.o[tumble::ForearmR]};
    const tumble::Vec3 fax[2] = {bind_.R[tumble::ForearmL].col(2), bind_.R[tumble::ForearmR].col(2)};
    const float elbow[6] = {float(elb[0].x), float(elb[0].y), float(elb[0].z), float(elb[1].x), float(elb[1].y), float(elb[1].z)};
    const float foreAxis[6] = {float(fax[0].x), float(fax[0].y), float(fax[0].z), float(fax[1].x), float(fax[1].y), float(fax[1].z)};
    auto setTurn = [&](GLuint p) {
        glUniform4fv(glGetUniformLocation(p, "uTurn"), 1, turn);
        glUniform3fv(glGetUniformLocation(p, "uElbow"), 2, elbow);
        glUniform3fv(glGetUniformLocation(p, "uForeAxis"), 2, foreAxis);
    };
    setTurn(shadowSkinProg_);
    glUniform4fv(glGetUniformLocation(shadowSkinProg_, "uHand"), 1, hand);
    glUniform4fv(glGetUniformLocation(shadowSkinProg_, "uDQ"), tumble_figure::kNumBones * 2, bones);
    glUniformMatrix4fv(glGetUniformLocation(shadowSkinProg_, "uBones"), tumble_figure::kNumBones, GL_FALSE, mats);
    setF(shadowSkinProg_, "uDQMix", 1.f);   // same shape as the body, forearm turn included
    setM4(shadowSkinProg_, "uLightVP", lightVP);
    for (const auto& part : figure_.parts) {
        glBindVertexArray(part.vao);
        glDrawElements(GL_TRIANGLES, part.count, GL_UNSIGNED_INT, nullptr);
    }

    // ---- main pass (HDR, MSAA)
    glBindFramebuffer(GL_FRAMEBUFFER, hdr_.fbo);
    glViewport(0, 0, w_, h_);
    glClearColor(0.4f, 0.4f, 0.42f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    glEnable(GL_DEPTH_TEST);

    // environment
    setFrameUniforms(litProg_, s, c, vp, lightVP);
    {
        // contact points pressing into the track / mat
        float press[16 * 4] = {};
        int n = 0;
        for (size_t j = 0; j < s.cp.size() && n < 16; ++j) {
            const float depth = float(-s.cp[j].z);
            if (depth <= 0.f) continue;
            press[n * 4 + 0] = float(s.cp[j].x); press[n * 4 + 1] = float(s.cp[j].y); press[n * 4 + 2] = depth;
            ++n;
        }
        glUniform4fv(glGetUniformLocation(litProg_, "uPress"), 16, press);
        setI(litProg_, "uNumPress", n);
        // foam dish: centre between the feet, depth = engine mat depression
        float dish[4] = {0, 0, 0, 0};
        if (s.sMat > 1e-4f) {
            double sx = 0, sy = 0, ymin = 1e9, ymax = -1e9; int m = 0;
            for (size_t j = 0; j < s.cp.size(); ++j)
                if (s.cp[j].z < 0.02) { sx += s.cp[j].x; sy += s.cp[j].y; ymin = std::min(ymin, s.cp[j].y); ymax = std::max(ymax, s.cp[j].y); ++m; }
            if (m) { dish[0] = float(sx / m); dish[1] = float(sy / m); dish[2] = s.sMat; dish[3] = float(0.5 * (ymax - ymin)); }
        }
        glUniform4fv(glGetUniformLocation(litProg_, "uDish"), 1, dish);
    }
    glEnable(GL_CULL_FACE);
    glCullFace(GL_BACK);
    // the hall stands still relative to the start of the run-up
    const V3 hallOff{layout.trackEnd - layout.trackLen - layout.runUp - kHallStart, 0, 0};
    for (const auto* list : {&env_, &hall_}) for (const auto& p : *list) {
        setV3(litProg_, "uHallOff", list == &hall_ ? hallOff : V3{});
        glActiveTexture(GL_TEXTURE7);
        glBindTexture(GL_TEXTURE_2D, p.tex);
        glActiveTexture(GL_TEXTURE0);
        setI(litProg_, "uTex", 7);
        setF(litProg_, "uEmissive", p.emissive);
        setI(litProg_, "uMaterial", p.material);
        setF(litProg_, "uRough", p.roughness);
        setI(litProg_, "uDeform", p.material == MatTrack ? 1 : (p.material == MatLanding ? 2 : 0));
        if (p.twoSided) glDisable(GL_CULL_FACE); else glEnable(GL_CULL_FACE);
        p.mesh.draw();
    }

    // people
    {
        FrameCtx f;
        f.vp = vp; f.eye = c.eye; f.hallOff = hallOff;
        f.setLighting = [&](GLuint p) { setFrameUniforms(p, s, c, vp, lightVP); };
        crowd_.draw(f);
    }

    // figure
    glCullFace(GL_BACK);
    setFrameUniforms(skinProg_, s, c, vp, lightVP);
    glUniform4fv(glGetUniformLocation(skinProg_, "uDQ"), tumble_figure::kNumBones * 2, bones);
    glUniform4fv(glGetUniformLocation(skinProg_, "uHand"), 1, hand);
    setTurn(skinProg_);
    glUniformMatrix4fv(glGetUniformLocation(skinProg_, "uBones"), tumble_figure::kNumBones, GL_FALSE, mats);
    for (const auto& part : figure_.parts) {
        int kind = 0;
        if (part.name == "singlet") kind = 1;
        else if (part.name == "shorts") kind = 2;
        else if (part.name == "hair") kind = 3;
        else if (part.name == "eyes") kind = 4;
        setI(skinProg_, "uKind", kind);
        setV3(skinProg_, "uBase", part.base);
        setF(skinProg_, "uRough", part.roughness);
        setF(skinProg_, "uInflate", 0.f);
        {
            const GLuint tex[3] = {part.texBase, part.texNormal, part.texORM};
            const char* sam[3] = {"uTexBase", "uTexNormal", "uTexORM"};
            const char* has[3] = {"uHasBase", "uHasNormal", "uHasORM"};
            for (int u = 0; u < 3; ++u) {
                glActiveTexture(GL_TEXTURE4 + u);
                glBindTexture(GL_TEXTURE_2D, tex[u]);
                setI(skinProg_, sam[u], 4 + u);
                setI(skinProg_, has[u], tex[u] != 0);
            }
            glActiveTexture(GL_TEXTURE0);
            static const char* ns = std::getenv("TUMBLE_NMAP_SCALE");   // test: scale normal maps
            setF(skinProg_, "uNormalScale", part.normalScale * (ns ? float(std::atof(ns)) : 1.f));
            setF(skinProg_, "uAOStrength", part.aoStrength);
            setF(skinProg_, "uAlphaCutoff", part.alphaCutoff);
        }
        {
            static const char* env = std::getenv("TUMBLE_DQ");   // test override: "body,clothes" mix
            float mb = 1.f, mc = 1.f;   // dual quaternion skinning everywhere (TUMBLE_DQ=0,0 for linear blend)
            if (env) std::sscanf(env, "%f,%f", &mb, &mc);
            setF(skinProg_, "uDQMix", kind == 0 || kind == 4 ? mb : mc);
        }
        if (part.doubleSided) glDisable(GL_CULL_FACE); else glEnable(GL_CULL_FACE);
        glBindVertexArray(part.vao);
        glDrawElements(GL_TRIANGLES, part.count, GL_UNSIGNED_INT, nullptr);
    }

    // ---- resolve + tonemap
    glBindFramebuffer(GL_READ_FRAMEBUFFER, hdr_.fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, resolve_.fbo);
    glBlitFramebuffer(0, 0, w_, h_, 0, 0, w_, h_, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT, GL_NEAREST);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, w_, h_);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);
    glUseProgram(postProg_);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, resolve_.color);
    setI(postProg_, "uTex", 0);
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, resolve_.depth);
    setI(postProg_, "uDepth", 1);
    setF(postProg_, "uFocus", length(toV3(s.com) - c.eye));
    glUniform2f(glGetUniformLocation(postProg_, "uNearFar"), c.znear, 200.f);
    setF(postProg_, "uMaxCoc", std::getenv("NO_DOF") ? 0.f : h_ / 110.f);
    static const float expo = std::getenv("TUMBLE_EXPOSURE") ? float(std::atof(std::getenv("TUMBLE_EXPOSURE"))) : 0.9f;
    setF(postProg_, "uExposure", expo);
    glBindVertexArray(fsVao_);
    glDrawArrays(GL_TRIANGLES, 0, 3);
}

std::vector<unsigned char> Renderer::readPixels() const {
    std::vector<unsigned char> px(size_t(w_) * h_ * 3);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w_, h_, GL_RGB, GL_UNSIGNED_BYTE, px.data());
    return px;
}