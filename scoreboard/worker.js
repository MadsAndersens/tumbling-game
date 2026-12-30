// The scoreboard's service, a Cloudflare Worker with a D1 database. README.md here explains it.
// The game sends key presses, never a score: check.py plays them again and reports the score.
// The game talks plain text, a line per thing, so that it needs no JSON reader.

const kMostKeys = 16000;      // characters of a key log (a pass has a few hundred)
const kWaiting = 300;         // passes that may wait to be judged, everybody's
const kPerDay = 40;           // passes a player may send in a day
const kShown = 50;            // on a list in the game
const kKept = 500;            // on a level's board; the rest is deleted
const kWords = 40;            // nicknames: two of 40 words each, and a number
const kDay = 86400;

const text = (s, more = {}) => new Response(s, { headers: { "content-type": "text/plain; charset=utf-8", ...more } });
const no = (why) => text(`no ${why}\n`);      // status 200: the game shows the reason
const now = () => Math.floor(Date.now() / 1000);

async function hash(s) {
  const h = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(s));
  return [...new Uint8Array(h)].map((b) => b.toString(16).padStart(2, "0")).join("");
}
const secret = (s) => /^[0-9a-f]{32}$/.test(s);

async function body(request, most) {
  if (Number(request.headers.get("content-length") ?? 0) > most) return null;
  const s = await request.text();
  return s.length > most ? null : s;
}

// scoreboard 1 / version 0.5.0 / player <32 hex> / name 3 17 42 / the key log
function readPass(s) {
  const m = /^scoreboard 1\nversion (\d{1,3}\.\d{1,3}\.\d{1,3})\nplayer ([0-9a-f]{32})\nname (\d{1,2}) (\d{1,2}) (\d{1,2})\n(tumbling keys 1\n\d{1,3} [01] ([01]) ([012]) [0-9.]{1,22} \d{1,9}\n(?:\d [01] -?\d{1,3} \d{1,8}\n){1,600})$/.exec(s);
  if (!m || +m[3] >= kWords || +m[4] >= kWords || +m[5] < 1) return null;
  return { version: m[1], player: m[2], word1: +m[3], word2: +m[4], number: +m[5], keys: m[6], air: m[7] === "1", level: +m[8] };
}

async function send(request, env) {
  const s = await body(request, kMostKeys);
  const p = s && readPass(s);
  if (!p) return no("The scoreboard could not read this pass.");
  if (p.air) return no("The scoreboard is for the eight-skill track.");
  const db = env.DB, player = await hash(p.player);
  const n = await db.prepare("SELECT (SELECT COUNT(*) FROM passes WHERE state = 0) AS waiting, (SELECT COUNT(*) FROM passes WHERE player = ?1 AND sent > ?2) AS mine, " +
                             "(SELECT COUNT(*) FROM passes WHERE player = ?1 AND keys = ?3) AS again").bind(player, now() - kDay, p.keys).first();
  if (n.again) return no("You have sent this pass already.");
  if (n.mine >= kPerDay) return no("That is enough for today. Try again tomorrow.");
  if (n.waiting >= kWaiting) return no("Too many passes are waiting right now. Try again later.");
  await db.prepare("INSERT INTO passes (player, word1, word2, number, version, level, keys, sent) VALUES (?, ?, ?, ?, ?, ?, ?, ?)")
    .bind(player, p.word1, p.word2, p.number, p.version, p.level, p.keys, now()).run();
  return text("ok\n");
}

// id total d e word1 word2 number version sent skills
async function best(url, env) {
  const level = Number(url.searchParams.get("level"));
  if (![0, 1, 2].includes(level)) return no("No such level.");
  const { results } = await env.DB.prepare("SELECT * FROM passes WHERE state = 1 AND level = ? ORDER BY total DESC, id LIMIT ?").bind(level, kShown).all();
  return text("ok\n" + results.map((r) => `${r.id} ${r.total} ${r.d} ${r.e} ${r.word1} ${r.word2} ${r.number} ${r.version} ${r.sent} ${r.skills}\n`).join(""), { "cache-control": "public, max-age=60" });
}

async function keys(url, env) {
  const r = await env.DB.prepare("SELECT keys FROM passes WHERE state = 1 AND id = ?").bind(Number(url.searchParams.get("id")) || 0).first();
  return r ? text("ok\n" + r.keys, { "cache-control": "public, max-age=3600" }) : no("This pass is not on the board any more.");
}

