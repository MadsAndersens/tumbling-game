// Turn a saved edit into the curves the engine follows.
// usage: node export_edit.mjs saved.json out.json [clip.json]   (clip.json: the edited motion in the shared clip format)
//    (saved.json = one document of the page's `skills` collection, or its copied text)
import { readFileSync, writeFileSync } from 'node:fs';
import { Body, Clip } from '../web/core.js';
const [src, dst, clipOut] = process.argv.slice(2), read = p => JSON.parse(readFileSync(p)), web = new URL('../web/', import.meta.url);
if (!dst) { console.error('usage: node export_edit.mjs saved.json out.json'); process.exit(2); }
const doc = read(src), edit = doc.edit ?? doc, data = read(new URL('motions.json', web)).find(c => c.id === edit.base);
if (!data) throw Error(`this edit was made on motion ${edit.base} of ${edit.clip}, which is not in motions.json: use the file of that version (git log poser/web/motions.json)`);
const clip = new Clip(new Body(read(new URL('figure.json', web)).skeleton), data), out = clip.export(edit);
if (doc.note) out.playerNote = doc.note;
writeFileSync(dst, JSON.stringify(out));
if (clipOut) writeFileSync(clipOut, JSON.stringify(clip.exportClip(edit)));
const k = clip.checks(edit, clip.evaluate(edit));
console.log(`${data.title}: ${out.phases.map(p => `${p.kind} ${p.duration}s (was ${p.originalDuration})`).join(', ')}; rotation needed ${k.air.map(a => (a.spin * 100).toFixed(0) + '%').join(', ')} vs original`);
