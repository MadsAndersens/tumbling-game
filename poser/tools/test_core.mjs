// Checks core.js against the C++ engine's own output. usage: node test_core.mjs [dir with truth_*.json from build_data.py]
import { readFileSync, existsSync } from 'node:fs';
import assert from 'node:assert/strict';
import { Body, Clip, S, ND, ix, emptyEdit, sparse, compose, momentum, sub, len, add, mv, HANDLES } from '../web/core.js';
const web = new URL('../web/', import.meta.url), json = p => JSON.parse(readFileSync(p));
const body = new Body(json(new URL('figure.json', web)).skeleton);
const clips = json(new URL('motions.json', web)).map(d => new Clip(body, d)), dir = process.argv[2];
const handle = (f, h) => add(f.o[HANDLES[h].seg], mv(f.R[HANDLES[h].seg], HANDLES[h].local));
const zero = () => new Array(ND).fill(0);

for (const c of clips) {
  const base = c.cache.base;
  base.forEach((f, i) => assert(f.D.every(v => v === 0) || i > 0 && len(sub(f.p, c.p[i])) < 1e-6, `${c.name} unedited motion must be exact`));
  if (dir && c.version.startsWith('Game') && existsSync(`${dir}/truth_${c.name}.json`)) {
    const T = json(`${dir}/truth_${c.name}.json`); let e = 0, ec = 0;
    c.baseFk.forEach((f, i) => { f.o.forEach((o, s) => { const t = T.o[i].slice(3 * s, 3 * s + 3); t[0] -= T.x0; e = Math.max(e, len(sub(o, t))); });
      const t = T.com[i].slice(); t[0] -= T.x0; ec = Math.max(ec, len(sub(c.baseCom[i], t))); });
    const L = momentum(body, base), air = c.phases.find(p => p[2] === 'air'), m = Math.floor((air[0] + air[1]) / 2);
    console.log('%s: joints vs C++ %s mm, COM %s mm, Ly mid-air %s vs C++ %s', c.name, (e * 1e3).toFixed(3), (ec * 1e3).toFixed(3), L[m][1].toFixed(1), T.L[m][1].toFixed(1));
    assert(e < 1e-3 && ec < 1e-3); assert(Math.abs(L[m][1] - T.L[m][1]) < 3);
  }
  // drag the hips 8 cm forward at every moment, then look at the whole motion
  for (const m of c.moments) {
    const mirror = !['round_off', 'full_twist', 'double_full'].includes(c.name), f0 = body.fk(c.baseFrames[m.i]), to = add(handle(f0, 'hips'), [.08, 0, 0]);
    const D = c.drag(m.i, zero(), 'hips', to, { mirror }), f = body.fk(compose(c.baseFrames[m.i], D));
    for (const l of ['foot_l', 'foot_r', 'hand_l', 'hand_r']) if (c.onFloor(l, m.i)) assert(len(sub(f.o[S[l]], f0.o[S[l]])) < .008, `${c.name} ${m.label}: ${l} slid ${len(sub(f.o[S[l]], f0.o[S[l]]))}`);
    const air = c.phases[c.phaseAt(m.i)][2] === 'air';
    if (air) assert(len(sub(body.com(f), body.com(f0))) < .004, 'balance point moved in the air');
    const e = emptyEdit(c); e.keys[m.i] = sparse(D);
    const fr = c.evaluate(e); let slip = 0, jump = 0;
    fr.forEach((x, i) => { const g = body.fk(x); for (const l of ['foot_l', 'foot_r', 'hand_l', 'hand_r']) if (c.onFloor(l, i)) slip = Math.max(slip, len(sub(g.o[S[l]], c.baseFk[i].o[S[l]])));
      if (i) jump = Math.max(jump, ...x.D.map((v, k) => Math.abs(v - fr[i - 1].D[k]))); });
    console.log('  %s hips moved %s of 8 cm, floor slip %s mm, biggest step between frames %s', m.label.padEnd(12), (len(sub(handle(f, 'hips'), handle(f0, 'hips'))) * 100).toFixed(1), (slip * 1e3).toFixed(1), jump.toFixed(3));
    assert(slip < .02 && jump < .25);
  }
}
// sliders with the feet down: the feet stay, the value is exactly what was asked
const w = clips.find(c => c.name === 'whip' && c.version.startsWith('Game'));
for (const [seg, name] of [['thigh', 'hip'], ['shank', 'knee'], ['foot', 'ankle'], ['abdomen', 'back']]) {
  const i = w.moments[1].i, ids = seg === 'abdomen' ? [ix(seg, 0)] : [ix(seg + '_l', 0), ix(seg + '_r', 0)], ch = Object.fromEntries(ids.map(k => [k, .2]));
  const D = w.set(i, zero(), ch), f = body.fk(compose(w.baseFrames[i], D)), s = len(sub(f.o[S.foot_l], w.baseFk[i].o[S.foot_l]));
  console.log('slider %s +0.2 rad: value %s, foot slip %s mm, body tilt %s deg', name, D[ids[0]].toFixed(3), (s * 1e3).toFixed(1), (D[3] * 57.3).toFixed(1));
  assert(Math.abs(D[ids[0]] - .2) < 1e-9 && s < .01);
}
// longer flight = higher jump: +0.05 s
{ const e = emptyEdit(w), T = w.timing(e)[1].T; e.durations[1] = T + .05; const pk = f => Math.max(...f.map(x => x.com[2]));
  console.log('whip flight %s -> %s s, peak %s -> %s m', T.toFixed(3), (T + .05).toFixed(3), pk(w.cache.base).toFixed(3), pk(w.evaluate(e)).toFixed(3)); assert(pk(w.evaluate(e)) > pk(w.cache.base) + .03); }
{ const e = emptyEdit(w); e.keys[w.moments[2].i] = sparse(w.drag(w.moments[2].i, zero(), 'hips', add(handle(w.baseFk[w.moments[2].i], 'hips'), [.1, 0, 0])));
  const x = w.export(e); assert.equal(x.phases[0].angles.length, 33); const t0 = performance.now(); const fr = w.evaluate(e); console.log('evaluate %s ms, checks', (performance.now() - t0).toFixed(0), JSON.stringify(w.checks(e, fr))); }
// matching a neighbour's pose reproduces it exactly
{ const r = clips.find(c => c.name === 'round_off'), i = r.n - 1, p = w.baseFrames[0], q = compose(r.baseFrames[i], r.match(i, p)), a = body.fk(q), b = body.fk(p);
  const e = Math.max(...a.o.map((o, s) => len(sub(sub(o, a.o[0]), sub(b.o[s], b.o[0]))))); console.log('match: largest joint error %s mm', (e * 1e3).toFixed(3)); assert(e < 1e-4); }
console.log('all ok');
