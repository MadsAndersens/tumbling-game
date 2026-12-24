// Body model, pose edits and the pose solver of the pose tool. No DOM in here: the page, the
// tests (tools/test_core.mjs) and the exporter (tools/export_edit.mjs) all use this file.
//
// Conventions are the C++ engine's (code/include/tumble/body.hpp): x = direction of travel,
// y = left, z = up, metres, radians; joint angles {flex, abd, rot} per segment in tumble::Seg order.
//
// An edit never replaces the original motion. It stores, at a few moments, how far each value is moved
// from the original (a vector D of 54 numbers), and blends those changes smoothly between the moments:
//   D[0..2] hip position (m), D[3] body tilt about y, D[4] side lean, D[5] turn about the body's long axis,
//   D[6 + 3*seg + c] joint angle change.

export const SEG = ['pelvis', 'abdomen', 'thorax', 'head', 'upperarm_l', 'forearm_l', 'hand_l', 'upperarm_r', 'forearm_r', 'hand_r',
  'thigh_l', 'shank_l', 'foot_l', 'thigh_r', 'shank_r', 'foot_r'];
export const S = Object.fromEntries(SEG.map((n, i) => [n, i]));
export const ND = 54;
export const ix = (seg, c) => 6 + 3 * S[seg] + c;
const G = 9.81, RAD = Math.PI / 180;

// ---- small matrix kit: 3x3 row-major arrays, quaternions [w, x, y, z]
export const mul = (a, b) => [
  a[0] * b[0] + a[1] * b[3] + a[2] * b[6], a[0] * b[1] + a[1] * b[4] + a[2] * b[7], a[0] * b[2] + a[1] * b[5] + a[2] * b[8],
  a[3] * b[0] + a[4] * b[3] + a[5] * b[6], a[3] * b[1] + a[4] * b[4] + a[5] * b[7], a[3] * b[2] + a[4] * b[5] + a[5] * b[8],
  a[6] * b[0] + a[7] * b[3] + a[8] * b[6], a[6] * b[1] + a[7] * b[4] + a[8] * b[7], a[6] * b[2] + a[7] * b[5] + a[8] * b[8]];
export const mv = (m, v) => [m[0] * v[0] + m[1] * v[1] + m[2] * v[2], m[3] * v[0] + m[4] * v[1] + m[5] * v[2], m[6] * v[0] + m[7] * v[1] + m[8] * v[2]];
export const tr = m => [m[0], m[3], m[6], m[1], m[4], m[7], m[2], m[5], m[8]];
export const add = (a, b) => [a[0] + b[0], a[1] + b[1], a[2] + b[2]];
export const sub = (a, b) => [a[0] - b[0], a[1] - b[1], a[2] - b[2]];
export const cross = (a, b) => [a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]];
export const len = a => Math.hypot(a[0], a[1], a[2]);
const rotX = t => { const c = Math.cos(t), s = Math.sin(t); return [1, 0, 0, 0, c, -s, 0, s, c]; };
const rotY = t => { const c = Math.cos(t), s = Math.sin(t); return [c, 0, s, 0, 1, 0, -s, 0, c]; };
export const rotZ = t => { const c = Math.cos(t), s = Math.sin(t); return [c, -s, 0, s, c, 0, 0, 0, 1]; };
export const qmul = (a, b) => [a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3], a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2],
  a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1], a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0]];
const qn = q => { const n = Math.hypot(...q); return q.map(v => v / n); };
export function qmat(q) {
  const [w, x, y, z] = q;
  return [1 - 2 * (y * y + z * z), 2 * (x * y - w * z), 2 * (x * z + w * y), 2 * (x * y + w * z), 1 - 2 * (x * x + z * z), 2 * (y * z - w * x),
    2 * (x * z - w * y), 2 * (y * z + w * x), 1 - 2 * (x * x + y * y)];
}
export function matq(m) {
  const t = m[0] + m[4] + m[8];
  let s;
  if (t > 0) { s = Math.sqrt(t + 1) * 2; return [s / 4, (m[7] - m[5]) / s, (m[2] - m[6]) / s, (m[3] - m[1]) / s]; }
  if (m[0] > m[4] && m[0] > m[8]) { s = Math.sqrt(1 + m[0] - m[4] - m[8]) * 2; return [(m[7] - m[5]) / s, s / 4, (m[1] + m[3]) / s, (m[2] + m[6]) / s]; }
  if (m[4] > m[8]) { s = Math.sqrt(1 + m[4] - m[0] - m[8]) * 2; return [(m[2] - m[6]) / s, (m[1] + m[3]) / s, s / 4, (m[5] + m[7]) / s]; }
  s = Math.sqrt(1 + m[8] - m[0] - m[4]) * 2; return [(m[3] - m[1]) / s, (m[2] + m[6]) / s, (m[5] + m[7]) / s, s / 4];
}
export function slerp(a, b, u) {
  let d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
  if (d < 0) { b = b.map(v => -v); d = -d; }
  if (d > .9999) return qn(a.map((v, i) => v + (b[i] - v) * u));
  const th = Math.acos(d), s = Math.sin(th), x = Math.sin((1 - u) * th) / s, y = Math.sin(u * th) / s;
  return a.map((v, i) => v * x + b[i] * y);
}

// ---- body
const SIGN = [[0, 0, 0], [1, -1, 1], [1, -1, 1], [1, -1, 1], [-1, 1, 1], [-1, 0, 1], [-1, 0, 0], [-1, -1, -1], [-1, 0, -1], [-1, 0, 0],
  [-1, 1, 1], [1, 0, 0], [1, 0, 0], [-1, -1, -1], [1, 0, 0], [1, 0, 0]];   // body.cpp kSign, with the forearm turn (elbow rot): 0 palm up, -80 deg thumb up, -170 deg palm down

