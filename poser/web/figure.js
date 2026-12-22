// Draws the gymnast from segment frames: a port of figure/include/tumble_figure/bone_pose.hpp
// (28 bones) with dual-quaternion skinning like the game.
import * as THREE from './three.module.min.js';
import { mul, mv, tr, add, sub, qmat, matq, qmul, S, rotZ } from './core.js';

const HELP = [['thorax', 'upperarm_l'], ['thorax', 'upperarm_r'], ['upperarm_l', 'forearm_l'], ['upperarm_r', 'forearm_r'],
  ['pelvis', 'thigh_l'], ['pelvis', 'thigh_r'], ['thigh_l', 'shank_l'], ['thigh_r', 'shank_r']].map(p => p.map(n => S[n]));
const TOES = [[S.foot_l, [.1377, .0139, -.0386], [.1892, .0257, -.0376]], [S.foot_r, [.1377, -.0139, -.0386], [.1892, -.0257, -.0376]]];
const CLAV = [[S.upperarm_l, 1, [-.0246, .0379, .1641]], [S.upperarm_r, -1, [-.0246, -.0379, .1641]]];
const FORE = [S.forearm_l, S.forearm_r];
const axis = (a, t) => qmat([Math.cos(t / 2), ...a.map(v => v * Math.sin(t / 2))]);

function halfSwing(D) {
  const d = matq(D), n = Math.hypot(d[0], d[3]), tw = n > 1e-12 ? [d[0] / n, 0, 0, d[3] / n] : [1, 0, 0, 0];
  let h = qmul(d, [tw[0], 0, 0, -tw[3]]);
  if (h[0] < 0) h = h.map(v => -v);
  h[0] += 1; const m = Math.hypot(...h);
  return qmat(qmul(h.map(v => v / m), tw));
}
function toeBend([, m, t], R, o) {
  const p = add(o, mv(R, m)), d = mv(R, sub(t, m)), target = Math.min(0, p[2]);
  if (p[2] + d[2] >= target - 1e-4) return 0;
  const a = mv(R, [0, 1, 0]), sg = a[0] * d[1] - a[1] * d[0] >= 0 ? 1 : -1, z = th => p[2] + mv(axis(a, sg * th), d)[2];
  if (z(1.0472) <= target) return sg * 1.0472;
  let lo = 0, hi = 1.0472;
  for (let i = 0; i < 20; i++) { const c = (lo + hi) / 2; if (z(c) < target) lo = c; else hi = c; }
  return sg * hi;
}
function clavRot([, side], Rt, Ra) {
  const u = mv(tr(Rt), mv(Ra, [0, 0, -1])), e = Math.acos(Math.max(-1, Math.min(1, -u[2])));
  const phi = Math.min(.55, .33 * Math.max(0, e - .5)), psi = Math.max(-.3, Math.min(.3, .25 * u[0]));
  return mul(axis([0, 0, 1], -side * psi), axis([1, 0, 0], side * phi));
}
/** Takes the forearm turn (palm up / palm down) off the forearm bones; the shader gives it back, growing from elbow to wrist. */
function splitTurn(f) {
  const R = f.R.slice(), turn = [['l', -1], ['r', 1]].map(([s, inward]) => {   // inward: sign of palm down
    const fa = S['forearm_' + s], q = matq(mul(tr(f.R[S['upperarm_' + s]]), f.R[fa]));
    let a = 2 * Math.atan2(q[3], q[0]);
    while (a * inward < -1.2) a += inward * 2 * Math.PI;                       // palm down is up to about 200 deg from palm up
    while (a * inward > 2 * Math.PI - 1.2) a -= inward * 2 * Math.PI;
    R[fa] = mul(f.R[fa], rotZ(-a));
    return a;
  });
  return { f: { R, o: f.o }, turn };
}
/** Skinning transforms [{R, t}] of the 28 bones. */
function skin(f, b) {
  const out = [], put = (R, t) => out.push({ R, t });
  for (let i = 0; i < 16; i++) { const R = mul(f.R[i], tr(b.R[i])); put(R, sub(f.o[i], mv(R, b.o[i]))); }
  for (const [p, c] of HELP) {
    const Lb = mul(tr(b.R[p]), b.R[c]), H = mul(mul(f.R[p], Lb), halfSwing(mul(tr(Lb), mul(tr(f.R[p]), f.R[c]))));
    const R = mul(H, tr(b.R[c])); put(R, sub(f.o[c], mv(R, b.o[c])));
  }
  for (const T of TOES) {
    const s = T[0], m = add(f.o[s], mv(f.R[s], T[1])), mb = add(b.o[s], mv(b.R[s], T[1]));
    const R = mul(mul(axis(mv(f.R[s], [0, 1, 0]), toeBend(T, f.R[s], f.o[s])), f.R[s]), tr(b.R[s])); put(R, sub(m, mv(R, mb)));
  }
  for (const C of CLAV) {
    const Lb = clavRot(C, b.R[2], b.R[C[0]]), R = mul(mul(mul(f.R[2], clavRot(C, f.R[2], f.R[C[0]])), tr(Lb)), tr(b.R[2]));
    put(R, sub(add(f.o[2], mv(f.R[2], C[2])), mv(R, add(b.o[2], mv(b.R[2], C[2])))));
  }
  return out;
}
// chain order for the hemisphere check: parent - helper - child
const PARENT = [-1, 0, 1, 2, 16, 18, 5, 17, 19, 8, 20, 22, 11, 21, 23, 14, 2, 2, 4, 7, 0, 0, 10, 13, 12, 15, 2, 2];
const ORDER = [0, 1, 2, 3, 16, 17, 4, 7, 18, 19, 5, 8, 6, 9, 20, 21, 10, 13, 22, 23, 11, 14, 12, 15, 24, 25, 26, 27];

