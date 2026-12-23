// The page: view, dragging, sliders, timeline, saving. The motion logic is in core.js.
import * as THREE from './three.module.min.js';
import { FigureMesh } from './figure.js';
import { Body, Clip, HANDLES, ND, S, ix, emptyEdit, dense, sparse, difference, compose, add, mv, sub, len, slerp, readStyle } from './core.js';

const $ = id => document.getElementById(id), el = (t, o = {}, ...c) => { const e = Object.assign(document.createElement(t), o); e.append(...c); return e; };
const DEG = 180 / Math.PI, css = v => { const s = getComputedStyle(probe); probe.style.color = `var(${v})`; return s.color; };
const probe = el('i', { hidden: true }); document.body.append(probe);
const TWISTY = ['round_off', 'half_twist', 'full_twist', 'one_half_twist', 'double_full', 'full_full_tuck', 'full_full_layout', 'miller'], STORE = 'pose-studio-1';

// ---- loading with real progress
async function load() {
  const files = [['figure.json', 4.54e6], ['motions.json', .36e6]], total = files.reduce((s, f) => s + f[1], 0); let got = 0;
  const [fig, motions] = await Promise.all(files.map(async ([f]) => {
    const r = await fetch(f); if (!r.ok) throw Error(`${f}: ${r.status}`);
    const rd = r.body.getReader(), parts = [];
    for (;;) { const { done, value } = await rd.read(); if (done) break; parts.push(value); got += value.length; $('prog').value = Math.min(1, got / total); }
    return JSON.parse(await new Blob(parts).text());
  }));
  const tex = new THREE.TextureLoader(), one = async (n, color) => { const t = await tex.loadAsync(n + '.webp'); t.flipY = false; t.anisotropy = 8; if (color) t.colorSpace = THREE.SRGBColorSpace; return t; };
  const textures = {};
  await Promise.all(fig.prims.map(async p => { textures[p.name] = { map: await one(p.name, true), normal: await one(p.name + '_n') }; }));
  return { fig, motions, textures };
}

let D;
try { D = await load(); } catch (e) { $('loadmsg').textContent = `Loading failed (${e.message}). Reload the page to try again.`; $('prog').hidden = true; throw e; }
const body = new Body(D.fig.skeleton), clips = D.motions.map(m => new Clip(body, m));

// ---- scene (z up, like the physics)
const view = $('view'), renderer = new THREE.WebGLRenderer({ antialias: true });
renderer.setPixelRatio(Math.min(devicePixelRatio, 2)); renderer.shadowMap.enabled = true; renderer.shadowMap.type = THREE.PCFSoftShadowMap;
view.prepend(renderer.domElement);
const scene = new THREE.Scene(); scene.background = new THREE.Color(0xd4d6de); scene.fog = new THREE.Fog(0xd4d6de, 12, 38);
const cam = new THREE.PerspectiveCamera(28, 1, .1, 60); cam.up.set(0, 0, 1);
scene.add(new THREE.HemisphereLight(0xffffff, 0x8a8f99, 1.7));
const sun = new THREE.DirectionalLight(0xffffff, 2.4); sun.castShadow = true; sun.shadow.mapSize.set(2048, 2048); sun.shadow.bias = -.0006; sun.shadow.normalBias = .02;
Object.assign(sun.shadow.camera, { left: -2.5, right: 2.5, top: 2.5, bottom: -2.5, near: .5, far: 12 }); scene.add(sun, sun.target);
// the track gives way under the feet: a round dent, x y = place, z = height, w = radius
const dent = { value: new THREE.Vector4(0, 0, 0, .6) };
const giving = m => { m.onBeforeCompile = s => { s.uniforms.dent = dent;
  s.vertexShader = s.vertexShader.replace('#include <common>', '#include <common>\nuniform vec4 dent;')
    .replace('#include <beginnormal_vertex>', 'vec2 dv = (modelMatrix * vec4(position, 1.)).xy - dent.xy; float du = max(0., 1. - dot(dv, dv) / (dent.w * dent.w)); vec3 objectNormal = normalize(vec3(dv * 4. * dent.z * du / (dent.w * dent.w), 1.));')
    .replace('#include <begin_vertex>', 'vec3 transformed = position + vec3(0., 0., dent.z * du * du);'); }; return m; };
const plane = (w, h, c, z, seg = [1, 1]) => { const m = new THREE.Mesh(new THREE.PlaneGeometry(w, h, ...seg), giving(new THREE.MeshStandardMaterial({ color: c, roughness: .95 }))); m.position.set(2, 0, z); m.receiveShadow = true; scene.add(m); return m; };
for (const y of [-20.99, 20.99]) plane(160, 40, 0xb4b6c2, -.012).position.y = y;   // the hall floor, left and right of the track
plane(110, 2, 0x4db5d8, -.006, [1100, 20]);
for (const y of [-.94, .94]) plane(110, .05, 0xffffff, -.003, [1100, 1]).position.y = y;
for (let x = -20; x <= 45; x++) { const m = plane(.015, 1.8, 0x83cde5, -.003, [1, 18]); m.position.x = x; }
const mesh = new FigureMesh(D.fig, D.textures), man = mesh.instance(), ghost = mesh.instance(0x1f2d7a), mate = mesh.instance(0xe06a00); scene.add(man, ghost, mate);
const line = (color, w) => { const l = new THREE.Line(new THREE.BufferGeometry(), new THREE.LineBasicMaterial({ color, transparent: true, opacity: w })); l.frustumCulled = false; scene.add(l); return l; };
const arc = line(0xcf2030, .9), arc0 = line(0x1f2d7a, .45);
const stick = new THREE.Group(); scene.add(stick); const stickMat = new THREE.MeshBasicMaterial({ color: 0x0b9a4a, depthTest: false, transparent: true, opacity: .9 });
const BONES = [['hd', 'sh'], ['sh', 'hip'], ['hip', 'kn'], ['kn', 'an'], ['an', 'toe'], ['sh', 'el'], ['el', 'wr']];
for (const _ of BONES) { const m = new THREE.Mesh(new THREE.CylinderGeometry(.016, .016, 1, 8), stickMat); m.renderOrder = 5; stick.add(m); }