export class Body {
  constructor(skeleton) {
    this.seg = skeleton.segments;
    this.contacts = skeleton.contacts;
    this.mass = this.seg.reduce((s, g) => s + g.mass, 0);
  }
  /** Segment frames {R[16], o[16]} in the world for a pose {p, q, a}. */
  fk(pose) {
    const R = [qmat(pose.q)], o = [pose.p];
    for (let i = 1; i < 16; i++) {
      const g = this.seg[i], P = g.parent, s = SIGN[i], k = 3 * i, a = pose.a;
      let r = rotY(s[0] * a[k]);
      if (s[2]) r = mul(mul(r, rotX(s[1] * a[k + 1])), rotZ(s[2] * a[k + 2]));
      R[i] = mul(R[P], r);
      o[i] = add(o[P], mv(R[P], g.jointPos));
    }
    return { R, o };
  }
  com(f) {
    const c = [0, 0, 0];
    for (let i = 0; i < 16; i++) {
      const g = this.seg[i], v = mv(f.R[i], g.com);
      for (let k = 0; k < 3; k++) c[k] += g.mass * (f.o[i][k] + v[k]);
    }
    return c.map(v => v / this.mass);
  }
}

export function compose(b, D) {
  let q = b.q;
  if (D[3]) q = qmul([Math.cos(D[3] / 2), 0, Math.sin(D[3] / 2), 0], q);
  if (D[4]) q = qmul(q, [Math.cos(D[4] / 2), Math.sin(D[4] / 2), 0, 0]);
  if (D[5]) q = qmul(q, [Math.cos(D[5] / 2), 0, 0, Math.sin(D[5] / 2)]);
  const a = new Array(48);
  for (let i = 0; i < 48; i++) a[i] = b.a[i] + D[6 + i];
  return { p: [b.p[0] + D[0], b.p[1] + D[1], b.p[2] + D[2]], q, a };
}

// Allowed joint range in degrees [flex lo, hi, abd lo, hi, rot lo, hi]; widened where the original goes further.
const spine = [-30, 45, -25, 25, -30, 30], RANGE = {
  abdomen: spine, thorax: spine, head: [-60, 60, -35, 35, -70, 70], upperarm: [-60, 210, -30, 180, -100, 100], forearm: [0, 150, 0, 0, -180, 90], hand: [-80, 80],
  thigh: [-30, 150, -20, 80, -45, 45], shank: [0, 155], foot: [-35, 65] };

/** Damped least-squares pose solver.
 *  vars: [{i: [D indices that move together], s: stiffness, lo, hi}]; targets: [{seg, local, at, w}] world points; com: {at, w}. */
export function solve(body, base, D0, vars, targets, com, iters = 12) {
  const n = vars.length, x = new Float64Array(n), D = D0.slice();
  const lo = vars.map(v => v.lo ?? -Infinity), hi = vars.map(v => v.hi ?? Infinity);
  const put = () => { for (let j = 0; j < n; j++) for (const i of vars[j].i) D[i] = D0[i] + x[j]; };
  const res = () => {
    const f = body.fk(compose(base, D)), r = [];
    for (const t of targets) { const p = add(f.o[t.seg], mv(f.R[t.seg], t.local)); for (let k = 0; k < 3; k++) r.push(t.w * (p[k] - t.at[k])); }
    if (com) { const c = body.com(f); for (let k = 0; k < 3; k++) r.push(com.w * (c[k] - com.at[k])); }
    return r;
  };
  const cost = r => { let s = 0; for (const v of r) s += v * v; for (let j = 0; j < n; j++) s += (vars[j].s * x[j]) ** 2; return s; };
  put();
  let r = res(), c = cost(r), lam = 1e-7;
  for (let it = 0; it < iters; it++) {
    const J = [], h = 1e-5;
    for (let j = 0; j < n; j++) {
      const old = x[j]; x[j] += h; put();
      const q = res(); x[j] = old;
      J.push(q.map((v, k) => (v - r[k]) / h));
    }
    let moved = false;
    for (let t = 0; t < 6 && !moved; t++) {
      const A = [], b = [];
      for (let i = 0; i < n; i++) {
        A.push(new Float64Array(n));
        for (let j = 0; j <= i; j++) { let s = 0; for (let k = 0; k < r.length; k++) s += J[i][k] * J[j][k]; A[i][j] = s; }
        A[i][i] += vars[i].s ** 2 + lam;
        let s = -(vars[i].s ** 2) * x[i]; for (let k = 0; k < r.length; k++) s -= J[i][k] * r[k];
        b.push(s);
      }
      // a variable already at its limit and pushed outwards stays there
      const fixed = vars.map((_, i) => (x[i] <= lo[i] + 1e-9 && b[i] < 0) || (x[i] >= hi[i] - 1e-9 && b[i] > 0));
      for (let i = 0; i < n; i++) if (fixed[i]) { for (let j = 0; j < i; j++) A[i][j] = 0; for (let j = i + 1; j < n; j++) A[j][i] = 0; A[i][i] = 1; b[i] = 0; }
      const dx = cholesky(A, b), old = x.slice();
      for (let i = 0; i < n; i++) x[i] = Math.min(hi[i], Math.max(lo[i], x[i] + dx[i]));
      put();
      const r2 = res(), c2 = cost(r2);
      if (c2 < c - 1e-14) { moved = c - c2 > 1e-10 ? true : null; r = r2; c = c2; lam = Math.max(lam / 10, 1e-9); break; }
      x.set(old); put(); lam = Math.max(lam * 20, 1e-6);
    }
    if (moved !== true) break;
  }
  put();
  return D;
}
function cholesky(A, b) {
  const n = b.length;
  for (let i = 0; i < n; i++) for (let j = 0; j <= i; j++) {
    let s = A[i][j]; for (let k = 0; k < j; k++) s -= A[i][k] * A[j][k];
    A[i][j] = i === j ? Math.sqrt(Math.max(s, 1e-14)) : s / A[j][j];
  }
  const y = b.slice();
  for (let i = 0; i < n; i++) { for (let k = 0; k < i; k++) y[i] -= A[i][k] * y[k]; y[i] /= A[i][i]; }
  for (let i = n - 1; i >= 0; i--) { for (let k = i + 1; k < n; k++) y[i] -= A[k][i] * y[k]; y[i] /= A[i][i]; }
  return y;
}