const DQ_HEAD = `
attribute vec4 bone; attribute vec4 boneW; uniform vec4 dqr[28]; uniform vec4 dqd[28];
uniform vec3 turn; uniform vec3 elbow[2]; uniform vec3 foreAxis[2];   // turn: left, right (rad), 1 / forearm length
vec4 qm(vec4 a, vec4 b) { return vec4(a.w * b.xyz + b.w * a.xyz + cross(a.xyz, b.xyz), a.w * b.w - dot(a.xyz, b.xyz)); }
vec3 qrot(vec4 q, vec3 v) { return v + 2. * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
void turnForearm(vec3 e, vec3 ax, float a, inout vec4 r, inout vec4 d) {
  float h = .5 * a * clamp(dot(e - position, ax) * turn.z, 0., 1.);
  vec4 q = vec4(ax * sin(h), cos(h)); vec3 t = e - qrot(q, e);
  d = qm(r, .5 * vec4(t * q.w + cross(t, q.xyz), -dot(t, q.xyz))) + qm(d, q); r = qm(r, q);
}
void blend(out vec4 r, out vec4 d) {
  ivec4 b = ivec4(bone + .5);
  r = vec4(0.); d = vec4(0.);
  for (int k = 0; k < 4; k++) {
    vec4 rk = dqr[b[k]], dk = dqd[b[k]];
    if (b[k] == 5) turnForearm(elbow[0], foreAxis[0], turn.x, rk, dk);
    else if (b[k] == 8) turnForearm(elbow[1], foreAxis[1], turn.y, rk, dk);
    r += rk * boneW[k]; d += dk * boneW[k];
  }
  float n = length(r); r /= n; d /= n;
}`;
const DQ_NORMAL = 'vec4 dr, dd; blend(dr, dd); vec3 objectNormal = qrot(dr, normal);';
const DQ_POS = 'vec3 transformed = qrot(dr, position) + 2. * (dr.w * dd.xyz - dd.w * dr.xyz + cross(dr.xyz, dd.xyz));';

const bytes = s => { const b = atob(s), a = new Uint8Array(b.length); for (let i = 0; i < b.length; i++) a[i] = b.charCodeAt(i); return a.buffer; };

