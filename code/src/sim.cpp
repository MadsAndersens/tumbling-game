#include <cstdio>
#include <cstdlib>
#include "tumble/sim.hpp"
#include <algorithm>
#include <cmath>

namespace tumble {

namespace {
// Solve A x = b (n x n, row-major) by Gaussian elimination with partial pivoting.
void solve(std::vector<double>& A, std::vector<double>& b, int n) {
    for (int c = 0; c < n; ++c) {
        int piv = c;
        for (int r = c + 1; r < n; ++r) if (std::fabs(A[r * n + c]) > std::fabs(A[piv * n + c])) piv = r;
        if (piv != c) { for (int k = 0; k < n; ++k) std::swap(A[c * n + k], A[piv * n + k]); std::swap(b[c], b[piv]); }
        const double d = A[c * n + c];
        for (int r = c + 1; r < n; ++r) {
            const double f = A[r * n + c] / d;
            if (f == 0) continue;
            for (int k = c; k < n; ++k) A[r * n + k] -= f * A[c * n + k];
            b[r] -= f * b[c];
        }
    }
    for (int r = n - 1; r >= 0; --r) {
        double v = b[r];
        for (int k = r + 1; k < n; ++k) v -= A[r * n + k] * b[k];
        b[r] = v / A[r * n + r];
    }
}
Quat expStep(const Quat& q, const Vec3& w, double h) {
    const double a = norm(w) * h;
    if (std::fabs(a) < 1e-14) return q;
    return (Quat::fromAxisAngle(w, a) * q).normalized();
}
bool isHandSeg(int s) { return s == HandL || s == HandR; }
}  // namespace

Simulator::Simulator(const Body& body, TrackParams track, bool torqueDrivenLegs)
    : body_(body), track_(track), motor_(standingPose(), 0), cs_(body.contacts().size()) {
    if (torqueDrivenLegs) free_ = {HipL, KneeL, AnkleL, HipR, KneeR, AnkleR};
    x_.qf.assign(free_.size(), 0.0);
    x_.qfd.assign(free_.size(), 0.0);
    x_.qce.assign(free_.size(), 0.0);
    lastTau_.assign(free_.size(), 0.0);
    refresh();
}

bool Simulator::isFree(int j) const {
    for (int f : free_) if (f == j) return true;
    return false;
}

void Simulator::setJointFree(int j, bool free) {
    if (free == isFree(j)) return;
    if (free) {
        free_.push_back(j);
        x_.qf.push_back(motor_.dof(j, 0, x_.t));
        x_.qfd.push_back(motor_.dofRate(j, 0, x_.t));
        x_.qce.push_back(x_.qf.back());
        lastTau_.push_back(0.0);
    } else {
        size_t i = 0;
        while (free_[i] != j) ++i;
        motor_.restartDof(j, 0, x_.t, x_.qf[i], x_.qfd[i], 0.05);
        free_.erase(free_.begin() + i);
        x_.qf.erase(x_.qf.begin() + i);
        x_.qfd.erase(x_.qfd.begin() + i);
        x_.qce.erase(x_.qce.begin() + i);
        lastTau_.erase(lastTau_.begin() + i);
    }
    refresh();
}

Pose Simulator::currentPose(const XState& x, Pose* rates, bool withPrescribedRates) const {
    Pose p;
    if (rates && withPrescribedRates) motor_.both(x.t, p, *rates);
    else { p = motor_.pose(x.t); if (rates) *rates = Pose{}; }
    for (size_t i = 0; i < free_.size(); ++i) {
        p[free_[i]].x = x.qf[i];
        if (rates) (*rates)[free_[i]].x = x.qfd[i];
    }
    return p;
}

double Simulator::jointAngle(int j, int c) const {
    for (size_t i = 0; i < free_.size(); ++i) if (free_[i] == j && c == 0) return x_.qf[i];
    return motor_.dof(j, c, x_.t);
}
double Simulator::jointRate(int j, int c) const {
    for (size_t i = 0; i < free_.size(); ++i) if (free_[i] == j && c == 0) return x_.qfd[i];
    return motor_.dofRate(j, c, x_.t);
}

void Simulator::kinAt(const XState& x, bool withPrescribedRates, Kinematics& k, bool points) const {
    const auto& segs = body_.segments();
    Pose pd;
    const Pose p = currentPose(x, &pd, withPrescribedRates);
    const Mat3 R0 = x.q.toMat();
    std::array<Vec3, kNumSeg> vo;
    k.R[Pelvis] = R0; k.origin[Pelvis] = x.p0; k.segOmega[Pelvis] = x.w0; vo[Pelvis] = x.v0;
    for (int i = 1; i < kNumSeg; ++i) {
        const int par = segs[i].parent;
        const Vec3 arm = k.R[par] * segs[i].jointPos;
        k.origin[i] = k.origin[par] + arm;
        vo[i] = vo[par] + cross(k.segOmega[par], arm);
        Mat3 R; Vec3 w;
        Body::jointTurn(i, p[i], pd[i], R, w);
        k.R[i] = k.R[par] * R;
        k.segOmega[i] = k.segOmega[par] + k.R[par] * w;
    }
    const double M = body_.totalMass();
    Vec3 com, vcom;
    for (int i = 0; i < kNumSeg; ++i) {
        const Vec3 r = k.R[i] * segs[i].com;
        k.segCom[i] = k.origin[i] + r;
        k.segVel[i] = vo[i] + cross(k.segOmega[i], r);
        com += k.segCom[i] * segs[i].mass;
        vcom += k.segVel[i] * segs[i].mass;
    }
    k.com = com / M;
    Mat3 I;
    for (int i = 0; i < kNumSeg; ++i)
        I += k.R[i] * segs[i].inertia * k.R[i].transpose() + pointInertia(segs[i].mass, k.segCom[i] - k.com);
    k.inertia = I;
    k.omegaRoot = x.w0;
    if (!points) return;
    const auto& cps = body_.contacts();
    k.cp.resize(cps.size());
    k.cpVel.resize(cps.size());
    for (size_t j = 0; j < cps.size(); ++j) {
        const int sg = cps[j].seg;
        const Vec3 r = k.R[sg] * cps[j].local;
        k.cp[j] = k.origin[sg] + r;
        k.cpVel[j] = vo[sg] + cross(k.segOmega[sg], r);
    }
    (void)vcom;
}

Kinematics Simulator::kinematics() const {
    Kinematics k;
    kinAt(x_, true, k);
    return k;
}

// Feet: every foot contact point presses on the track through a stiff local
// spring (sole / heel pad, kSole); the track surface itself is one lumped
// damped spring (Yeadon & King 2002) shared by all points. The floor
// depression s solves  kTrack * s = sum_i kSole * max(0, d_i - s)  where d_i is
// how far point i is below the undeformed surface. This is a conservative
// series-spring system, continuous as points touch down and lift off.
void Simulator::footSolve(const Kinematics& k, double sMat, std::vector<double>& f, double& sDep, double& vFloor) const {
    const auto& cps = body_.contacts();
    f.assign(cps.size(), 0.0);
    std::vector<std::pair<double, int>> d;
    for (size_t j = 0; j < cps.size(); ++j)
        if (cps[j].seg != HandL && cps[j].seg != HandR && k.cp[j].z < 0) d.push_back({-k.cp[j].z, (int)j});
    sDep = 0; vFloor = 0;
    if (onMat_) {
        // mat: surface depression is a state (see TrackParams)
        sDep = sMat;
        double ftot = 0;
        for (auto& e : d) { f[e.second] = track_.kSole * std::max(0.0, e.first - sMat); ftot += f[e.second]; }
        if (ftot > 0) for (auto& e : d) vFloor += k.cpVel[e.second].z * f[e.second] / ftot;
        return;
    }
    if (d.empty()) return;
    std::sort(d.begin(), d.end(), [](auto& a, auto& b) { return a.first > b.first; });
    const double kt = onMat_ ? track_.kMat : track_.kVert, kl = track_.kSole;
    double sum = 0;
    for (size_t m = 0; m < d.size(); ++m) {
        sum += d[m].first;
        const double sc = kl * sum / (kt + (m + 1) * kl);
        if (m + 1 == d.size() || d[m + 1].first <= sc) { sDep = sc; break; }
    }
    double ftot = 0;
    for (auto& e : d) { f[e.second] = kl * std::max(0.0, e.first - sDep); ftot += f[e.second]; }
    if (ftot > 0) for (auto& e : d) vFloor += k.cpVel[e.second].z * f[e.second] / ftot;
}

void Simulator::contactForces(const Kinematics& k, double sMat, std::vector<Vec3>& F) const {
    const auto& cps = body_.contacts();
    F.assign(cps.size(), Vec3{});
    std::vector<double> fe; double sDep, vFloor;
    footSolve(k, sMat, fe, sDep, vFloor);
    // track: lumped damper on the feet; mat: damping is inside the mat model
    const double footDamp = onMat_ ? 0.0 : -track_.cVert * std::min(1.0, sDep / track_.dampRamp) * vFloor;
    double fet = 0;
    for (double x : fe) fet += x;
    for (size_t j = 0; j < cps.size(); ++j) {
        const Vec3& x = k.cp[j];
        if (x.z >= 0) continue;
        const bool hand = cps[j].seg == HandL || cps[j].seg == HandR;
        const Vec3& v = k.cpVel[j];
        double fz, kh, ch;
        if (hand) {
            const double pen = -x.z;
            fz = track_.kHand * pen - track_.cHand * std::min(1.0, pen / track_.dampRamp) * v.z;
            kh = track_.kHand; ch = track_.cHand;
        } else {
            const double w = fet > 0 ? fe[j] / fet : 0.0;
            fz = fe[j] + footDamp * w;
            kh = (onMat_ ? track_.kMatH : track_.kHoriz) * w; ch = (onMat_ ? track_.cMatH : track_.cHoriz) * w;
        }
        if (fz <= 0) continue;
        Vec3 anchor = cs_[j].active ? cs_[j].anchor : x;
        Vec3 ft{-kh * (x.x - anchor.x) - ch * v.x, -kh * (x.y - anchor.y) - ch * v.y, 0};
        const double ftn = norm(ft), cap = track_.mu * fz;
        if (ftn > cap) ft = ft * (cap / ftn);
        F[j] = {ft.x, ft.y, fz};
    }
}

Simulator::Deriv Simulator::deriv(const XState& x, std::vector<Vec3>* forcesOut, std::vector<double>* tauOut) const {
    const auto& segs = body_.segments();
    const int nf = (int)free_.size();
    const int n = 6 + nf;
    Kinematics k0;
    kinAt(x, true, k0);

    // Velocity Jacobian columns: kinematics with generalized speed e_c and no
    // prescribed rates (velocities are linear in u and in the prescribed rates).
    std::vector<Kinematics> J(n);
    XState xu = x;
    for (int c = 0; c < n; ++c) {
        xu.v0 = {}; xu.w0 = {};
        std::fill(xu.qfd.begin(), xu.qfd.end(), 0.0);
        if (c < 3) xu.v0[c] = 1; else if (c < 6) xu.w0[c - 3] = 1; else xu.qfd[c - 6] = 1;
        kinAt(xu, false, J[c]);
    }
    // Bias accelerations (u' = 0): central difference along the motion.
    const double h = 1e-5;
    auto adv = [&](double hh) {
        XState y = x;
        y.t += hh;
        y.p0 += x.v0 * hh;
        y.q = expStep(x.q, x.w0, hh);
        for (int i = 0; i < nf; ++i) y.qf[i] += x.qfd[i] * hh;
        return y;
    };
    Kinematics kp, km;
    kinAt(adv(h), true, kp);
    kinAt(adv(-h), true, km);

    // Forces
    std::vector<Vec3> F;
    contactForces(k0, x.sMat, F);
    Vec3 tauExt, fExt;
    if (extTorque) {
        State sv; sv.t = x.t; sv.com = k0.com; sv.q = x.q;
        tauExt = extTorque(sv, k0, F);
    }
    if (extForce) {
        State sv; sv.t = x.t; sv.com = k0.com; sv.q = x.q;
        fExt = extForce(sv, k0, F);
    }
    if (guideForce || guideTorque) {
        State sv; sv.t = x.t; sv.com = k0.com; sv.q = x.q;
        if (guideForce) fExt += guideForce(sv, k0, F);
        if (guideTorque) tauExt += guideTorque(sv, k0, F);
    }
    std::vector<double> tau(nf, 0.0), dqce(nf, 0.0);
    for (int i = 0; i < nf; ++i) {
        const int j = free_[i];
        const double qT = motor_.dof(j, 0, x.t);
        const double qdT = motor_.dofRate(j, 0, x.t);
        if (muscles_.hasSec(j)) tau[i] = muscles_.secTorque(j, x.qf[i], x.qfd[i], x.qce[i], qT, qdT, dqce[i]);
        else tau[i] = muscles_.torque(j, x.qf[i], x.qfd[i], qT, qdT);
    }

    // Kane: sum_i Jv^T m (a_i - g) + Jw^T (I alpha + w x I w) = sum_c Jc^T F_c + Q
    std::vector<double> Mm(n * n, 0.0), rhs(n, 0.0);
    for (int i = 0; i < kNumSeg; ++i) {
        const double m = segs[i].mass;
        const Mat3 Iw = k0.R[i] * segs[i].inertia * k0.R[i].transpose();
        const Vec3 bv = (kp.segVel[i] - km.segVel[i]) / (2 * h);
        const Vec3 bw = (kp.segOmega[i] - km.segOmega[i]) / (2 * h);
        const Vec3 w = k0.segOmega[i];
        const Vec3 fl = (gravity - bv) * m;                    // generalized from linear part
        const Vec3 fa = -(Iw * bw) - cross(w, Iw * w);         // rotational part
        std::vector<Vec3> IwJ(n);
        for (int c = 0; c < n; ++c) IwJ[c] = Iw * J[c].segOmega[i];
        for (int r = 0; r < n; ++r) {
            const Vec3& Jvr = J[r].segVel[i];
            const Vec3& Jwr = J[r].segOmega[i];
            rhs[r] += dot(Jvr, fl) + dot(Jwr, fa);
            for (int c = r; c < n; ++c) Mm[r * n + c] += m * dot(Jvr, J[c].segVel[i]) + dot(Jwr, IwJ[c]);
        }
    }
    for (int r = 0; r < n; ++r) for (int c = 0; c < r; ++c) Mm[r * n + c] = Mm[c * n + r];
    for (size_t cpi = 0; cpi < F.size(); ++cpi) {
        if (F[cpi].z == 0 && F[cpi].x == 0 && F[cpi].y == 0) continue;
        for (int r = 0; r < n; ++r) rhs[r] += dot(J[r].cpVel[cpi], F[cpi]);
    }
    for (int r = 0; r < n; ++r) rhs[r] += dot(J[r].segOmega[Pelvis], tauExt) + dot(J[r].segVel[Pelvis], fExt);
    for (int i = 0; i < nf; ++i) rhs[6 + i] += tau[i];
    solve(Mm, rhs, n);

    Deriv d;
    d.dp = x.v0;
    d.dv = {rhs[0], rhs[1], rhs[2]};
    d.dw = {rhs[3], rhs[4], rhs[5]};
    d.dq = x.q.derivWorld(x.w0);
    d.dqf = x.qfd;
    d.dqfd.assign(rhs.begin() + 6, rhs.end());
    d.dqce = dqce;
    if (onMat_) {
        // mat surface: sole springs load the foam (kMat parallel to cMat)
        std::vector<double> fe; double sDep, vFl;
        footSolve(k0, x.sMat, fe, sDep, vFl);
        double fs = 0;
        for (double v : fe) fs += v;
        // Foam hysteresis: loading follows kMat, unloading pushes back with
        // only matUnload of that spring force, and in between the foam just
        // stays compressed (no rebound from the stored compression).
        d.dsMat = (fs - track_.kMat * x.sMat) / track_.cMat;
        if (d.dsMat < 0) d.dsMat = std::min(0.0, (fs - track_.matUnload * track_.kMat * x.sMat) / track_.cMat);
        if (x.sMat <= 0 && d.dsMat < 0) d.dsMat = 0;
    }
    if (forcesOut) *forcesOut = F;
    if (tauOut) *tauOut = tau;
    return d;
}

void Simulator::step(double dt) {
    auto add = [&](const XState& a, const Deriv& d, double hh) {
        XState y = a;
        y.t += hh;
        y.p0 += d.dp * hh;
        y.v0 += d.dv * hh;
        y.w0 += d.dw * hh;
        y.q = (a.q + d.dq * hh).normalized();
        y.sMat += d.dsMat * hh;
        for (size_t i = 0; i < y.qf.size(); ++i) { y.qf[i] += d.dqf[i] * hh; y.qfd[i] += d.dqfd[i] * hh; y.qce[i] += d.dqce[i] * hh; }
        return y;
    };
    const Deriv k1 = deriv(x_, nullptr, &lastTau_);
    const Deriv k2 = deriv(add(x_, k1, dt / 2));
    const Deriv k3 = deriv(add(x_, k2, dt / 2));
    const Deriv k4 = deriv(add(x_, k3, dt));
    XState n = x_;
    n.t += dt;
    n.p0 += (k1.dp + k2.dp * 2 + k3.dp * 2 + k4.dp) * (dt / 6);
    n.v0 += (k1.dv + k2.dv * 2 + k3.dv * 2 + k4.dv) * (dt / 6);
    n.w0 += (k1.dw + k2.dw * 2 + k3.dw * 2 + k4.dw) * (dt / 6);
    n.q = (x_.q + (k1.dq + k2.dq * 2 + k3.dq * 2 + k4.dq) * (dt / 6)).normalized();
    n.sMat = onMat_ ? std::max(0.0, x_.sMat + (k1.dsMat + 2 * k2.dsMat + 2 * k3.dsMat + k4.dsMat) * (dt / 6)) : 0.0;
    for (size_t i = 0; i < n.qf.size(); ++i) {
        n.qf[i] += (k1.dqf[i] + 2 * k2.dqf[i] + 2 * k3.dqf[i] + k4.dqf[i]) * (dt / 6);
        n.qfd[i] += (k1.dqfd[i] + 2 * k2.dqfd[i] + 2 * k3.dqfd[i] + k4.dqfd[i]) * (dt / 6);
        n.qce[i] += (k1.dqce[i] + 2 * k2.dqce[i] + 2 * k3.dqce[i] + k4.dqce[i]) * (dt / 6);
    }
    x_ = n;
    contactBookkeeping();
}

Vec3 Simulator::jointMomentum(const XState& x, Mat3& I) const {
    XState y = x;
    y.v0 = {}; y.w0 = {};
    Kinematics k;
    kinAt(y, true, k, false);
    const auto& segs = body_.segments();
    Vec3 v, L;
    for (int i = 0; i < kNumSeg; ++i) v += k.segVel[i] * segs[i].mass;
    v = v / body_.totalMass();
    for (int i = 0; i < kNumSeg; ++i)
        L += k.R[i] * (segs[i].inertia * (k.R[i].transpose() * k.segOmega[i])) + cross(k.segCom[i] - k.com, (k.segVel[i] - v) * segs[i].mass);
    I = k.inertia;
    return L;
}

Simulator::FlightShape Simulator::flightShape(double T, int n) const {
    FlightShape s;
    s.h = T / n;
    XState y = x_;
    y.q = {};
    for (int i = 0; i <= 2 * n; ++i) {
        y.t = x_.t + 0.5 * s.h * i;
        Mat3 I;
        s.L.push_back(jointMomentum(y, I));
        s.I.push_back(I);
    }
    return s;
}

Vec3 Simulator::rootSpin(const XState& x, const Vec3& L) const {
    // L = I w + L of the joint motion alone (root at rest)
    Mat3 I;
    const Vec3 r = L - jointMomentum(x, I);
    // I is symmetric: solve by Cramer's rule
    const Vec3 a = I.col(0), b = I.col(1), c = I.col(2);
    const double d = dot(a, cross(b, c));
    return {dot(r, cross(b, c)) / d, dot(a, cross(r, c)) / d, dot(a, cross(b, r)) / d};
}

static Vec3 turnBetween(const Quat& a, const Quat& b) {   // a -> b as a rotation vector (world, rad)
    Quat d = b * Quat{a.w, -a.x, -a.y, -a.z};
    if (d.w < 0) d = d * -1.0;
    const Vec3 v{d.x, d.y, d.z};
    const double sn = norm(v);
    return sn < 1e-12 ? Vec3{} : v * (2 * std::atan2(sn, d.w) / sn);
}

void Simulator::stepFlight(double dt, bool contacts, const FlightPlan* plan) {
    const Vec3 L = s_.L, com = s_.com, vcom = s_.vcom;
    auto fall = [&] {   // the COM on its parabola, the root where that puts it
        x_.p0 = {}; x_.v0 = {};
        refresh();
        x_.p0 = com + vcom * dt + gravity * (0.5 * dt * dt) - s_.com;
        x_.v0 = vcom + gravity * dt - s_.vcom;
        if (contacts) contactBookkeeping(); else refresh();
    };
    if (plan && plan->given && plan->q.size() > 2 && x_.t + dt >= plan->t0 && x_.t + dt <= plan->t0 + plan->h * (plan->q.size() - 1)) {
        const double u = (x_.t + dt - plan->t0) / plan->h, last = double(plan->q.size() - 1);
        auto at = [&](double v) {
            v = std::clamp(v, 0.0, last);
            const size_t k = std::min(plan->q.size() - 2, (size_t)v);
            const Vec3 e = turnBetween(plan->q[k], plan->q[k + 1]);
            const double an = norm(e) * (v - k);
            return an > 1e-12 ? Quat::fromAxisAngle(e, an) * plan->q[k] : plan->q[k];
        };
        const double a = std::max(0.0, u - 0.5), b = std::min(last, u + 0.5);
        x_.q = at(u).normalized();
        x_.w0 = turnBetween(at(a), at(b)) / ((b - a) * plan->h);
        x_.t += dt;
        fall();
        return;
    }
    XState x0 = x_;
    if (plan && !plan->given && !plan->q.empty() && x_.t + dt >= plan->t0) {   // from the plan's last sample before the end of this step
        const size_t k = std::min(plan->q.size() - 1, (size_t)((x_.t + dt - plan->t0) / plan->h));
        x0.t = plan->t0 + k * plan->h;
        x0.q = plan->q[k];
    }
    const double h = x_.t + dt - x0.t;
    auto at = [&](const Quat& dq, double hh) { XState y = x0; y.t += hh; y.q = (x0.q + dq * hh).normalized(); return y; };
    auto rate = [&](const XState& y) { return y.q.derivWorld(rootSpin(y, L)); };
    const Quat k1 = rate(x0), k2 = rate(at(k1, h / 2)), k3 = rate(at(k2, h / 2)), k4 = rate(at(k3, h));
    x_.q = (x0.q + (k1 + k2 * 2 + k3 * 2 + k4) * (h / 6)).normalized();
    x_.t += dt;
    x_.w0 = rootSpin(x_, L);
    fall();
}

void Simulator::stepKinematic(double dt, const Vec3& p0, const Vec3& v0, const Quat& q, const Vec3& w0) {
    x_.t += dt;
    x_.p0 = p0; x_.v0 = v0; x_.q = q.normalized(); x_.w0 = w0;
    for (size_t i = 0; i < free_.size(); ++i) {
        x_.qf[i] = motor_.dof(free_[i], 0, x_.t);
        x_.qfd[i] = motor_.dofRate(free_[i], 0, x_.t);
        x_.qce[i] = x_.qf[i];
    }
    contactBookkeeping();
    refresh();
}

void Simulator::contactBookkeeping() {
    // Contact bookkeeping (anchors, sliding) at the new state.
    Kinematics k;
    kinAt(x_, true, k);
    std::vector<Vec3> F;
    contactForces(k, x_.sMat, F);
    std::vector<double> fe; double sDep, vFl;
    footSolve(k, x_.sMat, fe, sDep, vFl);
    double fet = 0;
    for (double v : fe) fet += v;
    const auto& cps = body_.contacts();
    for (size_t j = 0; j < cps.size(); ++j) {
        const Vec3& p = k.cp[j];
        auto& c = cs_[j];
        if (p.z >= 0 || F[j].z <= 0) { c.active = false; c.force = {}; continue; }
        if (!c.active) { c.active = true; c.anchor = p; }
        const bool hand = isHandSeg(cps[j].seg);
        // same tangential stiffness as contactForces (the mat's own on the mat;
        // using the track's here let feet slide on the mat at about half the
        // friction limit)
        double kh = hand ? track_.kHand : (onMat_ ? track_.kMatH : track_.kHoriz) * (fet > 0 ? fe[j] / fet : 0.0);
        if (kh < 1e-6) kh = 1e-6;
        const double cap = track_.mu * F[j].z;
        const Vec3 springF{-kh * (p.x - c.anchor.x), -kh * (p.y - c.anchor.y), 0};
        const double sn = norm(springF);
        if (sn > cap && sn > 0) {
            const Vec3 lim = springF * (cap / sn);
            c.anchor = {p.x + lim.x / kh, p.y + lim.y / kh, 0};
        }
        c.force = F[j];
    }
    motor_.prune(x_.t - 0.01);
    refresh();
}

void Simulator::refresh() {
    Kinematics k;
    kinAt(x_, true, k);
    const auto& segs = body_.segments();
    s_.t = x_.t;
    s_.q = x_.q;
    s_.com = k.com;
    Vec3 P, L;
    for (int i = 0; i < kNumSeg; ++i) P += k.segVel[i] * segs[i].mass;
    s_.vcom = P / body_.totalMass();
    for (int i = 0; i < kNumSeg; ++i) {
        const Mat3 Iw = k.R[i] * segs[i].inertia * k.R[i].transpose();
        L += Iw * k.segOmega[i] + cross(k.segCom[i] - k.com, (k.segVel[i] - s_.vcom) * segs[i].mass);
    }
    s_.L = L;
}

void Simulator::place(const Vec3& comIn, const Quat& q, const Vec3& vcomIn, const Vec3& omegaRoot) {
    const Vec3 com = comIn, vcom = vcomIn;  // copies: arguments may alias state()
    x_.q = q.normalized();
    x_.w0 = omegaRoot;
    for (size_t i = 0; i < free_.size(); ++i) {
        x_.qf[i] = motor_.dof(free_[i], 0, x_.t);
        x_.qfd[i] = motor_.dofRate(free_[i], 0, x_.t);
        x_.qce[i] = x_.qf[i];   // tendon slack-free, unloaded
    }
    x_.p0 = {}; x_.v0 = {};
    refresh();
    x_.p0 = com - s_.com;
    x_.v0 = vcom - s_.vcom;
    for (auto& c : cs_) c = {};
    refresh();
}

void Simulator::placeOnGround(double comX, const Quat& q, const Vec3& vcom, const Vec3& omegaRoot) {
    place({comX, 0, 0}, q, vcom, omegaRoot);
    const Kinematics k = kinematics();
    double zmin = 1e9;
    for (auto& p : k.cp) zmin = std::min(zmin, p.z);
    x_.p0.z -= zmin;
    refresh();
}

bool Simulator::inContact() const {
    for (auto& c : cs_) if (c.active) return true;
    return false;
}
bool Simulator::handsInContact() const {
    const auto& cps = body_.contacts();
    for (size_t j = 0; j < cps.size(); ++j)
        if (cs_[j].active && isHandSeg(cps[j].seg)) return true;
    return false;
}
bool Simulator::feetInContact() const {
    const auto& cps = body_.contacts();
    for (size_t j = 0; j < cps.size(); ++j)
        if (cs_[j].active && (cps[j].seg == FootL || cps[j].seg == FootR)) return true;
    return false;
}

double Simulator::kineticEnergy() const {
    const auto& segs = body_.segments();
    const Kinematics k = kinematics();
    double ke = 0;
    for (int i = 0; i < kNumSeg; ++i) {
        const Mat3 Iw = k.R[i] * segs[i].inertia * k.R[i].transpose();
        ke += 0.5 * segs[i].mass * dot(k.segVel[i], k.segVel[i]) + 0.5 * dot(k.segOmega[i], Iw * k.segOmega[i]);
    }
    return ke;
}

double Simulator::totalEnergy() const {
    const Kinematics k = kinematics();
    double pe = body_.totalMass() * (-gravity.z) * k.com.z;
    const auto& cps = body_.contacts();
    std::vector<double> fe; double sDep, vFl;
    footSolve(k, x_.sMat, fe, sDep, vFl);
    double fet = 0;
    for (double v : fe) fet += v;
    pe += 0.5 * (onMat_ ? track_.kMat : track_.kVert) * sDep * sDep;
    for (size_t j = 0; j < cps.size(); ++j) {
        const bool hand = isHandSeg(cps[j].seg);
        if (k.cp[j].z >= 0) continue;
        if (hand) pe += 0.5 * track_.kHand * k.cp[j].z * k.cp[j].z;
        else pe += 0.5 * fe[j] * fe[j] / track_.kSole;
        if (cs_[j].active) {
            const double kh = hand ? track_.kHand : (onMat_ ? track_.kMatH : track_.kHoriz) * (fet > 0 ? fe[j] / fet : 0.0);
            const double dx = k.cp[j].x - cs_[j].anchor.x, dy = k.cp[j].y - cs_[j].anchor.y;
            pe += 0.5 * kh * (dx * dx + dy * dy);
        }
    }
    return kineticEnergy() + pe;
}

}  // namespace tumble
