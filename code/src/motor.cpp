#include "tumble/motor.hpp"
#include <algorithm>
#include <cmath>

namespace tumble {

MotorProgram::MotorProgram() : MotorProgram(Pose{}, 0) {}

MotorProgram::MotorProgram(const Pose& initial, double t0) : dofs_(kNumSeg * 3) {
    for (int j = 0; j < kNumSeg; ++j)
        for (int c = 0; c < 3; ++c) dofs_[j * 3 + c].push_back({t0 - 1e9, 0.0, initial[j][c], 0.0, initial[j][c]});
}

void MotorProgram::eval(const Seg& s, double t, double& q, double& v) {
    if (s.T < 0) { q = s.q0 + s.v0 * (t - s.t0); v = s.v0; return; }   // linear (setLinear)
    if (s.T == 0) { q = s.q1; v = 0; return; }
    if (t >= s.t0 + s.T) { q = s.q1 + s.v1 * (t - s.t0 - s.T); v = s.v1; return; }   // v1 = 0: hold
    double u = (t - s.t0) / s.T;
    // Before the start: extrapolate with the start rate, so central differences
    // across a restart (free -> prescribed) see a smooth trajectory.
    if (u <= 0) { q = s.q0 + s.v0 * (t - s.t0); v = s.v0; return; }
    // Cubic Hermite: p0=q0, m0=v0*T, p1=q1, m1=0
    double u2 = u * u, u3 = u2 * u;
    double h00 = 2 * u3 - 3 * u2 + 1, h10 = u3 - 2 * u2 + u, h01 = -2 * u3 + 3 * u2, h11 = u3 - u2;
    double d00 = 6 * u2 - 6 * u, d10 = 3 * u2 - 4 * u + 1, d01 = -6 * u2 + 6 * u, d11 = 3 * u2 - 2 * u;
    q = h00 * s.q0 + h10 * s.v0 * s.T + h01 * s.q1 + h11 * s.v1 * s.T;
    v = (d00 * s.q0 + d10 * s.v0 * s.T + d01 * s.q1 + d11 * s.v1 * s.T) / s.T;
}

const MotorProgram::Seg* MotorProgram::active(int idx, double t) const {
    const auto& v = dofs_[idx];
    for (auto it = v.rbegin(); it != v.rend(); ++it)
        if (it->t0 <= t) return &*it;
    return &v.front();
}

double MotorProgram::dof(int j, int c, double t) const {
    double q, v; eval(*active(j * 3 + c, t), t, q, v); return q;
}
double MotorProgram::dofRate(int j, int c, double t) const {
    double q, v; eval(*active(j * 3 + c, t), t, q, v); return v;
}

void MotorProgram::moveDof(int j, int c, double target, double t, double duration) {
    const int idx = j * 3 + c;
    double q, v;
    eval(*active(idx, t), t, q, v);
    // Peak speed of a rest-to-rest cubic is 1.5 * |dq| / T.
    double T = std::max(duration, 1.5 * std::fabs(target - q) / limits.maxSpeed);
    T = std::max(T, 1e-3);
    auto& list = dofs_[idx];
    // Remove transitions starting after t (they are being overridden).
    while (list.size() > 1 && list.back().t0 > t) list.pop_back();
    list.push_back({t, T, q, v, target});
}

void MotorProgram::setLinear(int j, int c, double t, double q, double v) {
    auto& list = dofs_[j * 3 + c];
    while (list.size() > 1 && list.back().t0 >= t) list.pop_back();
    list.push_back({t, -1.0, q, v, q});
}

void MotorProgram::setPose(const Pose& q, const Pose& v, double t) {
    for (int j = 1; j < kNumSeg; ++j) for (int c = 0; c < 3; ++c) setLinear(j, c, t, q[j][c], v[j][c]);
}

void MotorProgram::restartDof(int j, int c, double t, double q, double v, double duration) {
    const int idx = j * 3 + c;
    auto& list = dofs_[idx];
    const double target = list.back().q1;
    // The joint was not following this track (it was torque-driven), so the
    // old transitions are discarded: evaluation just before t must not see
    // them, or the bias accelerations get a spurious spike.
    list.clear();
    const double T = std::max({duration, 1.5 * std::fabs(target - q) / limits.maxSpeed, 1e-3});
    list.push_back({t, T, q, v, target});
}

void MotorProgram::moveTo(const Pose& target, double t, double duration, const std::vector<int>* joints) {
    if (joints) {
        for (int j : *joints) for (int c = 0; c < 3; ++c) moveDof(j, c, target[j][c], t, duration);
    } else {
        for (int j = 1; j < kNumSeg; ++j) for (int c = 0; c < 3; ++c) moveDof(j, c, target[j][c], t, duration);
    }
}

void MotorProgram::moveThrough(const Pose& target, const Pose& rate, double t, double duration, const std::vector<int>* joints) {
    auto one = [&](int j, int c) {
        auto& list = dofs_[j * 3 + c];
        double q, v;
        eval(*active(j * 3 + c, t), t, q, v);
        while (list.size() > 1 && list.back().t0 > t) list.pop_back();
        list.push_back({t, std::max(duration, 1e-4), q, v, target[j][c], rate[j][c]});
    };
    if (joints) { for (int j : *joints) for (int c = 0; c < 3; ++c) one(j, c); }
    else for (int j = 1; j < kNumSeg; ++j) for (int c = 0; c < 3; ++c) one(j, c);
}

Pose MotorProgram::pose(double t) const {
    Pose p;
    for (int j = 1; j < kNumSeg; ++j) for (int c = 0; c < 3; ++c) p[j][c] = dof(j, c, t);
    return p;
}
void MotorProgram::both(double t, Pose& p, Pose& v) const {
    for (int j = 1; j < kNumSeg; ++j) for (int c = 0; c < 3; ++c) eval(*active(j * 3 + c, t), t, p[j][c], v[j][c]);
}
Pose MotorProgram::velocity(double t) const {
    Pose p;
    for (int j = 1; j < kNumSeg; ++j) for (int c = 0; c < 3; ++c) p[j][c] = dofRate(j, c, t);
    return p;
}

void MotorProgram::prune(double tKeep) {
    for (auto& list : dofs_) {
        // keep the last transition starting at or before tKeep and everything after
        size_t keepFrom = 0;
        for (size_t i = 0; i < list.size(); ++i) if (list[i].t0 <= tKeep) keepFrom = i;
        if (keepFrom > 0) list.erase(list.begin(), list.begin() + keepFrom);
    }
}

}  // namespace tumble
