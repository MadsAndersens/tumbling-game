import * as THREE from 'three';
import { GLTFLoader } from 'three/examples/jsm/loaders/GLTFLoader.js';
import { OrbitControls } from 'three/examples/jsm/controls/OrbitControls.js';
import { RoomEnvironment } from 'three/examples/jsm/environments/RoomEnvironment.js';


// Dual-quaternion skinning, like the game (figure/README: DQS needs chain-neighbour weights).
// Hemisphere: each bone's quaternion is aligned to the vertex's first bone. ?lbs = three.js LBS.
if (!location.search.includes('lbs')) {
  THREE.ShaderChunk.skinning_pars_vertex += /* glsl */`
#ifdef USE_SKINNING
vec4 m2q(mat3 m) {
  float t = m[0][0] + m[1][1] + m[2][2]; vec4 q;
  if (t > 0.0) { float s = sqrt(t + 1.0) * 2.0; q = vec4((m[1][2] - m[2][1]) / s, (m[2][0] - m[0][2]) / s, (m[0][1] - m[1][0]) / s, 0.25 * s); }
  else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) { float s = sqrt(1.0 + m[0][0] - m[1][1] - m[2][2]) * 2.0; q = vec4(0.25 * s, (m[1][0] + m[0][1]) / s, (m[2][0] + m[0][2]) / s, (m[1][2] - m[2][1]) / s); }
  else if (m[1][1] > m[2][2]) { float s = sqrt(1.0 + m[1][1] - m[0][0] - m[2][2]) * 2.0; q = vec4((m[1][0] + m[0][1]) / s, 0.25 * s, (m[2][1] + m[1][2]) / s, (m[2][0] - m[0][2]) / s); }
  else { float s = sqrt(1.0 + m[2][2] - m[0][0] - m[1][1]) * 2.0; q = vec4((m[2][0] + m[0][2]) / s, (m[2][1] + m[1][2]) / s, 0.25 * s, (m[0][1] - m[1][0]) / s); }
  return q;
}
vec4 qmul(vec4 a, vec4 b) { return vec4(a.w * b.xyz + b.w * a.xyz + cross(a.xyz, b.xyz), a.w * b.w - dot(a.xyz, b.xyz)); }
void dqOf(mat4 M, out vec4 r, out vec4 d) { r = m2q(mat3(M)); d = 0.5 * qmul(vec4(M[3].xyz, 0.0), r); }
void dqBlend(mat4 A, mat4 B, mat4 C, mat4 D, vec4 w, out vec4 r, out vec4 d) {
  vec4 r0, d0, r1, d1, r2, d2, r3, d3;
  dqOf(A, r0, d0); dqOf(B, r1, d1); dqOf(C, r2, d2); dqOf(D, r3, d3);
  float s1 = dot(r0, r1) < 0.0 ? -1.0 : 1.0, s2 = dot(r0, r2) < 0.0 ? -1.0 : 1.0, s3 = dot(r0, r3) < 0.0 ? -1.0 : 1.0;
  r = w.x * r0 + s1 * w.y * r1 + s2 * w.z * r2 + s3 * w.w * r3;
  d = w.x * d0 + s1 * w.y * d1 + s2 * w.z * d2 + s3 * w.w * d3;
  float n = length(r); r /= n; d /= n;
}
vec3 qrot(vec4 q, vec3 v) { return v + 2.0 * cross(q.xyz, cross(q.xyz, v) + q.w * v); }
#endif
`;
  THREE.ShaderChunk.skinning_vertex = /* glsl */`
#ifdef USE_SKINNING
  { vec4 r, d; dqBlend(boneMatX, boneMatY, boneMatZ, boneMatW, skinWeight, r, d);
    vec3 p = (bindMatrix * vec4(transformed, 1.0)).xyz;
    vec3 t = 2.0 * (r.w * d.xyz - d.w * r.xyz + cross(r.xyz, d.xyz));
    transformed = (bindMatrixInverse * vec4(qrot(r, p) + t, 1.0)).xyz; }
#endif
`;
  THREE.ShaderChunk.skinnormal_vertex = /* glsl */`
#ifdef USE_SKINNING
  { vec4 r, d; dqBlend(boneMatX, boneMatY, boneMatZ, boneMatW, skinWeight, r, d);
    objectNormal = qrot(r, objectNormal);
    #ifdef USE_TANGENT
    objectTangent = qrot(r, objectTangent);
    #endif
  }
#endif
`;
}
const $ = id => document.getElementById(id);
const bytes = Uint8Array.from(atob(document.getElementById('glb').textContent.trim()), c => c.charCodeAt(0));
const renderer = new THREE.WebGLRenderer({ canvas: $('c'), antialias: true, preserveDrawingBuffer: true });
renderer.setPixelRatio(devicePixelRatio);
renderer.shadowMap.enabled = true;
renderer.shadowMap.type = THREE.PCFSoftShadowMap;
renderer.toneMapping = THREE.ACESFilmicToneMapping;
const scene = new THREE.Scene();
scene.background = new THREE.Color(0xeeece6);
// soft image-based light so the textured skin and fabric read as they will in the game's arena
scene.environment = new THREE.PMREMGenerator(renderer).fromScene(new RoomEnvironment(), 0.04).texture;
scene.environmentIntensity = 0.45;
const camera = new THREE.PerspectiveCamera(35, 1, 0.05, 100);
camera.position.set(1.5, 1.4, 5.5);
const controls = new OrbitControls(camera, renderer.domElement);
controls.target.set(0, 1, 0);
scene.add(new THREE.HemisphereLight(0xffffff, 0x8a8478, 0.9));
const sun = new THREE.DirectionalLight(0xfff4e6, 2.4);
const rim = new THREE.DirectionalLight(0xdde8ff, 0.8); rim.position.set(-4, 3, -5); scene.add(rim);
sun.position.set(3, 8, 4); sun.castShadow = true;
sun.shadow.mapSize.set(2048, 2048);
Object.assign(sun.shadow.camera, { left: -4, right: 4, top: 4, bottom: -4, near: 0.5, far: 20 });
scene.add(sun); scene.add(sun.target);
// track: 2 m wide, panel lines every 1.2 m (x = direction of travel). Track and
// landing mat are height fields that dent where the figure's feet and hands go
// below y = 0: the physics' sole, hand and foam springs let them sink 5-20 cm,
// so a flat floor would show the feet going through it.
function dentSurface(w, d, res, color, y) {
  const g = new THREE.PlaneGeometry(w, d, Math.round(w / res), Math.round(d / res));
  g.rotateX(-Math.PI / 2);
  const m = new THREE.Mesh(g, new THREE.MeshStandardMaterial({ color, roughness: 0.9 }));
  m.position.y = y; m.receiveShadow = true; scene.add(m);
  // solid foam block under the surface (open top), so dents don't show the floor through
  const side = new THREE.MeshStandardMaterial({ color, roughness: 0.95 });
  const block = new THREE.Mesh(new THREE.BoxGeometry(w, 0.3, d), [side, side, new THREE.MeshBasicMaterial({ visible: false }), side, side, side]);
  block.position.y = -0.15; m.add(block);
  return { mesh: m, w, d, res, nx: Math.round(w / res) + 1, nz: Math.round(d / res) + 1, dirty: false };
}
const track = dentSurface(40, 2, 0.04, 0x3b6fb6, 0);
const mat = dentSurface(4, 3, 0.03, 0x2a4f8f, 0.002);   // landing mat (FIG: 0.3 m foam), placed at each clip's landing
mat.mesh.visible = false;
const floor = new THREE.Mesh(new THREE.PlaneGeometry(60, 30), new THREE.MeshStandardMaterial({ color: 0xd9d5cb, roughness: 1 }));
floor.rotation.x = -Math.PI / 2; floor.position.y = -0.3; floor.receiveShadow = true; scene.add(floor);
const lines = new THREE.Group();
for (let x = -20; x <= 20; x += 1.2) {
  const g = new THREE.BufferGeometry().setFromPoints([new THREE.Vector3(x, 0.0015, -1), new THREE.Vector3(x, 0.0015, -0.85), new THREE.Vector3(x, 0.0015, 0.85), new THREE.Vector3(x, 0.0015, 1)]);
  lines.add(new THREE.LineSegments(g,   // panel marks at the edges only, so they don't float over dents
     new THREE.LineBasicMaterial({ color: 0x5d8bcc })));
}
scene.add(lines);