// ---- monotone cubic blending of the changes between moments (no overshoot)
function pchip(xs, ys, x) {
  const n = xs.length;
  if (n === 1 || x <= xs[0]) return ys[0];
  if (x >= xs[n - 1]) return ys[n - 1];
  let i = 0; while (x > xs[i + 1]) i++;
  const d = k => (ys[k + 1] - ys[k]) / (xs[k + 1] - xs[k]);
  const m = k => {
    if (k === 0 || k === n - 1) return 0;
    const a = d(k - 1), b = d(k), ha = xs[k] - xs[k - 1], hb = xs[k + 1] - xs[k];
    return a * b <= 0 ? 0 : 3 * (ha + hb) / ((2 * hb + ha) / a + (hb + 2 * ha) / b);
  };
  const h = xs[i + 1] - xs[i], u = (x - xs[i]) / h, u2 = u * u, u3 = u2 * u;
  return (2 * u3 - 3 * u2 + 1) * ys[i] + (u3 - 2 * u2 + u) * h * m(i) + (-2 * u3 + 3 * u2) * ys[i + 1] + (u3 - u2) * h * m(i + 1);
}

const FOOT = [{ local: [0, 0, 0] }, { local: [.1377, 0, -.0386] }], HAND = [{ local: [0, 0, 0] }, { local: [0, 0, -.1] }];
const LIMB = {
  foot_l: { pts: FOOT, chain: [['thigh_l', 0, .02], ['thigh_l', 1, .05], ['shank_l', 0, .02], ['foot_l', 0, .02]] },
  foot_r: { pts: FOOT, chain: [['thigh_r', 0, .02], ['thigh_r', 1, .05], ['shank_r', 0, .02], ['foot_r', 0, .02]] },
  hand_l: { pts: HAND, chain: [['upperarm_l', 0, .02], ['upperarm_l', 1, .03], ['upperarm_l', 2, .06], ['forearm_l', 0, .02], ['hand_l', 0, .02]] },
  hand_r: { pts: HAND, chain: [['upperarm_r', 0, .02], ['upperarm_r', 1, .03], ['upperarm_r', 2, .06], ['forearm_r', 0, .02], ['hand_r', 0, .02]] } };
const other = seg => seg.endsWith('_l') ? seg.slice(0, -1) + 'r' : seg.endsWith('_r') ? seg.slice(0, -1) + 'l' : null;

export const emptyEdit = clip => ({ clip: clip.name, base: clip.id, keys: {}, durations: {} });

/** One skill: the original motion plus everything needed to apply an edit to it. */
/** The change D at a fractional frame. */
const poseMix = (fr, x) => { const j = Math.max(0, Math.min(fr.length - 2, Math.floor(x))), u = x - j; return fr[j].D.map((v, k) => v + (fr[j + 1].D[k] - v) * u); };
/** Reads a style file back: {name, edit}, or throws with a reason. */
export function readStyle(text) {
  const L = text.split(/\r?\n/); if (!L[0].startsWith('tumble-style/1 whip')) throw Error('this is not a whip style file');
  const e = L.find(l => l.startsWith('edit ')); if (!e) throw Error('the file has no poses to edit');
  const edit = JSON.parse(e.slice(5)), num = v => typeof v === 'number' && Number.isFinite(v);
  if (typeof edit.base !== 'string' || typeof edit.keys !== 'object' || !edit.keys || !Object.entries(edit.keys).every(([i, D]) => /^\d+$/.test(i) && D && Object.entries(D).every(([k, v]) => +k >= 0 && +k < ND && num(v)))) throw Error('the poses in the file are damaged');
  return { name: (L.find(l => l.startsWith('name ')) ?? 'name My whip').slice(5).slice(0, 40), edit: { clip: 'whip', base: edit.base, keys: edit.keys, durations: {}, height: num(edit.height) ? edit.height : 0 } };
}

