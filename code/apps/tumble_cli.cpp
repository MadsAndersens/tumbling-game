// Run a pass with the autopilot and print a per-skill report; optional frame dump.
// usage: tumble_cli [--frames out.json] [--speed v] [--dt step] [--no-adapt] skill1 skill2 ...
#include <cstdio>
#include <cstring>
#include <string>
#include "tumble/skills.hpp"
#include "tumble/io.hpp"
using namespace tumble;
int main(int argc, char** argv) {
    std::vector<SkillId> pass;
    std::string framesOut;
    double speed = 6.5, dt = 4e-4;  // same step as the tuner
    bool adapt = true;
    std::vector<std::pair<int, std::pair<std::string, double>>> sets;
    std::map<std::string, Params> tech;
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--frames") && i + 1 < argc) framesOut = argv[++i];
        else if (!strcmp(argv[i], "--speed") && i + 1 < argc) speed = atof(argv[++i]);
        else if (!strcmp(argv[i], "--dt") && i + 1 < argc) dt = atof(argv[++i]);
        else if (!strcmp(argv[i], "--no-adapt")) adapt = false;
        else if (!strcmp(argv[i], "--set") && i + 1 < argc) {
            std::string a = argv[++i]; auto d = a.find('.'), e = a.find('=');
            sets.push_back({std::stoi(a.substr(0, d)), {a.substr(d + 1, e - d - 1), std::stod(a.substr(e + 1))}});
        }
        else if (!strcmp(argv[i], "--no-clips")) PassController::useDefaultClips = false;
        else if (!strcmp(argv[i], "--clip") && i + 1 < argc) {   // --clip whip=path/to/whip.clip
            std::string a = argv[++i]; auto e = a.find('=');
            auto c = Clip::load(a.substr(e + 1));
            const std::string k = a.substr(0, e); const auto u = k.find("__");
            if (c && u != std::string::npos) PassController::setClip(skillFromName(k.substr(0, u)), skillFromName(k.substr(u + 2)), c);
            else if (c) PassController::setClip(skillFromName(k), c);
        }
        else if (!strcmp(argv[i], "--tech") && i + 1 < argc) {   // --tech round_off/key=val: technique override (guided as deployed)
            std::string a = argv[++i]; auto d = a.find('/'), e = a.find('=');
            tech[a.substr(0, d)][a.substr(d + 1, e - d - 1)] = std::stod(a.substr(e + 1));
        }
        else pass.push_back(skillFromName(argv[i]));
    }
    if (!tech.empty()) PassController::setTechniqueOverrides(tech);
    if (pass.empty()) pass = {SkillId::RoundOff, SkillId::BackHandspring, SkillId::BackLayout};
    Body body;
    Simulator sim(body);
    std::vector<Params> prm(pass.size() + 1);  // + landing
    for (auto& s : sets) prm[s.first][s.second.first] = s.second.second;
    PassController pc(sim, pass, prm);
    pc.adaptive = adapt;
    pc.reset(speed);
    std::vector<Frame> frames;
    pc.run(12.0, dt, framesOut.empty() ? nullptr : &frames);
    printReports(pc, stdout);
    if (!framesOut.empty()) writeFramesJson(framesOut, body, frames, pc);
    return pc.crashed() ? 1 : 0;
}
