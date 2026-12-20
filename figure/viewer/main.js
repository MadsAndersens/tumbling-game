import * as THREE from 'three';
import { GLTFLoader } from 'three/examples/jsm/loaders/GLTFLoader.js';
import { OrbitControls } from 'three/examples/jsm/controls/OrbitControls.js';

const $ = id => document.getElementById(id);
const bytes = Uint8Array.from(atob(document.getElementById('glb').textContent.trim()), c => c.charCodeAt(0));
const renderer = new THREE.WebGLRenderer({ canvas: $('c'), antialias: true, preserveDrawingBuffer: true });
renderer.setPixelRatio(devicePixelRatio);
renderer.shadowMap.enabled = true;
renderer.shadowMap.type = THREE.PCFSoftShadowMap;
renderer.toneMapping = THREE.ACESFilmicToneMapping;
const scene = new THREE.Scene();
scene.background = new THREE.Color(0xeeece6);
const camera = new THREE.PerspectiveCamera(35, 1, 0.05, 100);
camera.position.set(1.5, 1.4, 5.5);
const controls = new OrbitControls(camera, renderer.domElement);
controls.target.set(0, 1, 0);
scene.add(new THREE.HemisphereLight(0xffffff, 0x8a8478, 1.6));
const sun = new THREE.DirectionalLight(0xfff4e6, 2.4);
const rim = new THREE.DirectionalLight(0xdde8ff, 0.8); rim.position.set(-4, 3, -5); scene.add(rim);
sun.position.set(3, 8, 4); sun.castShadow = true;
sun.shadow.mapSize.set(2048, 2048);
Object.assign(sun.shadow.camera, { left: -4, right: 4, top: 4, bottom: -4, near: 0.5, far: 20 });
scene.add(sun); scene.add(sun.target);
// track: 2 m wide, panel lines every 1.2 m (x = direction of travel)
const track = new THREE.Mesh(new THREE.PlaneGeometry(40, 2), new THREE.MeshStandardMaterial({ color: 0x3b6fb6, roughness: 0.9 }));
track.rotation.x = -Math.PI / 2; track.receiveShadow = true; scene.add(track);
const floor = new THREE.Mesh(new THREE.PlaneGeometry(60, 30), new THREE.MeshStandardMaterial({ color: 0xd9d5cb, roughness: 1 }));
floor.rotation.x = -Math.PI / 2; floor.position.y = -0.002; floor.receiveShadow = true; scene.add(floor);
const lines = new THREE.Group();
for (let x = -20; x <= 20; x += 1.2) {
  const g = new THREE.BufferGeometry().setFromPoints([new THREE.Vector3(x, 0.001, -1), new THREE.Vector3(x, 0.001, 1)]);
  lines.add(new THREE.Line(g, new THREE.LineBasicMaterial({ color: 0x5d8bcc })));
}
scene.add(lines);

let mixer, actions = {}, current, skel, body, model;
const clock = new THREE.Clock();
new GLTFLoader().parse(bytes.buffer, '', gltf => {
  model = gltf.scene; scene.add(model);
  const parts = [];
  model.traverse(o => { if (o.isSkinnedMesh) { parts.push(o); o.castShadow = true; o.receiveShadow = true; o.frustumCulled = false; o.material.vertexColors = !!o.geometry.attributes.color; } });
  body = parts;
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
const hips = new THREE.Vector3();
// exposed for automated stills: setTime(clip, t, camOffset)
window.setTime = (name, t, off) => {
  if (actions[name] !== current) play(name);
  current.paused = true; current.time = t; mixer.update(0);
  model.getObjectByName('pelvis').getWorldPosition(hips);
  controls.target.set(hips.x, off.length > 3 ? off[3] : Math.max(0.9, hips.y), hips.z);
  camera.position.set(hips.x + off[0], off[1], hips.z + off[2]); controls.update();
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
  controls.update(); renderer.render(scene, camera);
}
tick();
