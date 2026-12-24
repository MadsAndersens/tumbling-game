#!/usr/bin/env node
// Render a skill clip on the game figure, frame by frame, with headless Chromium.
//
//   node render_clip.mjs --clip whip.json --out DIR [options]
//
//   which frames   --times t0,t1,...  |  --times-file times.json ([t, ...])  |  --fps 25 [--from 0] [--to T]
//   looping        --loops N   play the clip N times in a row (each repeat shifted by the pelvis travel
//                              between the first and the last frame); with --times it only switches wrap-around on
//   camera         --yaw 0     degrees about the vertical axis around the athlete; 0 = exactly side-on from the
//                              -y side (travel +x runs left to right), positive = camera moved down the track (+x)
//                  --pitch 6   degrees looking down
//                  --pxm 250   pixels per metre (orthographic camera, exact scale)
//                  --size 480x480
//                  --follow    the centre follows the figure's trunk (mid of hips and shoulders, smoothed in
//                              time with --sigma 0.08 s); otherwise fixed at --cx (default: middle of the path)
//                  --cz 1.0    height of the image centre (m)  |  --floor-row R  image row of the floor instead
//                              |  --vfollow  the centre also follows the trunk in height
//   extras         --ghost other.json [--ghost-color 1f2d7a] [--ghost-shift s]   second clip as a see-through figure
//                  --matte     also write m_0000.png ...: the figure alone on a transparent background
//                  --web DIR   pose tool web folder with figure.json, figure.js, core.js, three.module.min.js, *.webp
//                  --quality 0.92   --prefix f_
// Writes DIR/f_0000.jpg ... and DIR/render.json (times, camera centre and trunk mid per frame).
import { createRequire } from 'module';
import fs from 'fs';
import path from 'path';
import { fileURLToPath } from 'url';
const require = createRequire(import.meta.url);
const { chromium } = require('playwright');

const HERE = path.dirname(fileURLToPath(import.meta.url));
const WEB_FILES = ['three.module.min.js', 'core.js', 'figure.js', 'figure.json', 'body.webp', 'body_n.webp', 'singlet.webp', 'singlet_n.webp', 'shorts.webp', 'shorts_n.webp'];
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.json': 'application/json', '.webp': 'image/webp' };

function args() {
  const a = process.argv.slice(2), o = {};
  for (let i = 0; i < a.length; i++) {
    if (!a[i].startsWith('--')) throw Error('unexpected argument ' + a[i]);
    const k = a[i].slice(2);
    if (i + 1 < a.length && !/^--[a-z]/.test(a[i + 1])) o[k] = a[++i]; else o[k] = true;
  }
  return o;
}

/** Copy the pose tool's web files next to this script once (the project folder is a slow network mount). */
function webCache(src) {
  const dst = path.join(HERE, '.webcache');
  fs.mkdirSync(dst, { recursive: true });
  for (const f of WEB_FILES) {
    const s = path.join(src, f), d = path.join(dst, f);
    if (!fs.existsSync(d) || fs.statSync(d).size !== fs.statSync(s).size || fs.statSync(d).mtimeMs < fs.statSync(s).mtimeMs) fs.copyFileSync(s, d);
  }
  return dst;
}

const o = args();
if (!o.clip || !o.out) { console.error(fs.readFileSync(fileURLToPath(import.meta.url), 'utf8').split('\n').slice(1, 22).join('\n')); process.exit(2); }
const clip = JSON.parse(fs.readFileSync(o.clip, 'utf8'));
const ghost = o.ghost ? JSON.parse(fs.readFileSync(o.ghost, 'utf8')) : null;
const [W, H] = (o.size || '480x480').split('x').map(Number);
const pxm = +(o.pxm || 250), yaw = +(o.yaw || 0), pitch = +(o.pitch ?? 6), loops = o.loops ? Math.max(1, +o.loops || 1) : 0;
const T = (clip.frames.length - 1) * clip.dt;
let times;
if (o.times) times = String(o.times).split(',').map(Number);
else if (o['times-file']) times = JSON.parse(fs.readFileSync(o['times-file'], 'utf8'));
else { const fps = +(o.fps || 25), a = +(o.from || 0), b = o.to !== undefined ? +o.to : T * (loops || 1); times = []; for (let k = 0; a + k / fps <= b + 1e-9; k++) times.push(a + k / fps); }
const cz = o['floor-row'] !== undefined ? (+o['floor-row'] - H / 2) / (pxm * Math.cos(pitch * Math.PI / 180)) : +(o.cz ?? 1);

