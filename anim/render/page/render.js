// Draws a clip on the game figure for render_clip.mjs. No draw loop: the caller steps the clock.
// World: x = travel, y = left, z = up (metres). The camera is orthographic so that the scale is exact.
import * as THREE from './web/three.module.min.js';
import { FigureMesh } from './web/figure.js';
import { Body, S, slerp } from './web/core.js';

const RAD = Math.PI / 180;

/** A clip in the shared format, sampled at any time (lerp p and angles, slerp q). */
class Player {
  constructor(clip, loop) {
    this.fr = clip.frames; this.n = this.fr.length; this.dt = clip.dt; this.t0 = this.fr[0].t || 0;
    this.T = (this.n - 1) * this.dt; this.loop = !!loop;
    const a = this.fr[0].p, b = this.fr[this.n - 1].p;
    this.travel = [b[0] - a[0], b[1] - a[1]];
  }
  pose(t) {
    let k = 0, tau = t - this.t0;
    if (this.loop) { k = Math.floor(tau / this.T); tau -= k * this.T; }
    tau = Math.min(this.T, Math.max(0, tau));
    const x = tau / this.dt, i = Math.min(Math.floor(x), this.n - 2), u = x - i, A = this.fr[i], B = this.fr[i + 1];
    const p = A.p.map((v, c) => v + (B.p[c] - v) * u); p[0] += k * this.travel[0]; p[1] += k * this.travel[1];
    const a = new Array(48);
    for (let s = 0; s < 16; s++) for (let c = 0; c < 3; c++) a[3 * s + c] = A.a[s][c] + (B.a[s][c] - A.a[s][c]) * u;
    return { p, q: slerp(A.q, B.q, u), a };
  }
}

const R = window.R = {};

R.init = async function (o) {
  const [W, H] = o.size;
  const fig = await (await fetch('./web/figure.json')).json();
  const tex = new THREE.TextureLoader();
  const one = async (n, color) => { const t = await tex.loadAsync('./web/' + n + '.webp'); t.flipY = false; t.anisotropy = 4; if (color) t.colorSpace = THREE.SRGBColorSpace; return t; };
  const textures = {};
  await Promise.all(fig.prims.map(async p => { textures[p.name] = { map: await one(p.name, true), normal: await one(p.name + '_n') }; }));

  const renderer = R.renderer = new THREE.WebGLRenderer({ antialias: true, preserveDrawingBuffer: true, alpha: true });
  renderer.setPixelRatio(1); renderer.setSize(W, H, false);
  renderer.shadowMap.enabled = true; renderer.shadowMap.type = THREE.PCFSoftShadowMap;
  document.body.append(renderer.domElement);

  const scene = R.scene = new THREE.Scene(); scene.background = new THREE.Color(o.bg ?? 0xc9ccd4);
  const w = W / o.pxm, h = H / o.pxm;
  const cam = R.cam = new THREE.OrthographicCamera(-w / 2, w / 2, h / 2, -h / 2, .1, 120); cam.up.set(0, 0, 1);
  scene.add(new THREE.HemisphereLight(0xffffff, 0x8a8f99, 1.7));
  const sun = R.sun = new THREE.DirectionalLight(0xffffff, 2.4); sun.castShadow = true; sun.shadow.mapSize.set(2048, 2048); sun.shadow.bias = -.0006; sun.shadow.normalBias = .02;
  Object.assign(sun.shadow.camera, { left: -3, right: 3, top: 3.5, bottom: -3, near: .5, far: 14 }); scene.add(sun, sun.target);

  // floor: a track strip 2 m wide, top at z = 0, a line across every 0.5 m (white every metre), marks repeated on its near side face
  const floor = R.floor = new THREE.Group(); scene.add(floor);
  const box = (sx, sy, sz, c, x, y, z, shadow = true) => { const m = new THREE.Mesh(new THREE.BoxGeometry(sx, sy, sz), new THREE.MeshStandardMaterial({ color: c, roughness: .95 })); m.position.set(x, y, z); m.receiveShadow = shadow; floor.add(m); return m; };
  const X0 = -40, X1 = 80, TH = .14;
  box(X1 - X0 + 40, 60, .02, 0xb9bcc6, (X0 + X1) / 2, 20, -TH - .01);            // hall floor
  box(X1 - X0, 2, TH, 0x4db5d8, (X0 + X1) / 2, 0, -TH / 2);                       // track
  for (const y of [-.94, .94]) box(X1 - X0, .05, .004, 0xffffff, (X0 + X1) / 2, y, 0);
  const thin = new THREE.BoxGeometry(.014, 1.82, .004), thick = new THREE.BoxGeometry(.03, 1.82, .004), tickA = new THREE.BoxGeometry(.014, .004, TH), tickB = new THREE.BoxGeometry(.03, .004, TH);
  const mThin = new THREE.MeshStandardMaterial({ color: 0x2a7f9f, roughness: .95 }), mThick = new THREE.MeshStandardMaterial({ color: 0xffffff, roughness: .95 });
  const count = Math.round((X1 - X0) / .5) + 1, iA = new THREE.InstancedMesh(thin, mThin, count), iB = new THREE.InstancedMesh(thick, mThick, count), iC = new THREE.InstancedMesh(tickA, mThin, count), iD = new THREE.InstancedMesh(tickB, mThick, count);
  let na = 0, nb = 0; const M = new THREE.Matrix4();
  for (let i = 0; i < count; i++) {
    const x = X0 + i * .5, whole = Math.abs(x - Math.round(x)) < 1e-6;
    M.makeTranslation(x, 0, .001); (whole ? iB : iA).setMatrixAt(whole ? nb : na, M);
    M.makeTranslation(x, -1.001, -TH / 2); (whole ? iD : iC).setMatrixAt(whole ? nb : na, M);
    if (whole) nb++; else na++;
  }
  iA.count = iC.count = na; iB.count = iD.count = nb;
  for (const m of [iA, iB, iC, iD]) { m.receiveShadow = true; m.frustumCulled = false; floor.add(m); }

  R.body = new Body(fig.skeleton);
  R.mesh = new FigureMesh(fig, textures);
  R.man = R.mesh.instance(); scene.add(R.man);
  R.bg = scene.background;
  R.opt = { yaw: 0, pitch: 6, follow: false, cx: 0, cz: 1, sigma: .08, quality: .92, ...o };
  return { mass: R.body.mass };
};