// What became of the player's own passes: id state level total place why
async function mine(request, env) {
  const s = (await body(request, 100))?.trim() ?? "";
  if (!secret(s)) return no("Not a player.");
  const { results } = await env.DB.prepare(
    "SELECT id, state, level, total, why, (SELECT COUNT(*) FROM passes b WHERE b.state = 1 AND b.level = a.level AND (b.total > a.total OR (b.total = a.total AND b.id <= a.id))) AS place " +
    "FROM passes a WHERE player = ? ORDER BY id DESC LIMIT 20").bind(await hash(s)).all();
  return text("ok\n" + results.map((r) => `${r.id} ${r.state} ${r.level} ${r.total} ${r.state === 1 ? r.place : 0} ${r.why}\n`).join(""));
}

async function forget(request, env) {
  const s = (await body(request, 100))?.trim() ?? "";
  if (!secret(s)) return no("Not a player.");
  await env.DB.prepare("DELETE FROM passes WHERE player = ?").bind(await hash(s)).run();
  return text("ok\n");
}

// ---------------------------------------------------------------- for check.py, with the key
async function allowed(request, env) {
  const got = request.headers.get("authorization") ?? "";
  return Boolean(env.CHECK_KEY) && env.CHECK_KEY.length >= 32 && (await hash(got)) === (await hash(`Bearer ${env.CHECK_KEY}`));
}

// The passes to judge, and those on the board to compare them with (a copy of somebody else's is refused).
async function waiting(env) {
  const w = (await env.DB.prepare("SELECT id, player, version, level, keys FROM passes WHERE state = 0 ORDER BY id LIMIT 40").all()).results;
  const board = w.length ? (await env.DB.prepare("SELECT id, player, level, keys FROM passes WHERE state = 1").all()).results : [];
  return Response.json({ waiting: w, board });
}

async function judged(request, env) {
  const db = env.DB, whole = (v) => Number.isInteger(v) && v >= 0 && v < 100000;
  const list = await request.json();
  for (const r of list) {
    const p = await db.prepare("SELECT player, level FROM passes WHERE id = ? AND state = 0").bind(r.id).first();
    if (!p) continue;                                       // deleted by the player in the meantime
    const refuse = (why) => db.prepare("UPDATE passes SET state = 2, why = ? WHERE id = ?").bind(String(why).slice(0, 100), r.id).run();
    if (!r.ok) { await refuse(r.why); continue; }
    if (![r.total, r.d, r.e].every(whole)) { await refuse("It could not be judged."); continue; }
    // a player has one place on each level's board: the best pass
    const had = await db.prepare("SELECT MAX(total) AS t FROM passes WHERE state = 1 AND player = ? AND level = ?").bind(p.player, p.level).first();
    if (had.t !== null && had.t >= r.total) { await refuse("You have a better pass on the board."); continue; }
    await db.batch([
      db.prepare("DELETE FROM passes WHERE state = 1 AND player = ? AND level = ?").bind(p.player, p.level),
      db.prepare("UPDATE passes SET state = 1, total = ?, d = ?, e = ?, skills = ? WHERE id = ?")
        .bind(r.total, r.d, r.e, String(r.skills).replace(/[^\x20-\x7e]/g, "").slice(0, 200), r.id),
      db.prepare("DELETE FROM passes WHERE state = 1 AND level = ?1 AND id NOT IN (SELECT id FROM passes WHERE state = 1 AND level = ?1 ORDER BY total DESC, id LIMIT ?2)").bind(p.level, kKept),
    ]);
  }
  await db.prepare("DELETE FROM passes WHERE state = 2 AND sent < ?").bind(now() - 7 * kDay).run();
  return text("ok\n");
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url), what = `${request.method} ${url.pathname}`;
    try {
      if (what === "GET /waiting" || what === "POST /judged") {
        if (!(await allowed(request, env))) return new Response("no\n", { status: 403 });
        return what === "GET /waiting" ? await waiting(env) : await judged(request, env);
      }
      // the address is only counted for a minute by Cloudflare's limiter; it is not written down
      if (env.LIMIT && !(await env.LIMIT.limit({ key: request.headers.get("cf-connecting-ip") ?? "" })).success) return no("Too many requests. Wait a minute.");
      switch (what) {
        case "POST /send": return await send(request, env);
        case "GET /best": return await best(url, env);
        case "GET /keys": return await keys(url, env);
        case "POST /mine": return await mine(request, env);
        case "POST /forget": return await forget(request, env);
        case "GET /": return text("Open Power Tumbler scoreboard. Look at it in the game.\n");
      }
      return new Response("no Not found.\n", { status: 404 });
    } catch (e) {
      console.error(e);
      return no("The scoreboard has a problem. Try again later.");
    }
  },
};