// the pose tool's web folder draws the figure: --web, TUMBLE_POSER_WEB, <repo>/poser/web/, else poser/web/ under TUMBLE_SHARED
const repoWeb = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../poser/web') + '/';
const webDir = o.web || process.env.TUMBLE_POSER_WEB || (fs.existsSync(repoWeb) || !process.env.TUMBLE_SHARED ? repoWeb : path.join(process.env.TUMBLE_SHARED, 'poser/web/'));
if (!fs.existsSync(path.join(webDir, 'figure.json'))) { console.error('The pose tool\'s web folder is not at ' + webDir + ': pass --web DIR or set TUMBLE_POSER_WEB.'); process.exit(2); }
const web = webCache(webDir);
fs.mkdirSync(o.out, { recursive: true });
const browser = await chromium.launch({ args: ['--use-angle=swiftshader', '--enable-unsafe-swiftshader', '--ignore-gpu-blocklist'] });
try {
  const page = await browser.newPage({ viewport: { width: W, height: H }, deviceScaleFactor: 1 });
  page.on('pageerror', e => { console.error('page error:', e.message); });
  page.on('console', m => { if (m.type() === 'error') console.error('console:', m.text()); });
  // everything is served from disk under a made-up origin: no network, no local port
  await page.route('**/*', route => {
    const u = new URL(route.request().url());
    const file = u.pathname.startsWith('/web/') ? path.join(web, path.basename(u.pathname)) : path.join(HERE, 'page', path.basename(u.pathname));
    if (!fs.existsSync(file)) return route.fulfill({ status: 404, body: 'not found' });
    route.fulfill({ status: 200, contentType: MIME[path.extname(file)] || 'application/octet-stream', body: fs.readFileSync(file) });
  });
  await page.goto('http://clip.render/render.html');
  await page.waitForFunction('window.R && window.R.ready', null, { timeout: 60000 });
  await page.evaluate(async opt => { await window.R.init(opt); }, { size: [W, H], pxm, yaw, pitch, follow: !!o.follow, vfollow: !!o.vfollow, cz, sigma: +(o.sigma ?? .08), quality: +(o.quality || .92), matte: !!o.matte, ghostShift: +(o['ghost-shift'] || 0) });
  const info = await page.evaluate(([c, loop]) => window.R.setClip(c, loop), [clip, !!loops]);
  if (ghost) await page.evaluate(([c, loop, col]) => window.R.setGhost(c, loop, col), [ghost, !!loops, parseInt(o['ghost-color'] || '1f2d7a', 16)]);
  // fixed camera: centre of the pelvis path over the requested times
  let cx = o.cx !== undefined ? +o.cx : null;
  if (!o.follow && cx === null) {
    const xs = await page.evaluate(ts => ts.map(t => window.R.player.pose(t).p[0]), times);
    cx = (Math.min(...xs) + Math.max(...xs)) / 2;
  }
  const meta = { clip: path.resolve(o.clip), size: [W, H], pxm, yaw, pitch, cz, floorRow: H / 2 + cz * pxm * Math.cos(pitch * Math.PI / 180), loop: !!loops, T: info.T, travel: info.travel, frames: [] };
  const prefix = o.prefix || 'f_', t0 = Date.now();
  for (let i = 0; i < times.length; i++) {
    const r = await page.evaluate(([t, cx]) => window.R.frame(t, cx === null ? {} : { cx }), [times[i], cx]);
    const file = prefix + String(i).padStart(4, '0') + '.jpg';
    fs.writeFileSync(path.join(o.out, file), Buffer.from(r.url.split(',')[1], 'base64'));
    if (r.matte) fs.writeFileSync(path.join(o.out, 'm_' + String(i).padStart(4, '0') + '.png'), Buffer.from(r.matte.split(',')[1], 'base64'));
    meta.frames.push({ file, t: times[i], cx: r.cx, cz: r.cz, mid: r.mid, p: r.p });
  }
  fs.writeFileSync(path.join(o.out, 'render.json'), JSON.stringify(meta));
  console.log(`${times.length} frames -> ${o.out} (${((Date.now() - t0) / times.length).toFixed(0)} ms per frame)`);
} finally { await browser.close(); }
