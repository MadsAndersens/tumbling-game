import puppeteer from 'puppeteer-core';
const [,, html, outdir, ...specs] = process.argv;
const b = await puppeteer.launch({ executablePath: '/usr/bin/google-chrome', args: ['--no-sandbox', '--use-angle=swiftshader', '--enable-unsafe-swiftshader'] });
const p = await b.newPage(); await p.setViewport({ width: 900, height: 700 });
p.on('console', m => console.log('console:', m.text())); p.on('pageerror', e => console.log('err:', e.message));
await p.goto('file://' + html); await p.waitForFunction('window.__ready', { timeout: 60000 });
await p.evaluate(() => { window.__manual = true; });
for (const s of specs) {   // name:clip:t:ox,oy,oz[:bones]
  const [name, clip, t, off, bones] = s.split(':');
  await p.evaluate((c, t, o, bn) => { const cb = document.getElementById('bones'); if (cb.checked !== !!bn) cb.click(); setTime(c, t, o); }, clip, +t, off.split(',').map(Number), bones || '');
  const c = await p.$('canvas'); await c.screenshot({ path: `${outdir}/${name}.png` });
}
await b.close();