const THUMB_UP = -80 * RAD;   // kForearmNeutral
export class Clip {
  constructor(body, data) {
    Object.assign(this, data);
    // motions from before the forearm turn have 0 there: the engine reads that as thumb up, and so do we
    const E = [ix('forearm_l', 2), ix('forearm_r', 2)].map(k => k - 6);
    if (this.a.every(a => E.every(k => a[k] === 0))) this.a = this.a.map(a => a.map((v, k) => E.includes(k) ? THUMB_UP : v));
    this.body = body; this.n = this.t.length;
    this.baseFrames = this.t.map((_, i) => ({ p: this.p[i], q: this.q[i], a: this.a[i] }));
    this.baseFk = this.baseFrames.map(f => body.fk(f));
    this.baseCom = this.baseFk.map(f => body.com(f));
    // joint limits for the changes, never tighter than the original motion
    this.min = new Array(48).fill(Infinity); this.max = new Array(48).fill(-Infinity);
    for (const a of this.a) a.forEach((v, i) => { this.min[i] = Math.min(this.min[i], v); this.max[i] = Math.max(this.max[i], v); });
    for (let s = 1; s < 16; s++) { const r = RANGE[SEG[s].replace(/_[lr]$/, '')]; for (let c = 0; c < 3; c++) if (r[2 * c] !== undefined) {
      this.min[3 * s + c] = Math.min(this.min[3 * s + c], r[2 * c] * RAD); this.max[3 * s + c] = Math.max(this.max[3 * s + c], r[2 * c + 1] * RAD); } }
    this.moments = this.#moments();
    this.cache = { base: this.evaluate(emptyEdit(this)) };
  }
  #moments() {
    if (this.moments) return this.moments;
    const m = [], P = this.phases, put = (i, label) => { if (!m.some(k => k.i === i)) m.push({ i: Math.round(i), label }); };
    P.forEach(([a, b, k], n) => {
      const last = n === P.length - 1;
      if (k !== 'air') {
        put(a, k === 'hands' ? 'Hands down' : last ? 'Landing' : 'Feet down');
        if (last && b - a > 30) { put(a + 14, 'Absorb'); put(b, 'Stand'); }
        else if (last) return;
        else { put((a + b) / 2, k === 'hands' ? 'Support' : 'On the floor'); put(b, k === 'hands' ? 'Hands off' : 'Takeoff'); }
      } else {
        const T = this.t[b] - this.t[a], c = T < .3 ? 1 : T < 1 ? 3 : 5;
        for (let j = 1; j <= c; j++) put(a + (b - a) * j / (c + 1), c === 1 ? 'In the air' : `Air ${j}`);
      }
    });
    return m.sort((a, b) => a.i - b.i);
  }
  phaseAt(i) { const P = this.phases; return P.findIndex(([a, b, k], n) => k === 'air' ? i > a && i < b : i >= a && i <= b); }
  /** Height of the track under the feet (it gives way in contact) at a frame, 0 when the motion doesn't say. */
  floorAt(x) { const F = this.floor; if (!F) return 0; const j = Math.max(0, Math.min(this.n - 2, Math.floor(x))); return F[j] + (F[j + 1] - F[j]) * Math.min(1, x - j); }
  onFloor(limb, i) { return this.limbs[limb].some(([a, b]) => i >= a && i <= b); }
  /** Frame numbers and changes of all moments: edited ones, and the untouched ones that hold the original. */
  keyList(edit) {
    const k = new Map(this.moments.map(m => [m.i, null]));
    for (const [i, d] of Object.entries(edit.keys)) k.set(+i, d);
    return [...k].sort((a, b) => a[0] - b[0]).map(([i, d]) => ({ i, D: dense(d) }));
  }
  // ---- personal styles (whips)
  /** Seconds in the air for a flight whose top is `height` m above (+) or below (-) this motion's own. */
  airTime(height, n = this.phases.findIndex(p => p[2] === 'air')) {
    const [a, b] = this.phases[n], T0 = this.t[b] - this.t[a], dz = this.baseCom[b][2] - this.baseCom[a][2];
    if (!height) return T0;
    const v0 = dz / T0 + G * T0 / 2, v = Math.sqrt(Math.max(.25, v0 * v0 + 2 * G * height));
    return (v + Math.sqrt(Math.max(0, v * v - 2 * G * dz))) / G;
  }
  /** An edit for this whip that carries the style made on another one. from / to: is the skill before / after it in
   *  the style too? If not, the style grows over the floor contact or fades out over the second half of the flight.
   *  Same rule as style/whip_style.hpp in the game. */
  wear(other, style, from, to) {
    const fr = other.evaluate({ ...style, durations: {} }), e = { clip: this.name, base: this.id, keys: {}, durations: {} }, S01 = x => { x = Math.max(0, Math.min(1, x)); return x * x * (3 - 2 * x); };
    this.phases.slice(0, 2).forEach(([a, b], n) => {
      const [oa, ob] = other.phases[n], steps = n ? 8 : 4;
      for (let s = 0; s <= steps; s++) {
        const i = Math.round(a + (b - a) * s / steps), u = (i - a) / (b - a), w = n ? (to ? 1 : 1 - S01(2 * u - 1)) : from ? 1 : S01(u);
        if (n && s === 0) continue;
        const D = poseMix(fr, oa + (ob - oa) * u).map(v => v * w); e.keys[i] = sparse(D);
      }
    });
    const n = this.phases.findIndex(p => p[2] === 'air'); if (style.height) e.durations[n] = this.airTime(style.height, n);
    return e;
  }
  /** The style file the game reads (tumble-style/1, see style/README.md). The last line brings it back into this tool. */
  exportStyle(edit, name, samples = 33) {
    const fr = this.evaluate({ ...edit, durations: {} }), r = v => String(+v.toFixed(5) + 0), out = ['tumble-style/1 whip', `name ${name.replace(/\s+/g, ' ').trim() || 'My whip'}`, `height ${r(edit.height ?? 0)}`];
    const change = fr.map((f, i) => {
      const b = this.baseFrames[i], q = matq(mul(qmat(f.q), tr(qmat(b.q)))), s = q[0] < 0 ? -1 : 1, v = [q[1] * s, q[2] * s, q[3] * s], n = len(v), k = n > 1e-9 ? 2 * Math.atan2(n, q[0] * s) / n : 2;
      return { D: [...sub(f.p, b.p), ...v.map(x => x * k), ...f.D.slice(6)] };
    });
    for (const [a, b, kind] of this.phases) if (b > a) {
      out.push(`phase ${kind} ${samples}`);
      for (let s = 0; s < samples; s++) out.push(poseMix(change, a + (b - a) * s / (samples - 1)).map(r).join(' '));
    }
    out.push('edit ' + JSON.stringify(edit));
    return out.join('\n') + '\n';
  }

  /** Start time of every phase after the timing changes. */
  timing(edit) {
    let t = 0;
    return this.phases.map(([a, b], n) => { const T0 = this.t[b] - this.t[a], T = edit.durations[n] ?? T0, r = { start: t, T, T0, a, b }; t += T; return r; });
  }
  /** Original frame number (fractional) -> time after the timing changes, and back. */
  timeOf(i, edit) {
    const T = this.timing(edit); const p = T.find(p => i <= p.b) ?? T.at(-1);
    const j = Math.min(this.n - 2, Math.floor(i)), t = this.t[j] + (this.t[j + 1] - this.t[j]) * (i - j);
    return p.T0 ? p.start + (t - this.t[p.a]) / p.T0 * p.T : p.start;
  }
  frameAt(time, edit) {
    const T = this.timing(edit), p = T.find(p => time <= p.start + p.T) ?? T.at(-1);
    if (!p.T0) return p.a;
    const t = this.t[p.a] + Math.min(1, (time - p.start) / p.T) * p.T0;
    let i = p.a; while (i < p.b - 1 && this.t[i + 1] < t) i++;
    return Math.min(p.b, i + (t - this.t[i]) / (this.t[i + 1] - this.t[i]));
  }
  duration(edit) { const p = this.timing(edit).at(-1); return p.start + p.T; }

  /** The whole edited motion: [{p, q, a, D, com, time}] for every original frame. */
  evaluate(edit) {
    const keys = this.keyList(edit), xs = keys.map(k => this.t[k.i]), out = [], used = new Set();
    for (const k of keys) k.D.forEach((v, i) => { if (v) used.add(i); });
    const any = used.size > 0;
    for (let i = 0; i < this.n; i++) {
      const D = new Array(ND).fill(0);
      for (const c of used) D[c] = pchip(xs, keys.map(k => k.D[c]), this.t[i]);
      out.push({ D });
    }
    // 1. feet and hands that are on the floor stay where the moments put them
    if (any) for (const [limb, L] of Object.entries(LIMB)) for (const [a, b] of this.limbs[limb]) {
      const seg = S[limb], at = i => L.pts.map(p => { const f = this.body.fk(compose(this.baseFrames[i], out[i].D)), g = this.baseFk[i];
        return sub(add(f.o[seg], mv(f.R[seg], p.local)), add(g.o[seg], mv(g.R[seg], p.local))); });
      const ks = [...new Set([a, ...keys.map(k => k.i).filter(i => i > a && i < b), b])], off = ks.map(at), kt = ks.map(i => this.t[i]);
      for (let i = a; i <= b; i++) {
        if (ks.includes(i)) continue;
        const g = this.baseFk[i], now = at(i), want = L.pts.map((_, p) => [0, 1, 2].map(c => pchip(kt, off.map(o => o[p][c]), this.t[i])));
        if (Math.max(...now.map((v, p) => len(sub(v, want[p])))) < 2e-4) continue;
        const tg = L.pts.map((p, n) => ({ seg, local: p.local, w: 1, at: add(add(g.o[seg], mv(g.R[seg], p.local)), want[n]) }));
        out[i].D = solve(this.body, this.baseFrames[i], out[i].D, this.vars(i, out[i].D, L.chain.map(([s, c]) => [s, c, .015]), false), tg, null, 6);
      }
      // a nearly straight knee or elbow turns a millimetre into degrees: even that out over neighbouring frames
      const ids = L.chain.map(([s, c]) => ix(s, c));
      for (let pass = 0; pass < 3; pass++) {
        const old = out.slice(a, b + 1).map(o => ids.map(k => o.D[k]));
        for (let i = a + 1; i < b; i++) if (!ks.includes(i)) { out[i].D = out[i].D.slice(); ids.forEach((k, n) => { out[i].D[k] = (old[i - a - 1][n] + 2 * old[i - a][n] + old[i - a + 1][n]) / 4; }); }
      }
    }
    out.forEach((o, i) => { Object.assign(o, compose(this.baseFrames[i], o.D)); o.com = any ? this.body.com(this.body.fk(o)) : this.baseCom[i]; });
    // 2. in the air the balance point follows the arc of a thrown ball between takeoff and landing
    const T = this.timing(edit);
    this.phases.forEach(([a, b, k], n) => {
      if (k !== 'air') return;
      const arc = (A, B, u, dur) => [0, 1, 2].map(c => A[c] + (B[c] - A[c]) * u + (c === 2 ? G / 2 * dur * dur * u * (1 - u) : 0));
      for (let i = a + 1; i < b; i++) {
        const u = (this.t[i] - this.t[a]) / T[n].T0;
        const extra = sub(this.baseCom[i], arc(this.baseCom[a], this.baseCom[b], u, T[n].T0));
        const d = sub(add(arc(out[a].com, out[b].com, u, T[n].T), extra), out[i].com);
        if (len(d) < 1e-7) continue;
        const o = out[i]; o.D = o.D.slice();
        for (let c = 0; c < 3; c++) o.D[c] += d[c];
        o.p = add(o.p, d); o.com = add(o.com, d);
      }
    });
    out.forEach((o, i) => { o.time = this.timeOf(i, edit); });
    return out;
  }

  /** Solver variables from [segment or 'root', component, stiffness]; mirror moves left and right together. */
  vars(i, D, list, mirror) {
    const v = [], done = new Set();
    for (const [s, c, k] of list) {
      if (s === 'root') { v.push({ i: [c], s: k }); continue; }
      const id = [ix(s, c)], m = mirror && other(s); if (m) id.push(ix(m, c));
      if (done.has(id[0])) continue; id.forEach(x => done.add(x));
      const room = x => { const now = this.a[i][x - 6] + D[x]; return [Math.min(0, this.min[x - 6] - now), Math.max(0, this.max[x - 6] - now)]; };
      const r = id.map(room);
      v.push({ i: id, s: k, lo: Math.max(...r.map(q => q[0])), hi: Math.min(...r.map(q => q[1])) });
    }
    return v;
  }
  /** Targets that keep the feet and hands on the floor where they are now. */
  holds(i, D, skip = []) {
    const f = this.body.fk(compose(this.baseFrames[i], D)), t = [], limbs = [];
    for (const [limb, L] of Object.entries(LIMB)) if (this.onFloor(limb, i) && !skip.includes(limb)) {
      limbs.push(limb);
      for (const p of L.pts) t.push({ seg: S[limb], local: p.local, w: 5, at: add(f.o[S[limb]], mv(f.R[S[limb]], p.local)) });
    }
    return { t, limbs, f };
  }
  /** Drag a joint to a world point. D0 is the change at the start of the drag; returns the new change. */
  drag(i, D0, handle, at, { mirror = true, holdChest = false } = {}) {
    const side = /_[lr]$/.test(handle) ? handle.slice(-2) : '', part = handle.replace(/_[lr]$/, '');
    const limb = part === 'foot' || part === 'toe' ? 'foot' + side : part === 'hand' ? 'hand' + side : null;
    const skip = limb ? (mirror ? [limb, other(limb)] : [limb]) : [];
    const { t, limbs, f } = this.holds(i, D0, skip), air = this.phases[this.phaseAt(i)][2] === 'air';
    const H = HANDLES[handle], V = [];
    const move = (k = 1) => V.push(['root', 0, .001], ['root', 2, .001], ['root', 1, mirror ? .5 : .002], ['root', 3, .03 * k]);
    const legs = k => { for (const s of ['l', 'r']) V.push(['thigh_' + s, 0, .012 * k], ['thigh_' + s, 1, .12 * k], ['shank_' + s, 0, .012 * k], ['foot_' + s, 0, .015 * k]); };
    const arms = k => { for (const s of ['l', 'r']) V.push(['upperarm_' + s, 0, .012 * k], ['upperarm_' + s, 1, .05 * k], ['forearm_' + s, 0, .02 * k], ['hand_' + s, 0, .02 * k]); };
    const back = k => { V.push(['abdomen', 0, .035 * k], ['thorax', 0, .035 * k]); if (!mirror) V.push(['abdomen', 1, .05 * k], ['thorax', 1, .05 * k]); };
    const point = (n, w) => t.push({ seg: HANDLES[n].seg, local: HANDLES[n].local, w, at: add(f.o[HANDLES[n].seg], mv(f.R[HANDLES[n].seg], HANDLES[n].local)) });
    const legsHeld = limbs.some(l => l[0] === 'f'), armsHeld = limbs.some(l => l[0] === 'h');
    if (part === 'hips') { move(2); legs(1); back(1); if (armsHeld) arms(1); if (holdChest) point('chest', 3); if (!legsHeld && !armsHeld) { point('foot_l', .4); point('foot_r', .4); } }
    else if (part === 'chest') { move(.7); back(1); legs(1); if (armsHeld) arms(1); if (!legsHeld) { point('foot_l', 1.5); point('foot_r', 1.5); } point('hips', 1.5); }
    else if (part === 'head') { V.push(['head', 0, .005]); if (!mirror) V.push(['head', 1, .005]); }
    else if (part === 'elbow') V.push(['upperarm' + side, 0, .005], ['upperarm' + side, 1, .008]);
    else if (part === 'hand') V.push(['upperarm' + side, 0, .005], ['upperarm' + side, 1, .012], ['upperarm' + side, 2, .03], ['forearm' + side, 0, .006]);
    else if (part === 'knee') { V.push(['thigh' + side, 0, .005], ['thigh' + side, 1, .01]); if (legsHeld) { move(1); legs(1); } }
    else if (part === 'foot') V.push(['thigh' + side, 0, .006], ['thigh' + side, 1, .015], ['shank' + side, 0, .006]);
    else if (part === 'toe') V.push(['foot' + side, 0, .003]);
    let com = null;
    if (air) { com = { at: this.body.com(f), w: 6 }; if (!V.some(v => v[0] === 'root')) V.push(['root', 0, .001], ['root', 1, .001], ['root', 2, .001]); }
    t.push({ seg: H.seg, local: H.local, w: 1, at });
    return solve(this.body, this.baseFrames[i], D0, this.vars(i, D0, V, mirror), t, com);
  }
  /** Set values directly (a slider): change = {D index: new D value}. Feet and hands on the floor stay put. */
  set(i, D0, change) {
    const D = D0.slice(), ids = Object.keys(change).map(Number), { t, limbs, f } = this.holds(i, D0);
    for (const [k, v] of Object.entries(change)) D[k] = v;
    const air = this.phases[this.phaseAt(i)][2] === 'air', V = [];
    if (air) V.push(['root', 0, .001], ['root', 1, .001], ['root', 2, .001]);
    else if (limbs.length) {
      const chain = new Set(limbs.flatMap(l => LIMB[l].chain.map(c => ix(c[0], c[1])))), leg = ids.some(k => chain.has(k));
      const moved = ids.every(k => k < 3);
      if (!moved && !ids.some(k => k < 3)) V.push(['root', 0, .001], ['root', 1, .001], ['root', 2, .001]);
      // a hip or ankle change with the feet down leans the body; a knee change leaves the trunk upright
      const knee = ids.some(k => /shank/.test(SEG[Math.floor((k - 6) / 3)] ?? ''));
      if (leg) V.push(['root', 3, knee ? .3 : .01]);
      const back = ids.some(k => k >= 9 && k < 15);   // lower or upper back
      if (limbs.some(l => l[0] === 'h') && back) V.push(['root', 3, .02]);
      for (const l of limbs) for (const [s, c] of LIMB[l].chain) if (!ids.includes(ix(s, c))) V.push([s, c, leg && !knee && !moved ? (s.startsWith('foot') ? .02 : .12) : .02]);
    }
    if (!V.length) return D;
    return solve(this.body, this.baseFrames[i], D, this.vars(i, D, V, false), t, air ? { at: this.body.com(f), w: 6 } : null);
  }

  /** How well the physics can follow the edited motion, against the same measures on the original. */
  checks(edit, frames) {
    const run = (fr) => {
      const L = momentum(this.body, fr), r = [];
      this.phases.forEach(([a, b, k], n) => {
        if (k !== 'air' || b - a < 8) return;
        const s = L.slice(a + 2, b - 2).map(v => v[1]), mean = s.reduce((x, y) => x + y, 0) / s.length;
        r.push({ phase: n, mean, spread: Math.sqrt(s.reduce((x, y) => x + (y - mean) ** 2, 0) / s.length) / Math.max(20, Math.abs(mean)) });
      });
      return r;
    };
    this.cache.mom ??= run(this.cache.base);
    const now = run(frames), res = { air: [], floor: 0 };
    now.forEach((m, n) => { const o = this.cache.mom[n]; res.air.push({ phase: m.phase, spin: m.mean / o.mean - 1, uneven: Math.max(0, m.spread - o.spread) }); });
    // sinking into the floor deeper than the original
    let deep = 0;
    frames.forEach((fr, i) => { if (!fr.D.some(v => v)) return;
      const f = this.body.fk(fr); for (const c of this.body.contacts) { const z = add(f.o[c.seg], mv(f.R[c.seg], c.local))[2], z0 = add(this.baseFk[i].o[c.seg], mv(this.baseFk[i].R[c.seg], c.local))[2];
        deep = Math.max(deep, Math.min(0, z0) - z); }
      const hd = add(f.o[3], mv(f.R[3], this.body.seg[3].distal))[2]; deep = Math.max(deep, -hd); });
    res.floor = deep;
    return res;
  }

  /** What the engine reads: per phase, joint angles over normalized time and the changes against the original. */
  export(edit, samples = 33) {
    const fr = this.evaluate(edit), T = this.timing(edit);
    const at = (list, x) => { const j = Math.min(this.n - 2, Math.floor(x)), u = x - j; return list(j).map((v, k) => v + (list(j + 1)[k] - v) * u); };
    const r = v => +v.toFixed(5);
    return {
      format: 'tumble-pose-edit/1', clip: this.name, base: this.id, source: this.source, joints: SEG,
      note: 'angles[s][3*seg+c], c = flex, abd, rot, rad (tumble::Pose); offset = edited - original at the same phase; s = 0..samples-1 evenly over the phase',
      phases: this.phases.map(([a, b, kind], n) => {
        if (a === b) return null;   // a linking skill ends on its landing frame
        const xs = Array.from({ length: samples }, (_, s) => { const t = this.t[a] + (this.t[b] - this.t[a]) * s / (samples - 1); let i = a; while (i < b - 1 && this.t[i + 1] < t) i++; return i + (t - this.t[i]) / (this.t[i + 1] - this.t[i]); });
        return { kind, duration: r(T[n].T), originalDuration: r(T[n].T0),
          angles: xs.map(x => at(j => fr[j].a, x).map(r)), offset: xs.map(x => at(j => fr[j].D.slice(6), x).map(r)),
          pelvis: xs.map(x => at(j => fr[j].p, x).map(r)), pelvisQuat: xs.map(x => { const j = Math.min(this.n - 2, Math.floor(x)); return slerp(fr[j].q, fr[j + 1].q, x - j).map(r); }) };
      }).filter(Boolean), edit };
  }

  /** The edited motion in the shared clip format (clips/<skill>.json): whole body, every 1/120 s. */
  exportClip(edit) {
    const fr = this.evaluate(edit), dt = 1 / 120, n = Math.round(this.duration(edit) / dt), t0 = this.t0 ?? 0, r = v => +v.toFixed(6), events = {};
    const label = this.events ?? {}, last = this.t.at(-1);
    for (const [k, t] of Object.entries(label)) {
      const x = t - t0; if (x < -1e-6 || x > last + 1e-6) continue;
      let i = 0; while (i < this.n - 2 && this.t[i + 1] < x) i++;
      events[k] = r(t0 + this.timeOf(i + (x - this.t[i]) / (this.t[i + 1] - this.t[i]), edit));
    }
    // time 0 stays on the event it was on
    const zero = Object.entries(label).find(([, t]) => t === 0)?.[0], shift = zero ? events[zero] ?? 0 : 0;
    for (const k in events) events[k] = r(events[k] - shift);
    return { name: this.name, format: 'tumble-skill-clip/1', dt, base: this.id, events, frames: Array.from({ length: n + 1 }, (_, k) => {
      const x = this.frameAt(Math.min(k * dt, this.duration(edit)), edit), j = Math.min(this.n - 2, Math.floor(x)), u = x - j, a = fr[j], b = fr[j + 1], mix = (p, q) => p.map((v, c) => v + (q[c] - v) * u);
      const ang = mix(a.a, b.a);
      return { t: r(t0 + k * dt - shift), ...(this.floor && { floor: r(this.floorAt(x)) }), p: mix(a.p, b.p).map(r), q: slerp(a.q, b.q, u).map(r), a: SEG.map((_, s) => ang.slice(3 * s, 3 * s + 3).map(r)) };
    }) };
  }

  /** The change that puts frame i in the given pose (from another skill): same joints, tilt and height, planted at the same place. */
  match(i, pose) {
    const b = this.baseFrames[i], D = new Array(ND).fill(0);
    for (let k = 0; k < 48; k++) D[6 + k] = pose.a[k] - b.a[k];
    const R = qmat(pose.q), err = d => { const M = qmat(compose(b, d).q); return M.map((v, k) => v - R[k]); };
    for (let it = 0; it < 20; it++) {
      const e = err(D), J = [3, 4, 5].map(c => { const d = D.slice(); d[c] += 1e-5; return err(d).map((v, k) => (v - e[k]) / 1e-5); });
      const A = J.map((u, r) => new Float64Array(J.map((v, c) => u.reduce((s, x, k) => s + x * v[k], 0) + (r === c ? 1e-9 : 0)))), dx = cholesky(A, J.map(u => -u.reduce((s, x, k) => s + x * e[k], 0)));
      dx.forEach((v, c) => { D[3 + c] += v; });
      if (Math.hypot(...dx) < 1e-8) break;
    }
    const mid = f => add(f.o[S.foot_l], f.o[S.foot_r]).map(v => v / 2), d = sub(mid(this.baseFk[i]), mid(this.body.fk(compose(b, D))));
    D[0] += d[0]; D[1] += d[1]; D[2] = pose.p[2] - b.p[2];
    return D;
  }
}
/** Largest difference between two poses in degrees: {part, deg}. */
export function difference(a, b) {
  const parts = { 'body lean': [], hips: ['thigh_l', 'thigh_r'], knees: ['shank_l', 'shank_r'], ankles: ['foot_l', 'foot_r'], back: ['abdomen', 'thorax'], arms: ['upperarm_l', 'upperarm_r'], elbows: ['forearm_l', 'forearm_r'], head: ['head'] };
  let best = { part: '', deg: 0 };
  for (const [part, segs] of Object.entries(parts)) {
    const turn = (p, q) => { const d = Math.abs(p.reduce((s, v, k) => s + v * q[k], 0)); return 2 * Math.acos(Math.min(1, d)) / RAD; };
    const deg = segs.length ? Math.max(...segs.map(s => Math.hypot(...(part === 'elbows' ? [0] : [0, 1, 2]).map(c => a.a[3 * S[s] + c] - b.a[3 * S[s] + c])) / RAD)) : turn(a.q, b.q);
    if (deg > best.deg) best = { part, deg };
  }
  return best;
}
export function dense(d) { const D = new Array(ND).fill(0); if (d) for (const [k, v] of Object.entries(d)) D[k] = v; return D; }
export function sparse(D) { const o = {}; D.forEach((v, i) => { if (Math.abs(v) > 1e-6) o[i] = +v.toFixed(6); }); return o; }