// ---- state
const st = { clip: 0, i: 0, playing: false, speed: .5, part: 'hips', handle: 'hips', edits: {}, notes: {}, pick: {}, styles: {}, style: '', undo: [], redo: [], cam: 'side', yaw: -Math.PI / 2, pitch: .06, dist: 5.4 };
let chain = null;    // the whole pass while it plays: [{clip, frames, x, t0, t1}]
let live = null;     // {i, D}: the pose being dragged, before it is stored
let frames, time = 0;
// every skill can have several starting motions; edits belong to one of them (its id)
const skills = [...new Set(clips.map(c => c.name))], versions = n => clips.filter(c => c.name === n), byId = id => clips.find(c => c.id === id);
// a personal style is a named edit of the whip: st.styles[id] = {name, savedAt, dirty}, its edit is st.edits['style:' + id]
const styleKey = () => st.styles[st.style] ? 'style:' + st.style : '', styled = n => n === 'whip' && !!styleKey();
const by = n => (styled(n) && byId(st.edits[styleKey()]?.base)) || byId(st.pick[n]) || versions(n)[0], keyOf = c => styled(c.name) ? styleKey() : c.id;
const clip = () => by(skills[st.clip]), edit = () => st.edits[keyOf(clip())] ??= emptyEdit(clip());
const editOf = n => {   // as it is in a pass: the first and last whip wear the style too
  const c = by(n), own = st.edits[keyOf(c)] ?? emptyEdit(c);
  return styleKey() && (n === 'whip_first' || n === 'whip_last') && !edited(own) ? c.wear(by('whip'), st.edits[styleKey()], n === 'whip_last', n === 'whip_first') : own;
};
const edited = e => !!e && Object.keys(e.keys).length + Object.keys(e.durations).length > 0 || !!e?.height;
const twisty = () => TWISTY.includes(clip().name);

const state = () => ({ v: 2, edits: st.edits, notes: st.notes, clip: skills[st.clip], pick: st.pick, styles: st.styles, style: st.style });
function persist() { try { localStorage.setItem(STORE, JSON.stringify(state())); } catch { } }
const FIRST8 = ['round_off', 'whip', 'back_handspring', 'back_tuck', 'back_layout', 'full_twist', 'double_full', 'double_back_tuck'];   // older saves kept the skill's number
function restore(s) {   // edits of motions that are no longer here stay in st.edits, untouched
  if (!s?.edits) return;
  for (const [k, e] of [...Object.entries(s.edits), ...Object.entries(s.kept ?? {})]) if (e?.base) st.edits[k.startsWith('style:') ? k : e.base] = { clip: e.clip, base: e.base, keys: e.keys ?? {}, durations: e.durations ?? {}, ...(e.height && { height: e.height }) };
  for (const [id, x] of Object.entries(s.styles ?? {})) if (st.edits['style:' + id]) st.styles[id] = x;
  st.style = st.styles[s.style] ? s.style : '';
  Object.assign(st.notes, s.notes); Object.assign(st.pick, s.pick); const n = skills.indexOf(typeof s.clip === 'number' ? FIRST8[s.clip] : s.clip); if (n >= 0) st.clip = n;
  if (!s.v) for (const n of skills) { const e = versions(n).find(c => edited(st.edits[c.id])); if (e) st.pick[n] = e.id; }   // open where the work was
}
const snap = () => ({ id: keyOf(clip()), edit: structuredClone(edit()) });
function change(fn) { const before = snap(); fn(edit()); if (JSON.stringify(before.edit) === JSON.stringify(edit())) return; st.undo.push(before); if (st.undo.length > 200) st.undo.shift(); st.redo = []; if (styled(clip().name)) st.styles[st.style].dirty = true; $('saved').textContent = ''; refresh(); persist(); }
function back(from, to) { const s = from.pop(); if (!s) return; if (s.id !== keyOf(clip())) { if (s.id.startsWith('style:')) { st.style = s.id.slice(6); pick(skills.indexOf('whip')); } else { const c = byId(s.id); if (c.name === 'whip') st.style = ''; st.pick[c.name] = c.id; pick(skills.indexOf(c.name)); } } if (styled(clip().name)) st.styles[st.style].dirty = true; to.push(snap()); st.edits[s.id] = s.edit; refresh(); persist(); }

// ---- pose now
function poseAt(list, x) {
  const j = Math.max(0, Math.min(list.length - 2, Math.floor(x))), u = Math.max(0, Math.min(1, x - j)), a = list[j], b = list[j + 1], mix = (p, q) => p.map((v, k) => v + (q[k] - v) * u);
  return u === 0 ? a : { p: mix(a.p, b.p), q: slerp(a.q, b.q, u), a: mix(a.a, b.a) };
}
const nowPose = () => chain ? chainPose() : live ? compose(clip().baseFrames[live.i], live.D) : poseAt(frames, st.i);
const nowD = () => live ? live.D : frames[Math.round(st.i)].D;
let dirty = true; const draw = () => { dirty = true; };

function realFrame(x) {   // the real athlete at the same stage of the skill
  const c = clip(), R = c.real; if (!R) return null;
  const [a, b, e] = R.events, P = c.phases, t = c.t[Math.floor(x)] + (x % 1) * ((c.t[Math.ceil(x)] ?? 0) - c.t[Math.floor(x)]);
  const t1 = c.t[P[0][1]], t2 = c.t[P[1][1]], rt = t <= t1 ? a + (b - a) * t / t1 : t <= t2 ? b + (e - b) * (t - t1) / (t2 - t1) : e + (t - t2);
  const F = R.frames; let k = 0; while (k < F.length - 2 && F[k + 1].t < rt) k++;
  if (rt > F.at(-1).t + .03) return null;
  const u = Math.max(0, Math.min(1, (rt - F[k].t) / (F[k + 1].t - F[k].t))), o = {};
  for (const j of ['hd', 'sh', 'hip', 'kn', 'an', 'toe', 'el', 'wr']) o[j] = F[k][j].map((v, n) => v + (F[k + 1][j][n] - v) * u);
  return o;
}

