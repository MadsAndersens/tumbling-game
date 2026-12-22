#pragma once
// Whole-body reference clip for one skill: joint-angle curves per phase
// (feet contact, air, hands contact, air), read from the table written by
// tools/clip2tab.py (from the video pipeline's clip JSON or a pose-tool edit).
// The engine follows the joint angles; where the body goes and how fast it
// spins stay with the physics (and contact guidance).
#include <memory>
#include <string>
#include <istream>
#include <vector>
#include "tumble/body.hpp"

namespace tumble {

struct ClipPhase {
    std::string kind;              // "feet", "hands" or "air"
    double duration = 0;           // s, in the source
    std::vector<Pose> samples;     // evenly spaced over the phase
    // root (pelvis origin, world, engine axes) per sample; empty if the clip
    // has none (tumble-clip/1)
    std::vector<Vec3> rootP;
    std::vector<Quat> rootQ;
    Pose at(double s) const;       // s in [0, 1]
    bool hasRoot() const { return rootP.size() == samples.size() && !rootP.empty(); }
    void rootAt(double s, Vec3& p, Quat& q) const;
};

struct Clip {
    std::string skill;
    std::vector<ClipPhase> phases;
    // nullptr (and a message on stderr) if the file can't be read
    static std::shared_ptr<Clip> load(const std::string& path);
    static std::shared_ptr<Clip> fromText(const char* text);
    static std::shared_ptr<Clip> parse(std::istream& in, const std::string& name);
};

}  // namespace tumble