/** Angular momentum about the balance point for each frame (central differences). */
export function momentum(body, fr) {
  const F = fr.map(f => body.fk(f)), C = F.map((f, i) => fr[i].com ?? body.com(f)), L = [];
  for (let i = 0; i < fr.length; i++) {
    const a = Math.max(0, i - 1), b = Math.min(fr.length - 1, i + 1), dt = fr[b].time - fr[a].time, sum = [0, 0, 0];
    const vc = sub(C[b], C[a]).map(v => v / dt);
    for (let s = 0; s < 16; s++) {
      const g = body.seg[s], c = k => add(F[k].o[s], mv(F[k].R[s], g.com)), v = sub(c(b), c(a)).map(x => x / dt);
      const W = mul(F[b].R[s], tr(F[a].R[s])), q = matq(W), sn = Math.hypot(q[1], q[2], q[3]), an = 2 * Math.atan2(sn, Math.abs(q[0])) * Math.sign(q[0] || 1);
      const w = sn > 1e-9 ? [q[1], q[2], q[3]].map(x => x / sn * an / dt) : [0, 0, 0];
      const wl = mv(tr(F[i].R[s]), w), Iw = mv(F[i].R[s], wl.map((x, k) => x * g.inertia[k])), rx = cross(sub(c(i), C[i]), sub(v, vc));
      for (let k = 0; k < 3; k++) sum[k] += Iw[k] + g.mass * rx[k];
    }
    L.push(sum);
  }
  return L;
}

/** Points you can grab: segment and position in that segment's frame. */
export const HANDLES = {
  hips: { seg: 0, local: [0, 0, 0], label: 'Hips' }, chest: { seg: 2, local: [0, 0, .12], label: 'Chest' }, head: { seg: 3, local: [0, 0, .2], label: 'Head' } };
for (const [s, side] of [['l', 'Left'], ['r', 'Right']]) Object.assign(HANDLES, {
  ['elbow_' + s]: { seg: S['forearm_' + s], local: [0, 0, 0], label: side + ' elbow' }, ['hand_' + s]: { seg: S['hand_' + s], local: [0, 0, 0], label: side + ' hand' },
  ['knee_' + s]: { seg: S['shank_' + s], local: [0, 0, 0], label: side + ' knee' }, ['foot_' + s]: { seg: S['foot_' + s], local: [0, 0, 0], label: side + ' foot' },
  ['toe_' + s]: { seg: S['foot_' + s], local: [.1872, 0, -.0675], label: side + ' toes' } });