function render() {
  const c = clip(), f = body.fk(nowPose()); man.pose(f); view.frame = f;
  const now = chain?.now, on = now ? now.c.phases[now.c.phaseAt(Math.round(now.c.frameAt(Math.min(time, now.t1) - now.t0, editOf(now.name))))] : c.phases[c.phaseAt(Math.round(st.i))];
  const low = (on[2] === 'hands' ? [S.hand_l, S.hand_r] : [S.foot_l, S.foot_r]).map(s => f.o[s]); dent.value.set((low[0][0] + low[1][0]) / 2 + (f.R[S.foot_l][0] + f.R[S.foot_r][0]) * .04, (low[0][1] + low[1][1]) / 2, chain ? chainFloor() : c.floorAt(st.i), .6);
  ghost.visible = $('ghost').ariaPressed === 'true' && (edited(edit()) || !!live) && !chain;
  if (ghost.visible) ghost.pose(body.fk(poseAt(c.cache.base, st.i)));
  const J = !chain && !st.playing && joinHere(); mate.visible = !!J;
  if (J) { const i = Math.round(st.i); mate.pose(body.fk(compose(c.baseFrames[i], c.match(i, J)))); }
  const R = !chain && $('real').ariaPressed === 'true' && realFrame(st.i); stick.visible = !!R;
  if (R) {
    const h = f.o[0], s = .52 / Math.max(.3, Math.hypot(R.sh[0] - R.hip[0], R.sh[1] - R.hip[1])), P = n => new THREE.Vector3(h[0] + (R[n][0] - R.hip[0]) * Math.min(1.25, s), h[1], h[2] + (R[n][1] - R.hip[1]) * Math.min(1.25, s));
    BONES.forEach(([a, b], n) => { const A = P(a), B = P(b), m = stick.children[n], d = B.clone().sub(A); m.position.copy(A).addScaledVector(d, .5); m.scale.y = d.length() || 1e-3; m.quaternion.setFromUnitVectors(new THREE.Vector3(0, 1, 0), d.normalize()); });
  }
  // the camera follows the original so that dragging the hips visibly moves them
  const b = chain ? chainPose().p : poseAt(c.cache.base, st.i).p, x = b[0], z = .92 + Math.max(0, b[2] - 1) * .8, cp = Math.cos(st.pitch);
  const wide = view.clientWidth / view.clientHeight, dist = st.dist * Math.max(1, .95 / wide);
  cam.position.set(x + dist * cp * Math.cos(st.yaw), dist * cp * Math.sin(st.yaw), z + dist * Math.sin(st.pitch)); cam.lookAt(x, 0, z);
  sun.position.set(x - 2, -3, 6); sun.target.position.set(x, 0, .5);
  renderer.render(scene, cam); dots(f); 
}
const screen = p => { const v = new THREE.Vector3(...p).project(cam); return [(v.x + 1) / 2 * view.clientWidth, (1 - v.y) / 2 * view.clientHeight]; };
const spot = (f, h) => add(f.o[HANDLES[h].seg], mv(f.R[HANDLES[h].seg], HANDLES[h].local));

const NS = 'http://www.w3.org/2000/svg', dotEls = {};
for (const h of Object.keys(HANDLES)) {
  const g = document.createElementNS(NS, 'g'), mk = (t, a) => { const e = document.createElementNS(NS, t); for (const k in a) e.setAttribute(k, a[k]); g.append(e); return e; };
  mk('circle', { class: 'hit', r: 16 }); mk('circle', { class: 'dot', r: h === 'hips' ? 11 : 7 }); if (h === 'hips') g.classList.add('big');
  g.label = mk('text', { x: 15, y: 5 }); g.dataset.h = h; $('dots').append(g); dotEls[h] = g;
}
function dots(f) {
  const near = Math.sin(st.yaw) < 0 ? '_r' : '_l', mirror = $('mirror').checked;
  for (const [h, g] of Object.entries(dotEls)) {
    const hide = st.playing || mirror && /_[lr]$/.test(h) && !h.endsWith(near); g.style.display = hide ? 'none' : ''; if (hide) continue;
    const [x, y] = screen(spot(f, h)); g.setAttribute('transform', `translate(${x.toFixed(1)} ${y.toFixed(1)})`);
    g.classList.toggle('on', h === st.handle); g.label.textContent = h === st.handle ? HANDLES[h].label.replace(mirror ? /^(Left|Right) (.)/ : /$^/, (_, a, b) => b.toUpperCase()) : '';
  }
}
new ResizeObserver(() => { const w = view.clientWidth, h = view.clientHeight; if (!w || !h) return; renderer.setSize(w, h, false); cam.aspect = w / h; cam.updateProjectionMatrix(); draw(); }).observe(view);

// ---- neighbours: every skill is its own clip, so its first and last pose have to fit the skills around it
const SALTOS = ['back_tuck', 'back_pike', 'back_layout', 'half_twist', 'full_twist', 'one_half_twist', 'double_full'], BIG = ['double_back_tuck', 'double_layout', 'full_full_tuck', 'full_full_layout', 'miller', 'triple_back_tuck'];
const AFTER = { round_off: ['whip_first', 'handspring_link'], whip_first: ['whip', 'back_handspring'], whip_last: [...BIG, ...SALTOS], handspring_link: [...SALTOS, ...BIG],
  whip: ['whip', 'whip_last', 'back_handspring', ...BIG], back_handspring: ['whip', 'whip_last', ...SALTOS] };