export class FigureMesh {
  constructor(data, textures) {
    this.bind = { R: data.skeleton.segments.map(s => s.R), o: data.skeleton.segments.map(s => s.origin) };
    this.geo = data.prims.map(p => {
      const g = new THREE.BufferGeometry(), raw = new Uint16Array(bytes(p.pos)), pos = new Float32Array(raw.length);
      for (let i = 0; i < raw.length; i++) pos[i] = p.lo[i % 3] + raw[i] / 65535 * (p.hi[i % 3] - p.lo[i % 3]);
      g.setAttribute('position', new THREE.BufferAttribute(pos, 3));
      const n8 = new Int8Array(bytes(p.nor)), nor = new Float32Array(n8.length); for (let i = 0; i < n8.length; i++) nor[i] = n8[i] / 127;
      g.setAttribute('normal', new THREE.BufferAttribute(nor, 3));
      g.setAttribute('uv', new THREE.BufferAttribute(new Float32Array(bytes(p.uv)), 2));
      g.setAttribute('bone', new THREE.BufferAttribute(new Uint8Array(bytes(p.joints)), 4));
      g.setAttribute('boneW', new THREE.BufferAttribute(new Uint8Array(bytes(p.weights)), 4, true));
      g.setIndex(new THREE.BufferAttribute(new Uint32Array(bytes(p.index)), 1));
      return { name: p.name, g };
    });
    this.textures = textures;
  }
  /** A drawable copy; ghost = a flat, see-through silhouette. */
  instance(ghost) {
    const u = { dqr: { value: Array.from({ length: 28 }, () => new THREE.Vector4()) }, dqd: { value: Array.from({ length: 28 }, () => new THREE.Vector4()) },
      turn: { value: new THREE.Vector3() }, elbow: { value: FORE.map(s => new THREE.Vector3(...this.bind.o[s])) }, foreAxis: { value: FORE.map(s => new THREE.Vector3(...mv(this.bind.R[s], [0, 0, 1]))) } };
    const perLength = 1 / Math.hypot(...sub(this.bind.o[S.hand_l], this.bind.o[S.forearm_l]));
    const hook = m => { m.onBeforeCompile = s => { Object.assign(s.uniforms, u);
      s.vertexShader = s.vertexShader.replace('#include <common>', '#include <common>' + DQ_HEAD).replace('#include <beginnormal_vertex>', DQ_NORMAL)
        .replace('#include <begin_vertex>', (s.vertexShader.includes('#include <beginnormal_vertex>') && !ghost && !m.isMeshDepthMaterial ? '' : 'vec4 dr, dd; blend(dr, dd);') + DQ_POS); };
      m.customProgramCacheKey = () => m.type + (ghost ? 'g' : ''); return m; };
    const group = new THREE.Group();
    for (const { name, g } of this.geo) {
      const t = this.textures[name], mat = ghost ? new THREE.MeshBasicMaterial({ color: ghost, transparent: true, opacity: .2, depthWrite: false })
        : new THREE.MeshStandardMaterial({ map: t.map, normalMap: t.normal, roughness: name === 'body' ? .55 : .8, side: name === 'body' ? THREE.FrontSide : THREE.DoubleSide });
      const m = new THREE.Mesh(g, hook(mat)); m.frustumCulled = false;
      if (!ghost) { m.castShadow = true; m.receiveShadow = true; m.customDepthMaterial = hook(new THREE.MeshDepthMaterial({ depthPacking: THREE.RGBADepthPacking })); }
      group.add(m);
    }
    if (ghost) group.renderOrder = -1;
    group.pose = f => {
      const { f: g, turn } = splitTurn(f), T = skin(g, this.bind), q = T.map(b => matq(b.R));
      u.turn.value.set(...turn, perLength);
      for (const i of ORDER) if (PARENT[i] >= 0) { let p = q[PARENT[i]]; const side = [S.hand_l, S.hand_r].indexOf(i);
        if (side >= 0) { const h = turn[side] / 2; p = qmul(p, [Math.cos(h), ...mv(this.bind.R[FORE[side]], [0, 0, Math.sin(h)])]); }   // the fully turned end of its forearm
        if (q[i].reduce((s, v, k) => s + v * p[k], 0) < 0) q[i] = q[i].map(v => -v); }
      T.forEach(({ t }, i) => { const [w, x, y, z] = q[i];
        u.dqr.value[i].set(x, y, z, w);
        u.dqd.value[i].set(.5 * (t[0] * w + t[1] * z - t[2] * y), .5 * (-t[0] * z + t[1] * w + t[2] * x), .5 * (t[0] * y - t[1] * x + t[2] * w), -.5 * (t[0] * x + t[1] * y + t[2] * z)); });
    };
    return group;
  }
}
