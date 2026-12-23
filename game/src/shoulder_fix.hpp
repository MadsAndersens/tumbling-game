// Pose-driven correction of the shoulder and armpit (skin and singlet).
//
// Skinning alone folds the armpit into a shelf when an arm goes overhead. The
// wanted shape was made in Blender (relaxed skin over many arm poses, see
// tumbling/blender_test/README.md in the project files) and stored next to the glb as
// shoulder_correction.bin: per arm, bind-space offsets that are a small basis
// times weights, where the weights are linear in the arm's rotation in the
// chest frame. The offsets are added to the bind pose before skinning.
#pragma once
#include <string>
#include <vector>
#include "figure_mesh.hpp"
#include "tumble/body.hpp"

class ShoulderFix {
public:
    // Reads the file and keeps the bind-pose data of the parts it changes.
    // False (and no correction) if it is missing or made for another glb.
    bool load(const std::string& path, FigureMesh& mesh, std::string* err);
    // Another part follows the skin of `leader`: its vertex to[v] moves as vertex v
    // of the leader does (~0u: v is not in it). pos, nrm: its bind pose.
    void follow(const std::string& leader, const FigurePart& part, const std::vector<unsigned>& to, std::vector<float> pos, std::vector<float> nrm);
    // Updates the vertex buffers for the current pose.
    void apply(const tumble::Mat3& Rthorax, const tumble::Mat3& RarmL, const tumble::Mat3& RarmR);

private:
    static constexpr int kFeat = 24;
    struct Basis {                      // offsets of n vertices, K shapes
        int K = 0;
        std::vector<float> coef;        // kFeat x K
        std::vector<float> shape;       // K x n x 3
    };
    struct Patch {
        std::vector<unsigned> vertex;   // glb vertex numbers
        Basis pos, nrm;
    };
    struct Part {
        std::string name;
        GLuint vboPos = 0, vboNrm = 0;
        std::vector<float> pos, nrm;    // bind pose
        std::vector<float> outPos, outNrm;
        Patch arm[2];
    };
    std::vector<Part> parts_;
    float bindFeat_[2][kFeat] = {};
};