const before = n => Object.keys(AFTER).filter(k => AFTER[k].includes(n)).sort((a, b) => (b === n) - (a === n));
const joinPick = {};   // skill -> {prev, next}
const joins = () => { const n = clip().name; if (styled(n)) return { prev: n, next: n }; const j = joinPick[n] ??= { prev: before(n)[0], next: AFTER[n]?.[0] }; return j; };
const plain = n => { const c = n === 'whip' && !styled(clip().name) ? byId(st.pick[n]) ?? versions(n)[0] : by(n); return c.evaluate(st.edits[c.id] && n !== clip().name ? st.edits[c.id] : emptyEdit(c)); };   // next to a skill that is not in the style: the standard whip
const endPose = n => { if (n !== clip().name && styleKey() && /^whip/.test(n)) return plain(n).at(-1); const c = by(n); return n === clip().name ? frames.at(-1) : c.evaluate(editOf(n)).at(-1); };
const startPose = n => n === clip().name ? frames[0] : styleKey() && /^whip/.test(n) ? plain(n)[0] : by(n).evaluate(editOf(n))[0];
function joinHere() { const i = Math.round(st.i), j = joins(); return st.join === false ? null : i === 0 && j.prev ? cachedPose('prev') : i === clip().n - 1 && j.next ? cachedPose('next') : null; }
let poseCache = {}; const cachedPose = k => poseCache[k] ??= k === 'prev' ? endPose(joins().prev) : startPose(joins().next);
function joinPanel() {
  poseCache = {}; const c = clip(), j = joins(), rows = [];
  for (const [k, text, i, list] of [['prev', 'Starts where this ends:', 0, styled(c.name) ? ['whip'] : before(c.name)], ['next', 'Ends where this starts:', c.n - 1, styled(c.name) ? ['whip'] : AFTER[c.name]]]) {
    if (!list?.length) continue;
    const s = el('select', { id: 'join-' + k, onchange: () => { j[k] = s.value; joinPanel(); draw(); } }, ...list.map(n => el('option', { value: n, textContent: by(n).title, selected: n === j[k] }))); s.ariaLabel = text;
    const d = difference(frames[i], cachedPose(k)), ok = d.deg < 5;
    const m = el('button', { textContent: 'Match', disabled: d.deg < .5, onclick: () => { const p = cachedPose(k); st.i = i; change(e => { e.keys[i] = sparse(c.match(i, p)); }); } });
    rows.push(el('div', { className: 'join' }, el('p', { textContent: text }), s, el('button', { textContent: 'Show', onclick: () => go(i) }), m, el('p', { className: 'soft', textContent: ok ? 'The poses fit.' : `Biggest gap: ${d.part}, ${Math.round(d.deg)}°. Shown in orange.` })));
  }
  $('joins').replaceChildren(...(rows.length ? rows : [el('p', { className: 'soft', textContent: 'No neighbours.' })]));
}

// ---- the whole pass, with every edit in it
function buildChain() {
  const n = clip().name, names = ['round_off', ...(n === 'handspring_link' || SALTOS.includes(n) ? ['handspring_link', SALTOS.includes(n) ? n : 'back_layout']
    : n === 'back_handspring' ? ['whip_first', n, 'whip_last', 'back_layout'] : ['whip_first', ...Array(4).fill('whip'), 'whip_last', BIG.includes(n) ? n : 'double_back_tuck'])];
  let t = 0, x = 0, prev = null; const done = {};
  return names.map(name => {
    const c = by(name), fr = done[name] ??= c.evaluate(editOf(name)), foot = f => { const k = body.fk(f); return (k.o[S.foot_l][0] + k.o[S.foot_r][0]) / 2; };
    if (prev) x += foot(prev) - foot(fr[0]);
    const r = { name, c, fr, x, t0: t, t1: t + c.duration(editOf(name)), from: prev }; t = r.t1; prev = fr.at(-1); return r;
  });
}
function chainPose() {
  const s = chain.find(k => time < k.t1) ?? chain.at(-1), t = Math.min(time, s.t1) - s.t0, p = poseAt(s.fr, s.c.frameAt(t, editOf(s.name)));
  const o = { p: [p.p[0] + s.x, p.p[1], p.p[2]], q: p.q, a: p.a }, B = .06;
  if (s.from && t < B) { const u = 1 - t / B, w = u * u * (3 - 2 * u), a = s.fr[0], f = s.from; o.a = o.a.map((v, k) => v + w * (f.a[k] - a.a[k])); o.p[2] += w * (f.p[2] - a.p[2]); o.q = slerp(o.q, f.q, w * Math.min(1, u)); }
  chain.now = s; return o;
}
const chainFloor = () => { const s = chain.now, t = Math.min(time, s.t1) - s.t0; return s.c.floorAt(s.c.frameAt(t, editOf(s.name))); };

// ---- dragging a joint, turning the view
const PART = { hips: 'hips', chest: 'back', head: 'head', elbow: 'arms', hand: 'arms', knee: 'legs', foot: 'legs', toe: 'legs' };
let grab = null; const touches = new Map();
view.addEventListener('pointerdown', e => {
  if (e.target.closest('button') || !frames) return;
  const g = e.target.closest('#dots g'); touches.set(e.pointerId, e); view.setPointerCapture(e.pointerId); e.preventDefault();
  stop();
  if (g && touches.size === 1) {
    const i = Math.round(st.i); st.i = i; time = clip().timeOf(i, edit()); st.handle = g.dataset.h; st.part = PART[st.handle.split('_')[0]];
    const D0 = frames[i].D.slice(), p = spot(body.fk(compose(clip().baseFrames[i], D0)), st.handle), n = cam.getWorldDirection(new THREE.Vector3());
    grab = { i, D0, p, plane: new THREE.Plane().setFromNormalAndCoplanarPoint(n, new THREE.Vector3(...p)) }; grab.start = hit(e); panel(); draw();
  } else grab = null;
});
function hit(e) { const r = view.getBoundingClientRect(), ray = new THREE.Raycaster(); ray.setFromCamera(new THREE.Vector2((e.clientX - r.left) / r.width * 2 - 1, 1 - (e.clientY - r.top) / r.height * 2), cam); const v = new THREE.Vector3(); return ray.ray.intersectPlane(grab.plane, v) ? v.toArray() : null; }
view.addEventListener('pointermove', e => {
  const old = touches.get(e.pointerId); if (!old) return;
  if (grab) grab.last = e;
  else if (touches.size === 2) { const o = [...touches.values()].find(t => t.pointerId !== e.pointerId), d = t => Math.hypot(t.clientX - o.clientX, t.clientY - o.clientY); zoom(d(old) / Math.max(1, d(e))); }
  else { st.yaw -= (e.clientX - old.clientX) * .007; st.pitch = Math.max(-.05, Math.min(1.3, st.pitch + (e.clientY - old.clientY) * .005)); st.cam = ''; cams(); }
  touches.set(e.pointerId, e); draw();
});
function dragStep() {
  if (!grab?.last || !grab.start) return; const h = hit(grab.last); grab.last = null; if (!h) return;
  let d = sub(h, grab.start); if (Math.abs(Math.sin(st.yaw)) > .85 && $('mirror').checked) d[1] = 0;
  live = { i: grab.i, D: clip().drag(grab.i, grab.D0, st.handle, add(grab.p, d), { mirror: $('mirror').checked, holdChest: $('hold').checked }) }; values(); draw();
}
const drop = e => { if (!touches.delete(e.pointerId)) return; if (grab) { dragStep(); if (live) { const l = live; live = null; change(ed => { ed.keys[l.i] = sparse(l.D); }); } grab = null; } };
view.addEventListener('pointerup', drop); view.addEventListener('pointercancel', drop);
const zoom = k => { st.dist = Math.max(2, Math.min(14, st.dist * k)); draw(); };
view.addEventListener('wheel', e => { e.preventDefault(); zoom(Math.exp(e.deltaY * .0012)); }, { passive: false });
const CAMS = { side: ['Side', -Math.PI / 2, .06], three: ['3/4', -2.2, .2], front: ['Front', Math.PI, .08], other: ['Other side', Math.PI / 2, .06] };
function cams() { $('cams').replaceChildren(...Object.entries(CAMS).map(([k, [l, y, p]]) => { const b = el('button', { textContent: l, onclick: () => { Object.assign(st, { cam: k, yaw: y, pitch: p, dist: 5.4 }); cams(); draw(); } }); b.ariaPressed = st.cam === k; return b; })); }

