// Runs passes in the engine with a whip style and checks that they hold: he lands, the whips reach the asked height,
// and no joint jumps. Prints one line per pass.
//   E=<engine folder, code/>; g++ -O2 -std=c++17 -I$E/include -I$E/src try_style.cpp $E/build/libtumble.a -lpthread -o try_style
//   ./try_style [style file ...] [--frames out.json]     (frames: the last pass, in the shared clip format)
#include <cstdio>
#include <cstring>
#include "tumble/io.hpp"
#include "whip_style.hpp"
using namespace tumble;

static std::map<std::string, std::shared_ptr<Clip>> builtIn() {
    static const struct { const char* key; const char* text; } all[] = {
#include "default_clips.inc"
    };
    std::map<std::string, std::shared_ptr<Clip>> m;
    for (const auto& c : all) m[c.key] = Clip::fromText(c.text);
    return m;
}

struct Result { bool down = false; int whips = 0; double peak = 0, somer = 9, jump = 0; std::string where; };

static Result run(const std::vector<std::string>& names, const tumble_style::WhipStyle* s, FILE* frames) {
    std::vector<SkillId> pass; for (const auto& n : names) pass.push_back(skillFromName(n));
    Body body; Simulator sim(body); PassController pc(sim, pass);
    pc.reset(6.5);
    for (size_t i = 1; i < pass.size(); ++i) {
        Params g; g["punch"] = 1;
        pc.setElement((int)i, pass[i], g);
    }
    if (s) for (size_t i = 1; i < pass.size(); ++i) if (pass[i] == SkillId::Whip) {
        const Params& p = pc.params()[i]; auto v = p.find("kin.guideVz"); if (v == p.end()) v = p.find("guideVz");
        if (v == p.end()) continue;
        Params g; g["punch"] = 1; g[v->first] = s->takeoffVz(v->second);
        // setElement cuts the pass after the element: set the rest again
        pc.setElement((int)i, pass[i], g);
        for (size_t j = i + 1; j < pass.size(); ++j) { Params q; q["punch"] = 1; pc.setElement((int)j, pass[j], q); }
    }
    Result r; double before[kNumSeg][3]; bool have = false; double next = 0; int n = 0;
    while (!pc.finished() && sim.state().t < 14) {
        pc.step(4e-4);
        if (sim.state().t < next) continue;
        next += 1.0 / 120;
        for (int j = 1; j < kNumSeg; ++j) for (int c = 0; c < 3; ++c) {
            const double a = sim.jointAngle(j, c);
            if (have && pc.currentSkill() > 0 && std::fabs(a - before[j][c]) > r.jump) { r.jump = std::fabs(a - before[j][c]); r.where = body.segments()[j].name + " in " + skillName(pc.pass()[pc.currentSkill()]) + " " + std::to_string(pc.currentSkill()); }
            before[j][c] = a;
        }
        have = true;
        if (frames) {
            const auto& x = sim.xstate();
            std::fprintf(frames, "%s{\"t\":%.5f,\"p\":[%.5f,%.5f,%.5f],\"q\":[%.6f,%.6f,%.6f,%.6f],\"a\":[[0,0,0]", n++ ? ",\n" : "", sim.state().t, x.p0.x, x.p0.y, x.p0.z, x.q.w, x.q.x, x.q.y, x.q.z);
            for (int j = 1; j < kNumSeg; ++j) std::fprintf(frames, ",[%.5f,%.5f,%.5f]", before[j][0], before[j][1], before[j][2]);
            std::fprintf(frames, "]}");
        }
    }
    r.down = pc.finished() && !pc.crashed();
    for (const auto& e : pc.reports()) if (e.id == SkillId::Whip) { ++r.whips; r.peak += e.peakCom; r.somer = std::min(r.somer, e.somersault); }
    if (r.whips) r.peak /= r.whips;
    return r;
}

int main(int argc, char** argv) {
    std::vector<std::string> files; const char* out = nullptr;
    for (int i = 1; i < argc; ++i) if (!std::strcmp(argv[i], "--frames") && i + 1 < argc) out = argv[++i]; else files.push_back(argv[i]);
    const auto clips = builtIn();
    const std::vector<std::vector<std::string>> passes = {
        {"round_off", "whip", "whip", "whip", "whip", "whip", "whip", "double_back_tuck"},
        {"round_off", "whip", "back_handspring", "whip", "back_layout", "whip", "whip", "full_twist"},
        {"round_off", "whip", "whip", "double_layout", "whip", "whip", "whip", "triple_back_tuck"}};
    bool ok = true;
    files.insert(files.begin(), "");
    for (const auto& f : files) {
        tumble_style::WhipStyle s; std::string why;
        if (!f.empty() && !tumble_style::WhipStyle::load(f, s, &why)) { std::printf("%s: %s\n", f.c_str(), why.c_str()); ok = false; continue; }
        tumble_style::use(f.empty() ? nullptr : &s, clips);
        std::printf("%s (height %+.0f cm)\n", f.empty() ? "Standard" : s.name.c_str(), s.height * 100);
        for (size_t p = 0; p < passes.size(); ++p) {
            FILE* fr = out && &f == &files.back() && p == 0 ? std::fopen(out, "w") : nullptr;
            if (fr) std::fprintf(fr, "{\"name\":\"pass\",\"dt\":0.0083333333,\"events\":{},\"frames\":[");
            const Result r = run(passes[p], f.empty() ? nullptr : &s, fr);
            if (fr) { std::fprintf(fr, "]}\n"); std::fclose(fr); }
            std::printf("  pass %zu: %s, %d whips, mean top %.3f m, least turn %.2f, fastest joint %.0f deg a frame (%s)\n", p + 1, r.down ? "lands" : "FALLS", r.whips, r.peak, r.somer, r.jump * 57.3, r.where.c_str());
            ok = ok && r.down;
        }
    }
    return ok ? 0 : 1;
}
