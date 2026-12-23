// Writes a few test styles for the whip, to try the game's loader (style/try_style.cpp) with.
// usage: node make_styles.mjs <output folder>
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import assert from 'node:assert/strict';
import { Body, Clip, HANDLES, ND, add, mv, ix, emptyEdit, sparse, dense, readStyle } from '../web/core.js';
const out = process.argv[2]; if (!out) { console.error('usage: node make_styles.mjs <output folder>'); process.exit(2); }
const web = new URL('../web/', import.meta.url), json = n => JSON.parse(readFileSync(new URL(n, web)));
const body = new Body(json('figure.json').skeleton), clips = json('motions.json').map(d => new Clip(body, d)), whip = clips.find(c => c.name === 'whip'), deg = Math.PI / 180;
/** set: [moment number, [[segment, component, degrees or metres for 'root'], ...]] */
const make = (height, set = []) => {
  const e = { ...emptyEdit(whip), ...(height && { height }) };
  for (const [m, list] of set) { const D = new Array(ND).fill(0); for (const [s, c, v] of list) if (s === 'root') D[c] = v; else D[ix(s, c)] = v * deg; e.keys[whip.moments[m].i] = sparse(D); }
  return e;
};
/** Moves a handle at one moment, as dragging a dot in the tool does. */
const drag = (h, m, by) => {
  const i = whip.moments[m].i, f = body.fk(whip.baseFrames[i]), at = add(f.o[HANDLES[h].seg], mv(f.R[HANDLES[h].seg], HANDLES[h].local));
  return { ...emptyEdit(whip), keys: { [i]: sparse(whip.drag(i, new Array(ND).fill(0), h, add(at, by), { mirror: true })) } };
};
console.log(whip.moments.map((m, i) => `${i} ${m.label} (frame ${m.i})`).join(', '));
const last = whip.moments.length - 1, mid = Math.round(last * .6), both = (s, c, v) => [[s + '_l', c, v], [s + '_r', c, v]];
const styles = {
  Low: make(-.03), High: make(.22),
  'Bent arms': make(0, [...whip.moments.keys()].map(m => [m, both('forearm', 0, 25)])),
  'Wide arms': make(.08, [[mid, both('upperarm', 1, 25)]]),
  'Hips lower': drag('hips', 1, [0, 0, -.05]),
  'Shoulders back': drag('chest', 2, [-.08, 0, 0]),
  'Hips forward': drag('hips', 1, [.05, 0, 0]),
  'Piked landing low': make(-.03, [[0, both('thigh', 0, 12)], [last, both('thigh', 0, 12)]]),
};
mkdirSync(out, { recursive: true });
for (const [name, e] of Object.entries(styles)) {
  const text = whip.exportStyle(e, name), back = readStyle(text);
  assert.equal(back.name, name); assert.deepEqual(back.edit.keys, e.keys); assert.equal(back.edit.height, e.height ?? 0);
  writeFileSync(`${out}/${name.toLowerCase().replaceAll(' ', '-')}.style`, text);
  // worn by the first whip after a round-off and the last one before a salto
  for (const n of ['whip_first', 'whip_last']) for (const c of clips.filter(c => c.name === n)) {
    const from = n === 'whip_last', w = c.wear(whip, e, from, !from), f = c.evaluate(w), b = c.cache.base, big = i => Math.max(...f[i].D.map(Math.abs));
    assert(big(from ? c.n - 1 : 0) < 1e-6, `${name}: ${n} must meet the other skill unchanged`);
    const mine = whip.evaluate(e), D = from ? [f[0].D, mine[0].D] : [f.at(-1).D, mine.at(-1).D]; assert(Math.max(...D[0].map((v, k) => k < 3 ? 0 : Math.abs(v - D[1][k]))) < .02, `${name}: ${n} must meet the styled whip`);
  }
}
const n = whip.phases.findIndex(p => p[2] === 'air'); console.log(`time in the air: low ${whip.airTime(-.03).toFixed(3)}, own ${whip.airTime(0).toFixed(3)}, high ${whip.airTime(.22).toFixed(3)} s`);
const top = h => { const e = { ...emptyEdit(whip), durations: { [n]: whip.airTime(h) } }; return Math.max(...whip.evaluate(e).map(f => f.com[2])); };
for (const h of [-.03, .1, .22]) assert(Math.abs(top(h) - top(0) - h) < .012, `height ${h} gives ${top(h) - top(0)}`);
console.log('all ok');