// ---- sliders. v: [indices], show: joint angle in degrees (or cm for positions)
const two = (s, c) => [ix(s + '_l', c), ix(s + '_r', c)];
const PARTS = {
  whole: ['Body', [['Lean', [3], 'towards the start', 'towards the end', 70], ['Forward', [0], 'back', 'forward', 40, 'cm'], ['Height', [2], 'lower', 'higher', 40, 'cm'], ['Tip sideways', [4], 'right', 'left', 45], ['Turn', [5], 'right', 'left', 60]]],
  hips: ['Hips', [['Hip bend', two('thigh', 0), 'arched', 'piked'], ['Legs apart', two('thigh', 1), 'together', 'wide'], ['Leg turn', two('thigh', 2), 'in', 'out']]],
  legs: ['Legs', [['Knee bend', two('shank', 0), 'straight', 'bent'], ['Point toes', two('foot', 0), 'flexed', 'pointed']]],
  back: ['Back', [['Lower back', [ix('abdomen', 0)], 'arched', 'rounded'], ['Upper back', [ix('thorax', 0)], 'arched', 'rounded'], ['Side bend', [ix('abdomen', 1), ix('thorax', 1)], 'right', 'left'], ['Shoulders turned', [ix('abdomen', 2), ix('thorax', 2)], 'right', 'left']]],
  arms: ['Arms', [['Raise', two('upperarm', 0), 'down', 'overhead'], ['Out to the side', two('upperarm', 1), 'in', 'out'], ['Arm turn', two('upperarm', 2), 'in', 'out'], ['Elbow bend', two('forearm', 0), 'straight', 'bent'], ['Forearm turn', two('forearm', 2), 'palm down', 'palm up'], ['Wrist', two('hand', 0), 'back', 'forward']]],
  head: ['Head', [['Nod', [ix('head', 0)], 'back', 'chin in'], ['Tilt', [ix('head', 1)], 'right', 'left'], ['Turn', [ix('head', 2)], 'right', 'left']]] };
let rows = [];
function panel() {
  $('parts').replaceChildren(...Object.entries(PARTS).map(([k, [l]]) => { const b = el('button', { textContent: l, onclick: () => { st.part = k; panel(); draw(); } }); b.ariaPressed = st.part === k; return b; }));
  rows = [];
  for (const [label, ids, lo, hi, range, unit] of PARTS[st.part][1]) {
    const pair = ids.length === 2 && ids[1] - ids[0] >= 9 - 1e-9 || ids.length === 2 && st.part !== 'back';
    const sets = pair && !$('mirror').checked ? [[`Left: ${label.toLowerCase()}`, [ids[0]]], [`Right: ${label.toLowerCase()}`, [ids[1]]]] : [[label, ids]];
    for (const [l, id] of sets) {
      const j = id[0] - 6, c = clip(), k = unit ? 100 : DEG, free = id[0] < 6, sum = st.part === 'back' ? id.length : 1;
      const inp = el('input', { type: 'range', step: unit ? .5 : 1, id: 'sl-' + id.join('-'), min: free ? -range : Math.floor(c.min[j] * k) * sum, max: free ? range : Math.ceil(c.max[j] * k) * sum });
      inp.ariaLabel = l; const out = el('output'); rows.push({ inp, out, id, free, k, sum, unit });
      inp.oninput = () => slide(rows.find(r => r.inp === inp)); inp.onchange = () => settle();
    }
  }
  $('sliders').replaceChildren(...rows.map(r => { const n = PARTS[st.part][1].find(q => q[1].includes(r.id[0])); return el('div', { className: 'sl' }, el('span', { textContent: r.inp.ariaLabel }), r.out, r.inp, el('small', {}, el('span', { textContent: n[2] }), el('span', { textContent: n[3] }))); }));
  values();
}
function values() {
  if (!frames) return; const i = Math.round(live ? live.i : st.i), d = nowD(), a = clip().a[i];
  for (const r of rows) {
    const v = r.free ? d[r.id[0]] : r.sum > 1 ? r.id.reduce((s, x) => s + a[x - 6] + d[x], 0) : r.id.reduce((s, x) => s + a[x - 6] + d[x], 0) / r.id.length;
    if (document.activeElement !== r.inp || !live) r.inp.value = v * r.k;
    r.out.textContent = `${Math.round(v * r.k) + 0}${r.unit ? ' cm' : '°'}`; r.out.className = r.id.some(x => Math.abs(d[x]) > .004) ? 'ch' : '';
  }
}
let slideFrom = null;
function slide(r) {
  stop(); const i = Math.round(st.i); st.i = i;
  slideFrom ??= { i, D: frames[i].D.slice() };
  const D0 = slideFrom.D, a = clip().a[i], want = r.inp.value / r.k, ch = {};
  if (r.free) ch[r.id[0]] = want;
  else { const cur = r.id.reduce((s, x) => s + a[x - 6] + D0[x], 0) / (r.sum > 1 ? 1 : r.id.length), d = (want - cur) / r.sum; for (const x of r.id) ch[x] = D0[x] + d; }
  live = { i, D: clip().set(i, D0, ch), ch: Object.fromEntries(Object.entries(ch).map(([k, v]) => [k, v - D0[k]])) }; values(); draw();
}
function settle() {
  if (!live) { slideFrom = null; return; } const l = live; live = null; slideFrom = null;
  change(e => {
    e.keys[l.i] = sparse(l.D);
    if ($('spread').checked) for (const k of clip().keyList(e)) if (k.i !== l.i) e.keys[k.i] = sparse(clip().set(k.i, frames[k.i].D, Object.fromEntries(Object.entries(l.ch).map(([x, d]) => [x, frames[k.i].D[x] + d]))));
  });
}

