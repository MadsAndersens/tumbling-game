#include "tumble/clip.hpp"
#include <algorithm>
#include <cstdio>
#include <fstream>
#include <sstream>

namespace tumble {

Pose ClipPhase::at(double s) const {
    if (samples.empty()) return {};
    if (samples.size() == 1) return samples[0];
    s = std::clamp(s, 0.0, 1.0) * (samples.size() - 1);
    const size_t j = std::min(samples.size() - 2, (size_t)s);
    return Pose::lerp(samples[j], samples[j + 1], s - j);
}

void ClipPhase::rootAt(double s, Vec3& p, Quat& q) const {
    if (!hasRoot()) { p = {}; q = {}; return; }
    if (rootP.size() == 1) { p = rootP[0]; q = rootQ[0]; return; }
    s = std::clamp(s, 0.0, 1.0) * (rootP.size() - 1);
    const size_t j = std::min(rootP.size() - 2, (size_t)s);
    const double f = s - j;
    p = rootP[j] + (rootP[j + 1] - rootP[j]) * f;
    Quat a = rootQ[j], b = rootQ[j + 1];
    if (a.w * b.w + a.x * b.x + a.y * b.y + a.z * b.z < 0) b = b * -1.0;
    q = (a * (1 - f) + b * f).normalized();   // nlerp: samples are close
}

std::shared_ptr<Clip> Clip::load(const std::string& path) {
    std::ifstream in(path);
    if (!in) { std::fprintf(stderr, "clip: cannot read %s\n", path.c_str()); return nullptr; }
    return parse(in, path);
}

std::shared_ptr<Clip> Clip::fromText(const char* text) {
    std::istringstream in(text);
    return parse(in, "(built-in)");
}

std::shared_ptr<Clip> Clip::parse(std::istream& in, const std::string& path) {
    auto c = std::make_shared<Clip>();
    std::string tag;
    in >> tag >> c->skill;
    const bool v2 = tag == "tumble-clip/2";   // lines: px py pz qw qx qy qz + 48 angles
    if (tag != "tumble-clip/1" && !v2) { std::fprintf(stderr, "clip: %s is not tumble-clip/1\n", path.c_str()); return nullptr; }
    std::string word;
    while (in >> word) {
        if (word != "phase") break;
        ClipPhase ph; int n = 0;
        in >> ph.kind >> ph.duration >> n;
        for (int i = 0; i < n; ++i) {
            Pose p;
            if (v2) {
                Vec3 rp; Quat rq;
                in >> rp.x >> rp.y >> rp.z >> rq.w >> rq.x >> rq.y >> rq.z;
                ph.rootP.push_back(rp); ph.rootQ.push_back(rq.normalized());
            }
            for (int sg = 0; sg < kNumSeg; ++sg) for (int k = 0; k < 3; ++k) in >> p.q[sg][k];
            p.q[0] = {0, 0, 0};   // root: not a joint
            ph.samples.push_back(p);
        }
        if (!in) { std::fprintf(stderr, "clip: %s truncated\n", path.c_str()); return nullptr; }
        c->phases.push_back(std::move(ph));
    }
    // clips made before the elbow had a forearm turn leave it at zero (palm up)
    bool turned = false;
    for (const auto& ph : c->phases) for (const auto& p : ph.samples) turned |= p.q[ElbowL].z != 0 || p.q[ElbowR].z != 0;
    if (!turned) for (auto& ph : c->phases) for (auto& p : ph.samples) p.q[ElbowL].z = p.q[ElbowR].z = kForearmNeutral;
    return c;
}

}  // namespace tumble