let mixer, actions = {}, current, skel, body, model;
const hips = new THREE.Vector3();
const contactVerts = [];
const tmpV = new THREE.Vector3();
window.__dentInfo = () => { let mn = 1e9; for (const [m, i] of contactVerts) { m.getVertexPosition(i, tmpV); tmpV.applyMatrix4(m.matrixWorld); mn = Math.min(mn, tmpV.y); } let my = 0; const p = mat.mesh.geometry.attributes.position; for (let i = 0; i < p.count; ++i) my = Math.min(my, p.getY(i)); return { n: contactVerts.length, minVertY: mn, minMatY: my, matVis: mat.mesh.visible, matX: mat.mesh.position.x }; };
function dent() {
  for (const S of [track, mat]) {
    const pos = S.mesh.geometry.attributes.position;
    if (S.dirty) { for (let i = 0; i < pos.count; ++i) pos.setY(i, 0); S.dirty = false; }
  }
  // bone matrices are normally refreshed during render; refresh now so the dent matches this frame
  model.updateMatrixWorld(true);
  for (const m of body) m.skeleton.update();
  const R = 0.10;   // foam spreads the dent ~10 cm round the contact
  for (const [m, i] of contactVerts) {
    m.getVertexPosition(i, tmpV); tmpV.applyMatrix4(m.matrixWorld);
    if (tmpV.y >= 0) continue;
    for (const S of [track, mat]) {
      if (!S.mesh.visible) continue;
      const pos = S.mesh.geometry.attributes.position;
      const lx = tmpV.x - S.mesh.position.x + S.w / 2, lz = tmpV.z - S.mesh.position.z + S.d / 2;
      const i0 = Math.max(0, Math.floor((lx - R) / S.res)), i1 = Math.min(S.nx - 1, Math.ceil((lx + R) / S.res));
      const k0 = Math.max(0, Math.floor((lz - R) / S.res)), k1 = Math.min(S.nz - 1, Math.ceil((lz + R) / S.res));
      for (let k = k0; k <= k1; ++k) for (let j = i0; j <= i1; ++j) {
        const dx = j * S.res - lx, dz = k * S.res - lz, r2 = (dx * dx + dz * dz) / (R * R);
        if (r2 > 1) continue;
        const y = tmpV.y * (1 - r2) * (1 - r2), idx = k * S.nx + j;
        if (y < pos.getY(idx)) { pos.setY(idx, y); S.dirty = true; }
      }
    }
  }
  for (const S of [track, mat]) { S.mesh.geometry.attributes.position.needsUpdate = true; S.mesh.geometry.computeVertexNormals(); }
}
const clock = new THREE.Clock();
new GLTFLoader().parse(bytes.buffer, '', gltf => {
  model = gltf.scene; scene.add(model);
  const parts = [];
  model.traverse(o => { if (o.isSkinnedMesh) { parts.push(o); o.castShadow = true; o.receiveShadow = true; o.frustumCulled = false; o.material.vertexColors = !!o.geometry.attributes.color; } });
  body = parts; window.__parts = parts;
  // vertices that can touch the floor: dominant bone is a foot or hand
  const contactBones = new Set(['foot_l', 'foot_r', 'hand_l', 'hand_r']);
  for (const m of parts) {
    const bones = m.skeleton.bones, J = m.geometry.attributes.skinIndex, W = m.geometry.attributes.skinWeight;
    if (!J) continue;
    for (let i = 0; i < J.count; i += 2) {
      let best = 0, bw = -1;
      for (let k = 0; k < 4; ++k) if (W.getComponent(i, k) > bw) { bw = W.getComponent(i, k); best = J.getComponent(i, k); }
      if (contactBones.has(bones[best].name)) contactVerts.push([m, i]);
    }
  }
  skel = new THREE.SkeletonHelper(model); skel.visible = false; scene.add(skel);
  mixer = new THREE.AnimationMixer(model);
  const sel = $('clip');
  for (const c of gltf.animations) {
    actions[c.name] = mixer.clipAction(c);
    const o = document.createElement('option'); o.value = o.textContent = c.name; sel.appendChild(o);
  }
  sel.onchange = () => play(sel.value);
  play(gltf.animations[0].name);
  window.__ready = true;
});
function play(name) {
  if (current) current.stop();
  current = actions[name]; current.reset().play();
  // landing mat under the clip's last pelvis position, for clips that end in a landing
  const ends = !['round_off', 'back_handspring', 'whip', 'reference_poses'].includes(name);
  mat.mesh.visible = ends;
  if (ends) {
    current.time = current.getClip().duration; mixer.update(0);
    model.getObjectByName('pelvis').getWorldPosition(hips);
    mat.mesh.position.x = hips.x; mat.mesh.position.z = hips.z;
    current.time = 0; mixer.update(0);
  }
  $('scrub').max = current.getClip().duration;
}
$('play').onclick = () => { current.paused = !current.paused; $('play').textContent = current.paused ? 'Play' : 'Pause'; };
$('scrub').oninput = () => { current.paused = true; $('play').textContent = 'Play'; current.time = +$('scrub').value; mixer.update(0); };
$('bones').onchange = e => { skel.visible = e.target.checked; for (const b of body) { b.material.transparent = e.target.checked; b.material.opacity = e.target.checked ? 0.35 : 1; } };
$('wire').onchange = e => { for (const b of body) b.material.wireframe = e.target.checked; };
function resize() {
  const w = $('c').clientWidth, h = $('c').clientHeight;
  renderer.setSize(w, h, false); camera.aspect = w / h; camera.updateProjectionMatrix();
}
addEventListener('resize', resize); resize();
// exposed for automated stills: setTime(clip, t, camOffset)
window.setTime = (name, t, off) => {
  if (actions[name] !== current) play(name);
  current.paused = true; current.time = t; mixer.update(0);
  model.getObjectByName('pelvis').getWorldPosition(hips);
  // off = [dx, y, dz, targetY]; with a 5th element the y values are relative to the pelvis
  const rel = off.length > 4 ? hips.y : 0;
  controls.target.set(hips.x, off.length > 3 ? rel + off[3] : Math.max(0.9, hips.y), hips.z);
  camera.position.set(hips.x + off[0], rel + off[1], hips.z + off[2]);
  camera.fov = off.length > 5 ? off[5] : 35; camera.updateProjectionMatrix(); controls.update();
  dent();
  renderer.render(scene, camera);
};
function tick() {
  if (window.__manual) return;
  requestAnimationFrame(tick);
  const dt = clock.getDelta() * +$('speed').value;
  if (mixer) {
    mixer.update(dt);
    if (current) {
      $('scrub').value = current.time;
      $('info').textContent = `${current.getClip().name} · t = ${current.time.toFixed(2)} s`;
      if ($('follow').checked) {
        model.getObjectByName('pelvis').getWorldPosition(hips);
        const d = hips.x - controls.target.x; controls.target.x += d; camera.position.x += d;
        sun.position.x = hips.x + 3; sun.target.position.x = hips.x;
      }
    }
  }
  if (mixer) dent();
  controls.update(); renderer.render(scene, camera);
}
tick();