// ---- timeline
function bar() {
  const c = clip(), e = edit(), T = c.timing(e).filter(p => p.T0), dur = c.duration(e), pc = t => `${t / dur * 100}%`;
  $('bar').replaceChildren(...T.map((p, n) => { const k = c.phases[n][2], d = el('div', { className: 'ph' + (k === 'air' ? '' : ' floor'), textContent: { air: 'In the air', hands: 'Hands', feet: 'Feet' }[k] }); d.style.left = pc(p.start); d.style.width = pc(p.T); return d; }), el('div', { id: 'head' }));
  $('marks').replaceChildren(...c.keyList(e).map(k => { const m = c.moments.find(m => m.i === k.i), b = el('button', { title: m?.label ?? 'Extra moment', onclick: () => go(k.i) }); b.ariaLabel = b.title; b.dataset.i = k.i; b.style.left = pc(c.timeOf(k.i, e)); b.classList.toggle('edited', !!e.keys[k.i]); return b; }));
  $('timing').replaceChildren(...T.map((p, n) => { const k = c.phases[n][2]; if (n === T.length - 1 && c.phases[n][2] !== 'air') return ''; const set = d => () => change(x => { const v = Math.max(.05, +(p.T + d).toFixed(3)); if (Math.abs(v - p.T0) < .006) delete x.durations[n]; else x.durations[n] = v; });
    const s = el('span', { textContent: `${p.T.toFixed(2)} s` }); if (e.durations[n]) s.style.color = 'var(--red)';
    const a = el('button', { textContent: '−', onclick: set(-.01) }), z = el('button', { textContent: '+', onclick: set(.01) }); a.ariaLabel = 'Shorter'; z.ariaLabel = 'Longer';
    return el('div', { className: 'step' }, el('span', { textContent: { air: 'In the air', hands: 'Hands on the floor', feet: 'Feet on the floor' }[k] }), a, s, z); }).filter(Boolean));
}
function cursor() {
  const c = clip(), i = Math.round(st.i); if ($('head')) $('head').style.left = `${time / c.duration(edit()) * 100}%`;
  const m = c.moments.find(m => m.i === i); $('where').textContent = m ? m.label : edit().keys[i] ? 'Extra moment' : `${time.toFixed(2)} s`;
  for (const b of $('marks').children) b.classList.toggle('now', +b.dataset.i === i);
}
function go(i) { stop(); live = null; st.i = Math.max(0, Math.min(clip().n - 1, i)); time = clip().timeOf(st.i, edit()); values(); cursor(); hint(); draw(); }
const jump = d => { const k = clip().keyList(edit()).map(k => k.i), i = Math.round(st.i); go(d > 0 ? k.find(x => x > i) ?? k[0] : k.filter(x => x < i).at(-1) ?? k.at(-1)); };
const scrub = e => { const r = $('bar').getBoundingClientRect(), t = Math.max(0, Math.min(1, (e.clientX - r.left) / r.width)) * clip().duration(edit()); go(Math.round(clip().frameAt(t, edit()))); };
$('bar').addEventListener('pointerdown', e => { $('bar').setPointerCapture(e.pointerId); scrub(e); }); $('bar').addEventListener('pointermove', e => { if (e.buttons) scrub(e); });

function hint() {
  const c = clip(), i = Math.round(st.i), air = c.phases[c.phaseAt(i)][2] === 'air';
  $('hint').textContent = st.playing ? (chain ? 'Playing the whole pass with your edits. Joins are blended over 0.06 s.' : 'Playing. Stop to edit.') : air ? 'In the air: drag a dot to change the shape. The balance point stays on its arc, so moving the hips also moves the legs and chest.' : 'On the floor: drag the red dot to move the hips. Feet and hands on the floor stay where they are.';
}

// ---- refresh after a change
const setLine = (l, fr) => { l.geometry.dispose(); l.geometry = new THREE.BufferGeometry().setFromPoints(fr.map(f => new THREE.Vector3(...f.com))); };
function refresh() {
  const c = clip(), e = edit(); frames = c.evaluate(e); setLine(arc, frames); setLine(arc0, c.cache.base);
  time = c.timeOf(st.i, e); bar(); cursor(); values(); hint(); checks(); joinPanel();
  heightRow();
  $('undo').disabled = !st.undo.length; $('redo').disabled = !st.redo.length; $('resetall').disabled = !edited(e); $('reset1').disabled = !e.keys[Math.round(st.i)];
  [...$('skills').children].forEach((b, n) => { b.ariaSelected = n === st.clip; b.classList.toggle('edited', versions(skills[n]).some(c => edited(st.edits[c.id]))); }); draw();
}
function checks() {
  const c = clip(), e = edit(), li = (t, k) => el('li', { textContent: t, className: k ?? '' });
  if (!edited(e)) { $('checks').replaceChildren(li('Unchanged. This is the starting motion.')); return; }
  const k = c.checks(e, frames), out = [];
  for (const a of k.air) {
    const T = c.timing(e)[a.phase]; if (e.height) a.spin = (1 + a.spin) * T.T / T.T0 - 1;   // a higher whip needs less spin by itself, the game sees to that
    const p = Math.round(Math.abs(a.spin) * 100), which = k.air.length > 1 ? `Flight ${k.air.indexOf(a) + 1}: ` : '';
    if (p >= 8) out.push(li(`${which}needs ${p}% ${a.spin > 0 ? 'more' : 'less'} rotation from the takeoff than now.`, p > 25 ? 'bad' : 'warn'));
    if (a.uneven > .08) out.push(li(`${which}the rotation speeds up or slows down in a way a body in the air can't. The game will even it out, so it will look a bit different.`, a.uneven > .25 ? 'bad' : 'warn'));
  }
  if (k.floor > .03) out.push(li(`A body part goes ${Math.round(k.floor * 100)} cm into the floor.`, 'bad'));
  if (!out.length) out.push(li('Yes. Rotation and floor contact stay close to the current motion.'));
  $('checks').replaceChildren(...out);
}
const noteKey = () => styled(clip().name) ? styleKey() : clip().name;
function pick(n) {
  stop(); st.clip = n; live = null; st.i = clip().moments[Math.min(2, clip().moments.length - 1)].i; $('mirror').checked = !twisty(); $('note').value = st.notes[noteKey()] ?? '';
  $('version').replaceChildren(...versions(clip().name).map(c => el('option', { value: c.id, textContent: c.version + (edited(st.edits[c.id]) ? ', edited' : ''), selected: c.id === clip().id }))); $('version').disabled = styled(clip().name); stylePanel();
  $('real').disabled = !clip().real; $('real').title = clip().real ? 'Traced from the 2026 Worlds video' : 'No traced athlete for this skill yet'; $('saved').textContent = ''; panel(); refresh(); persist();
}
$('skills').append(...skills.map((k, n) => { const b = el('button', { textContent: by(k).title, onclick: () => pick(n) }); b.role = 'tab'; return b; }));