R.setClip = function (clip, loop) { R.player = new Player(clip, loop); return { T: R.player.T, travel: R.player.travel, n: R.player.n }; };
R.setGhost = function (clip, loop, color) {
  if (R.ghost) { R.scene.remove(R.ghost); R.ghost = null; R.ghostPlayer = null; }
  if (!clip) return;
  R.ghostPlayer = new Player(clip, loop); R.ghost = R.mesh.instance(color ?? 0x1f2d7a); R.scene.add(R.ghost);
};

/** Mid of hips and shoulders (x, z) of the figure at time t. */
function trunkMid(t) {
  const f = R.body.fk(R.player.pose(t)), h = f.o[0], a = f.o[S.upperarm_l], b = f.o[S.upperarm_r];
  return [(h[0] + (a[0] + b[0]) / 2) / 2, (h[2] + (a[2] + b[2]) / 2) / 2];
}
/** Camera centre (x, z) at time t: the trunk mid smoothed in time (Gaussian, sigma seconds). */
function follow(t) {
  const s = R.opt.sigma; if (!(s > 0)) return trunkMid(t);
  let sw = 0, sx = 0, sz = 0;
  for (let k = -18; k <= 18; k++) { const d = k * s / 6, w = Math.exp(-.5 * (d / s) ** 2), m = trunkMid(t + d); sw += w; sx += w * m[0]; sz += w * m[1]; }
  return [sx / sw, sz / sw];
}

/** Render the figure at clip time t; returns {url (jpeg data URL), [matte (png data URL)], cx, cz, mid, p}. */
R.frame = function (t, over = {}) {
  const o = { ...R.opt, ...over }, pose = R.player.pose(t), f = R.body.fk(pose);
  R.man.pose(f);
  if (R.ghost) R.ghost.pose(R.body.fk(R.ghostPlayer.pose(t + (o.ghostShift || 0))));
  const c = o.follow || o.vfollow ? follow(t) : null, cx = over.cx ?? (o.follow ? c[0] : o.cx), cz = o.vfollow ? c[1] : o.cz, yaw = o.yaw * RAD, pitch = o.pitch * RAD, cp = Math.cos(pitch), D = 30;
  R.cam.position.set(cx + D * cp * Math.sin(yaw), -D * cp * Math.cos(yaw), cz + D * Math.sin(pitch));
  R.cam.lookAt(cx, 0, cz);
  R.sun.position.set(cx - 2, -3, 6); R.sun.target.position.set(cx, 0, .5); R.sun.target.updateMatrixWorld();
  R.renderer.render(R.scene, R.cam);
  const out = { url: R.renderer.domElement.toDataURL('image/jpeg', o.quality), cx, cz, mid: trunkMid(t), p: pose.p };
  if (o.matte) {   // the figure alone on a see-through background, for overlays
    R.floor.visible = false; if (R.ghost) R.ghost.visible = false; R.scene.background = null; R.renderer.setClearColor(0x000000, 0);
    R.renderer.render(R.scene, R.cam); out.matte = R.renderer.domElement.toDataURL('image/png');
    R.floor.visible = true; if (R.ghost) R.ghost.visible = true; R.scene.background = R.bg;
  }
  return out;
};
R.ready = true;