// ---- personal whip styles
function stylePanel() {
  const whip = clip().name === 'whip', on = styled(clip().name); $('styles').hidden = !whip; $('stylebox').hidden = !on; $('timebox').hidden = on;
  $('save').textContent = on ? 'Save this style' : 'Save this skill'; $('delstyle').textContent = 'Delete style';
  $('style').replaceChildren(el('option', { value: '', textContent: 'Standard whip', selected: !on }), ...Object.entries(st.styles).sort((a, b) => a[1].name.localeCompare(b[1].name)).map(([id, x]) => el('option', { value: id, textContent: x.name || 'My whip', selected: id === st.style })));
  if (on) $('stylename').value = st.styles[st.style].name;
}
function heightRow() {
  if (!styled(clip().name)) return; const h = Math.round((edit().height ?? 0) * 100);
  $('height').value = h; $('heightout').textContent = h ? `${Math.abs(h)} cm ${h > 0 ? 'higher' : 'lower'}` : 'standard'; $('heightout').className = h ? 'ch' : '';
}
const newId = () => Date.now().toString(36) + Math.random().toString(36).slice(2, 6);
function addStyle(name, ed) {
  const id = newId(), c = byId(ed.base); st.edits['style:' + id] = { clip: 'whip', base: c.id, keys: structuredClone(ed.keys), durations: ed.height ? { 1: c.airTime(ed.height) } : {}, ...(ed.height && { height: ed.height }) };
  const names = Object.values(st.styles).map(x => x.name); let n = name, k = 2; while (names.includes(n)) n = `${name} ${k++}`;
  st.styles[id] = { name: n, dirty: true }; st.style = id; pick(skills.indexOf('whip'));
}
$('style').onchange = () => { st.style = $('style').value; pick(st.clip); };
$('newstyle').onclick = () => { const e = edit(); addStyle(styled('whip') ? st.styles[st.style].name.replace(/ \d+$/, '') : 'My whip', { ...e, base: clip().id }); $('stylename').focus(); $('stylename').select(); };
$('stylename').oninput = () => { const x = st.styles[st.style]; x.name = $('stylename').value; x.dirty = true; $('style').selectedOptions[0].textContent = x.name || 'My whip'; persist(); };
$('height').oninput = () => { const h = $('height').value / 100; stop(); change(e => { if (h) { e.height = h; e.durations = { 1: clip().airTime(h) }; } else { delete e.height; e.durations = {}; } }); };
$('delstyle').onclick = async () => {
  if ($('delstyle').textContent === 'Delete style') { $('delstyle').textContent = 'Delete for good?'; return; }
  const id = st.style, had = st.styles[id].savedAt; if (had) try { if (!db) throw Error('not connected yet'); await db.doc(`styles/${id}`).delete(); } catch (e) { $('saved').textContent = `Not deleted (${e?.message ?? e}). Try again.`; $('delstyle').textContent = 'Delete style'; return; }
  delete st.styles[id]; delete st.edits['style:' + id]; delete st.notes['style:' + id]; for (const k of ['undo', 'redo']) st[k] = st[k].filter(s => s.id !== 'style:' + id);
  if (st.style === id) st.style = ''; pick(st.clip);
};
const styleText = () => clip().exportStyle(edit(), st.styles[st.style].name);
$('stylefile').onclick = async () => {
  const name = (st.styles[st.style].name || 'My whip').replace(/[^\p{L}\p{N} _-]/gu, '').trim() || 'My whip';
  try { await files.save({ filename: `${name}.whip.txt`, data: styleText() }); $('saved').textContent = 'File saved.'; }
  catch (e) { if (e?.code !== 'declined') $('saved').textContent = `The file was not saved (${e?.message ?? e}).`; }
};
$('openstyle').onclick = () => $('stylein').click();
$('stylein').onchange = async () => {
  const f = $('stylein').files[0]; $('stylein').value = ''; if (!f) return;
  try { const s = readStyle(await f.text()); if (byId(s.edit.base)?.name !== 'whip') throw Error('it was made on a whip this version does not have'); addStyle(s.name, s.edit); }
  catch (e) { $('saved').textContent = `Could not open the file: ${e.message}.`; }
};

$('version').onchange = () => { st.pick[clip().name] = $('version').value; pick(st.clip); };

// ---- buttons and keys
function stop() { if (st.playing) { st.playing = false; $('play').textContent = 'Play'; $('pass').textContent = 'Play pass'; if (chain) { chain = null; time = clip().timeOf(st.i, edit()); } st.i = Math.round(st.i); hint(); values(); cursor(); } }
function play() { if (st.playing) { stop(); draw(); return; } live = null; st.playing = true; $('play').textContent = 'Stop'; hint(); }
$('play').onclick = play; $('pass').onclick = () => { const was = !!chain; stop(); draw(); if (was) return; live = null; chain = buildChain(); time = 0; st.playing = true; $('pass').textContent = 'Stop'; hint(); }; $('prev').onclick = () => jump(-1); $('next').onclick = () => jump(1); $('fb').onclick = () => go(Math.round(st.i) - 1); $('ff').onclick = () => go(Math.round(st.i) + 1);
$('undo').onclick = () => back(st.undo, st.redo); $('redo').onclick = () => back(st.redo, st.undo);
$('reset1').onclick = () => change(e => { delete e.keys[Math.round(st.i)]; }); $('resetall').onclick = () => change(e => { e.keys = {}; e.durations = {}; delete e.height; });
$('mirror').onchange = () => { panel(); draw(); };
for (const b of ['ghost', 'real']) $(b).onclick = () => { $(b).ariaPressed = $(b).ariaPressed !== 'true'; draw(); };
function speeds() { $('speeds').replaceChildren(...[[.1, 'Slowest'], [.25, 'Slow'], [.5, 'Half'], [1, 'Real speed']].map(([v, l]) => { const b = el('button', { textContent: l, onclick: () => { st.speed = v; speeds(); } }); b.ariaPressed = st.speed === v; return b; })); }
addEventListener('keydown', e => {
  if (/TEXTAREA|SELECT/.test(e.target.tagName) || e.target.type === 'text') return; const z = (e.metaKey || e.ctrlKey) && e.key.toLowerCase() === 'z', range = e.target.type === 'range';
  if (z) { e.preventDefault(); e.shiftKey ? back(st.redo, st.undo) : back(st.undo, st.redo); }
  else if (e.key === ' ' && e.target.tagName !== 'BUTTON' && e.target.type !== 'checkbox') { e.preventDefault(); play(); }
  else if (!range && e.key.startsWith('Arrow') && /Left|Right/.test(e.key)) { e.preventDefault(); const d = e.key === 'ArrowRight' ? 1 : -1; e.shiftKey ? jump(d) : go(Math.round(st.i) + d); }
});

let files = null; if (globalThis.claude?.use) claude.use('downloads').then(d => { files = d; $('stylefile').hidden = !d; }).catch(() => { });
// ---- saving: the edit goes to the page's database, where Claude picks it up
let db = null; const uses = globalThis.claude?.use ? claude.use('db').catch(() => null) : Promise.resolve(null);
uses.then(async d => { db = d;
  if (d) for (const n of skills) if (!versions(n).some(c => edited(st.edits[c.id]))) try {   // edits saved from another device
    const s = await d.doc(`skills/${n}`).get(), v = s.exists && s.data(), c = v && byId(v.base);
    if (c && !versions(n).some(c => edited(st.edits[c.id]))) {
      st.edits[c.id] = structuredClone(v.edit); st.notes[n] ??= v.note ?? '';
      if (n === skills[st.clip]) { st.pick[n] = c.id; pick(st.clip); } else { st.pick[n] = c.id; refresh(); }
    }
  } catch { }
  if (d) try {   // styles saved here before, or on another device
    const s = await d.collection('styles').get(), here = new Set(); let changed = false;
    for (const x of s.docs) {
      const v = x.data(), mine = st.styles[x.id]; here.add(x.id);
      if (!byId(v?.edit?.base) || mine && (mine.dirty || mine.savedAt >= v.savedAt)) continue;
      st.styles[x.id] = { name: String(v.name), savedAt: v.savedAt }; st.edits['style:' + x.id] = structuredClone(v.edit); st.notes['style:' + x.id] = v.note ?? ''; changed = true;
    }
    if (!s.metadata?.fromCache) for (const [id, x] of Object.entries(st.styles)) if (x.savedAt && !x.dirty && !here.has(id)) { delete st.styles[id]; if (st.style === id) st.style = ''; changed = true; }
    if (changed) { if (clip().name === 'whip') pick(st.clip); persist(); }
  } catch { }
  if (!d) { $('copy').hidden = false; $('save').disabled = true; $('saved').textContent = 'Saving is not available in this view. Copy the edit and paste it in the chat.'; } });
$('note').oninput = () => { st.notes[noteKey()] = $('note').value; persist(); };
$('save').onclick = async () => {
  const c = clip(), at = new Date(), doc = { clip: c.name, base: c.id, note: $('note').value.trim(), savedAt: at.toISOString(), edit: structuredClone(edit()) };
  if (!db) { $('saved').textContent = 'Still connecting. Try again in a moment.'; return; }
  $('save').disabled = true; $('saved').textContent = 'Saving…';
  if (styled(c.name)) {
    const id = st.style, x = st.styles[id], name = x.name.trim() || 'My whip'; x.dirty = false;
    try { await db.doc(`styles/${id}`).set({ ...doc, skill: 'whip', name, height: doc.edit.height ?? 0, file: c.exportStyle(doc.edit, name) }); x.savedAt = doc.savedAt; $('saved').textContent = `“${name}” saved. You can pick it again under My whip styles.`; }
    catch (e) { x.dirty = true; $('saved').textContent = `Not saved (${e?.message ?? e}). Try again.`; }
    persist(); $('save').disabled = false; return;
  }
  try { await db.doc(`history/${c.name}-${at.getTime()}`).set(doc); await db.doc(`skills/${c.name}`).set(doc); $('saved').textContent = `${c.title} saved at ${at.toLocaleTimeString([], { hour: '2-digit', minute: '2-digit' })}. Tell Claude in the chat when you want it in the game.`; }
  catch (e) { $('saved').textContent = `Not saved (${e?.message ?? e}). Copy the edit and paste it in the chat instead.`; $('copy').hidden = false; }
  $('save').disabled = false;
};
$('copy').onclick = async () => { const s = JSON.stringify({ note: $('note').value, edit: edit() }); try { await navigator.clipboard.writeText(s); $('saved').textContent = 'Copied.'; } catch { $('note').value = s; $('note').select(); $('saved').textContent = 'Copy the text in the box above.'; } };

// ---- go
let last = 0;
function loop(now) {
  const dt = Math.min(.1, (now - last) / 1000); last = now; dragStep();
  if (chain) { time += dt * st.speed; const s = chain.now; if (s) { $('where').textContent = `${chain.indexOf(s) + 1}. ${s.c.title}`; $('head').style.left = `${time / chain.at(-1).t1 * 100}%`; } if (time > chain.at(-1).t1 + .3) time = 0; draw(); }
  else if (st.playing) { const e = edit(), d = clip().duration(e); time += dt * st.speed; if (time > d + .25 * st.speed) time = 0; st.i = clip().frameAt(Math.min(time, d), e); cursor(); draw(); }
  if (dirty) { dirty = false; render(); }
  requestAnimationFrame(loop);
}
let saved = null; try { saved = JSON.parse(localStorage.getItem(STORE)); } catch { }
const hot = globalThis.claude?.hot; hot?.snapshot?.(state);
restore(saved); if (hot?.data) restore(hot.data);
if (!saved?.edits && !hot?.data?.edits) st.clip = skills.indexOf('whip');
cams(); speeds(); pick(st.clip); $('load').remove(); requestAnimationFrame(loop);
globalThis.studio = { st, clips, go, render, screen, spot, get frames() { return frames; } };
