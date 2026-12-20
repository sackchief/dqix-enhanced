// DQIX Enhanced relay: lets friends play together when neither can open a
// port (apartment and mobile internet, locked routers). Both games connect
// OUT to this (a WebSocket), which every network allows; a short code ties
// them together, and this passes the bytes between them. Nothing about the
// sessions is stored (only the daily player count's totals, and the play sessions players
// chose to send for research: count and research, below).
//
//   wss://<this>/room/<CODE>?role=host&app=dqix-enhanced&proto=2&ver=v34.2   the host (one per code)
//   wss://<this>/room/<CODE>?role=join&app=dqix-enhanced&proto=2&ver=v34.2   a friend (up to 254 per code)
//
// Every message is binary: [type, id, data...]
//   0 open    to the host: friend <id> arrived
//   1 data    the bytes of one connection (host <-> friend <id>; a friend sends id 0)
//   2 close   connection <id> ended (either way)
//   3 ok      to whoever just connected: accepted (a friend learns its id);
//             its data: [1] = this relay takes type 6 (v34)
//   4 error   then the relay closes: the text says why
//   5 keep    keeps the connection open (ignored)
//   7 unlist  host only: an open room isn't listed any more (the session started)
//   6 multi   host only: several friends' bytes in one message:
//             [id, length low, length high, bytes]... (Cloudflare counts each
//             message the relay gets, so one for all friends lasts longer)
// The game turns each friend into an ordinary TCP connection on the host's
// own PC (runtime/relay.c), so the session itself doesn't know the difference.

const CODE = /^\/room\/([A-HJ-NP-Z2-9]{8})$/;
// /near/<code>: the host's address on its home network, only to a friend whose internet address is the host's
// (the same house or the same PC): they connect directly, with the least delay. Anyone else gets "-".
const NEAR = /^\/near\/([A-HJ-NP-Z2-9]{8})$/;
const LAN = /^(10\.\d{1,3}\.\d{1,3}\.\d{1,3}|192\.168\.\d{1,3}\.\d{1,3}|172\.(1[6-9]|2\d|3[01])\.\d{1,3}\.\d{1,3}):\d{1,5}$/;

// Who may use this relay: DQIX Enhanced from protocol 2 (v34.2) on. The game
// says so in the address (&app=dqix-enhanced&proto=N, runtime/relay.c). Older
// versions and other projects get a message instead of a session. Raise
// MIN_PROTO (with RELAY_PROTO in runtime/relay.c) when old builds must stop.
const APP = "dqix-enhanced", MIN_PROTO = 2;
const WHO = "This online service is for DQIX Enhanced only, and this version is too old for it. " +
            "DQIX Enhanced players: update (Help > Check for updates, or RecompLauncher) and try again. " +
            "Get DQIX Enhanced at github.com/sackchief/dqix-enhanced";
const MAX_HOURS = 12;                               // a session longer than this is closed (a forgotten one costs all day)

// ...and only the current versions: the game sends its version (&ver=v34.2),
// and this takes the one on the stable branch, the one on main (the nightly)
// and, for 48 hours after a new stable, the stable before it (so nobody is cut
// off the evening it comes out). It reads them from GitHub every 5 minutes;
// if GitHub can't be reached it keeps the last ones it saw, and if it has
// never seen any, the version isn't checked at all (online play never stops
// because of GitHub).
const REPO = "https://raw.githubusercontent.com/sackchief/dqix-enhanced";
const GRACE_MS = 48 * 3600 * 1000, REFRESH_MS = 5 * 60 * 1000;
const OLD = "This version of DQIX Enhanced is out of date for playing online. " +
            "Update (Help > Check for updates, or RecompLauncher) and try again: everyone in a session needs the newest version.";
let known = null, knownAt = 0;                     // { allowed: [...] } (this copy of the relay's memory)

async function versionOn(branch) {
  try {
    const r = await fetch(`${REPO}/${branch}/runtime/version.h`, { cf: { cacheTtl: 300 } });
    if (!r.ok) return null;
    const m = (await r.text()).match(/#define\s+DQIX_VERSION\s+"([^"]+)"/);
    return m ? m[1] : null;
  } catch (e) { return null; }
}
async function allowedVersions(env) {
  if (known && Date.now() - knownAt < REFRESH_MS) return known;
  const [stable, nightly] = await Promise.all([versionOn("stable"), versionOn("main")]);
  try {                                            // remembered across restarts (and the 48 hours) in one small object
    const r = await env.ROOMS.get(env.ROOMS.idFromName("~versions"))
      .fetch("https://relay/~versions", { method: "POST", body: JSON.stringify({ stable, nightly }) });
    if (r.ok) { known = await r.json(); knownAt = Date.now(); }
  } catch (e) { /* keep the last ones */ }
  return known;                                    // (null: never seen any: not checked)
}

export default {
  async fetch(req, env) {
    const url = new URL(req.url);
    if (url.pathname === "/") return new Response("DQIX Enhanced relay\n");
    if (url.pathname === "/count") return count(req, url, env);
    if (url.pathname === "/stats") return stats(env);
    if (url.pathname === "/badge") return badge(env);
    if (url.pathname === "/rooms") return rooms(req, url, env);
    if (url.pathname === "/research") return research(req, url, env);
    if (url.pathname.startsWith("/research/")) return researchAdmin(url, env);
    const near = url.pathname.match(NEAR);
    if (near) {                                     // a friend in the same place as the host: its home address (Room.near)
      if (req.headers.get("Upgrade") !== "websocket") return new Response("WebSocket only\n", { status: 426 });
      let text = "";
      try {
        const r = await env.ROOMS.get(env.ROOMS.idFromName(near[1])).fetch("https://relay/~near", { headers: { "x-ip": req.headers.get("CF-Connecting-IP") || "" } });
        if (r.ok) text = await r.text();
      } catch (e) { /* the relay answers nothing: the friend uses the relay */ }
      const [client, server] = Object.values(new WebSocketPair());
      server.accept(); server.send(text || "-"); server.close(1000, "near");
      return new Response(null, { status: 101, webSocket: client });
    }
    const m = url.pathname.match(CODE);
    if (!m) return new Response("not found\n", { status: 404 });
    if (req.headers.get("Upgrade") !== "websocket") return new Response("WebSocket only\n", { status: 426 });
    const role = url.searchParams.get("role");
    if (role !== "host" && role !== "join") return new Response("role=host or role=join\n", { status: 400 });
    if (url.searchParams.get("app") !== APP || !(parseInt(url.searchParams.get("proto") || "0", 10) >= MIN_PROTO))
      return refuseHere(WHO, 4002, "not this app");   // (answered here: no room, no Durable Object request)
    const v = await allowedVersions(env);
    if (v && v.allowed && v.allowed.length && !v.allowed.includes(url.searchParams.get("ver") || ""))
      return refuseHere(OLD, 4003, "old version");
    try {
      return await env.ROOMS.get(env.ROOMS.idFromName(m[1])).fetch(req);
    } catch (e) {                                   // the relay's daily allowance is used up (or Cloudflare is down)
      return refuseHere("The relay can't take this session right now. Meanwhile, join with the host's address, " +
                        "or all use a free virtual LAN (Tailscale, ZeroTier or Radmin VPN) and the host's address there.", 4001, "full");
    }
  },
};

// ---------------------------------------------------------------- the player count
// Each time a game starts it visits /count (a WebSocket, as the sessions: runtime/relay.c,
// relay_count) with its version, its system (windows, linux, steamdeck, mac), the
// game's region (usa, eur), whether research mode is on (v36.5-nightly5 on), and the number this gave it last time. The count is the
// games seen in the last 24 hours: a number not seen for 24 hours is deleted, and a
// number is replaced by a new one once it is a day old (so none follows anyone for
// long). Each day (Eastern time) also keeps totals: games, versions, systems, regions.
// It answers "<day> <number>". Nothing else is received or kept: no names, no saves,
// no addresses.
async function count(req, url, env) {
  if (req.headers.get("Upgrade") !== "websocket") return new Response("WebSocket only\n", { status: 426 });
  if (url.searchParams.get("app") !== APP) return refuseHere(WHO, 4002, "not this app");
  const q = (k) => url.searchParams.get(k) || "";
  let answer = "";
  try {
    const r = await env.STATS.get(env.STATS.idFromName("stats")).fetch("https://relay/count", {
      method: "POST", body: JSON.stringify({ ver: q("ver"), sys: q("sys"), region: q("region"), day: q("day"), id: q("id"), research: q("research") === "1" }) });
    if (r.ok) answer = await r.text();
  } catch (e) { /* the allowance is used up: not counted today */ }
  const [client, server] = Object.values(new WebSocketPair());
  server.accept();
  if (answer) server.send(answer);
  server.close(1000, "counted");
  return new Response(null, { status: 101, webSocket: client });
}

// ---------------------------------------------------------------- research mode
// With the player's consent (Help > Research mode), the game sends each play session here when it closes:
// a zip with the button presses and the save it started from (every name in it replaced), the settings
// that matter for a replay and which of the game's functions ran (runtime/research.c). It's kept so the
// session can be replayed exactly while the game's code is studied. Nothing about the player or the PC is
// in it; the address it came from is only used, scrambled with the day, to limit how many one PC sends.
//
//   wss://<this>/research?app=dqix-enhanced&ver=v36.5&size=N   the zip, in binary messages; answers "kept <id>"
//   https://<this>/research/list?key=K           the sessions kept: id, time, version, bytes (one per line)
//   https://<this>/research/get?id=N&key=K       one session's zip
//   https://<this>/research/del?id=N&key=K       forget one
// K is the RESEARCH_KEY secret (deploy-relay.bat makes it, and keeps it in tools/relay/research-key.txt).
const RESEARCH_MAX = 4 * 1024 * 1024;              // one session at most
const RESEARCH_BUDGET = 4.5 * 1024 * 1024 * 1024;  // all of them (the free plan stores 5 GB)
const RESEARCH_PER_DAY = 30;                        // from one PC
const RESEARCH_VERSIONS = 6;                        // sessions of older versions can't be replayed by then: deleted

async function scrambled(text) {
  const d = await crypto.subtle.digest("SHA-256", new TextEncoder().encode(text));
  return [...new Uint8Array(d)].slice(0, 8).map((x) => x.toString(16).padStart(2, "0")).join("");
}

async function research(req, url, env) {
  if (req.headers.get("Upgrade") !== "websocket") return new Response("WebSocket only\n", { status: 426 });
  if (url.searchParams.get("app") !== APP) return refuseHere(WHO, 4002, "not this app");
  const size = parseInt(url.searchParams.get("size") || "0", 10);
  const ver = url.searchParams.get("ver") || "";
  if (!(size > 0 && size <= RESEARCH_MAX) || !/^v[0-9][0-9a-z.\-]{0,30}$/.test(ver))
    return refuseHere("not kept: a research session is at most 4 MB", 4004, "bad size");
  const day = new Date().toISOString().slice(0, 10);
  const who = await scrambled((req.headers.get("CF-Connecting-IP") || "") + day + (env.RESEARCH_KEY || ""));
  const [client, server] = Object.values(new WebSocketPair());
  server.accept();
  const parts = []; let got = 0, done = false;
  server.addEventListener("message", async (ev) => {
    if (done || typeof ev.data === "string") return;
    const b = new Uint8Array(ev.data);
    parts.push(b); got += b.length;
    if (got > size) { done = true; server.send("not kept: more than it said"); server.close(1000, "no"); return; }
    if (got < size) return;
    done = true;
    const all = new Uint8Array(size); let o = 0;
    for (const p of parts) { all.set(p, o); o += p.length; }
    let answer = "not kept: the relay can't take it right now";
    try {
      const r = await env.RESEARCH.get(env.RESEARCH.idFromName("research")).fetch(
        `https://relay/put?ver=${encodeURIComponent(ver)}&who=${who}&day=${day}`, { method: "POST", body: all });
      answer = await r.text();
    } catch (e) { /* the allowance is used up */ }
    server.send(answer);
    server.close(1000, "done");
  });
  return new Response(null, { status: 101, webSocket: client });
}

async function researchAdmin(url, env) {
  const key = url.searchParams.get("key") || "";
  if (!env.RESEARCH_KEY || env.RESEARCH_KEY.length < 16 || key !== env.RESEARCH_KEY) return new Response("no\n", { status: 403 });
  const what = url.pathname.slice("/research/".length);
  if (!["list", "get", "del"].includes(what)) return new Response("?\n", { status: 404 });
  return env.RESEARCH.get(env.RESEARCH.idFromName("research")).fetch(`https://relay/${what}?id=${encodeURIComponent(url.searchParams.get("id") || "")}`);
}

export class Research {
  constructor(ctx, env) {
    this.sql = ctx.storage.sql;
    this.sql.exec("CREATE TABLE IF NOT EXISTS sessions (id INTEGER PRIMARY KEY AUTOINCREMENT, t INTEGER, ver TEXT, size INTEGER)");
    this.sql.exec("CREATE TABLE IF NOT EXISTS parts (id INTEGER, i INTEGER, data BLOB, PRIMARY KEY (id, i))");   // (a row holds 2 MB at most)
    this.sql.exec("CREATE TABLE IF NOT EXISTS sent (who TEXT, day TEXT, n INTEGER, PRIMARY KEY (who, day))");
    // each session's SHA-256: a session sent again (the game didn't hear "kept" before it closed, so it sent it
    // again next time) is the same bytes, and is answered with the id it already has
    try { this.sql.exec("ALTER TABLE sessions ADD COLUMN hash TEXT"); } catch (e) { /* (there already) */ }
    this.sql.exec("CREATE INDEX IF NOT EXISTS sessions_hash ON sessions (hash)");
  }
  forget(id) { this.sql.exec("DELETE FROM parts WHERE id = ?", id); this.sql.exec("DELETE FROM sessions WHERE id = ?", id); }
  async fetch(req) {
    const u = new URL(req.url), q = (k) => u.searchParams.get(k) || "";
    if (u.pathname === "/put") {
      const day = q("day"), who = q("who"), ver = q("ver");
      this.sql.exec("DELETE FROM sent WHERE day < ?", day);
      const n = (this.sql.exec("SELECT n FROM sent WHERE who = ? AND day = ?", who, day).toArray()[0] || { n: 0 }).n;
      if (n >= RESEARCH_PER_DAY) return new Response("not kept: enough sessions from this PC today, thank you!");
      const data = new Uint8Array(await req.arrayBuffer());
      const hash = [...new Uint8Array(await crypto.subtle.digest("SHA-256", data))].map((b) => b.toString(16).padStart(2, "0")).join("");
      const same = this.sql.exec("SELECT id FROM sessions WHERE hash = ?", hash).toArray()[0];
      if (same) return new Response(`kept ${same.id}`);
      // sessions of versions too old to replay go first, then the oldest, until this one fits
      const vers = this.sql.exec("SELECT ver, MAX(t) AS t FROM sessions GROUP BY ver ORDER BY t DESC").toArray().map((r) => r.ver);
      for (const old of vers.slice(RESEARCH_VERSIONS))
        for (const r of this.sql.exec("SELECT id FROM sessions WHERE ver = ?", old).toArray()) this.forget(r.id);
      let total = (this.sql.exec("SELECT COALESCE(SUM(size), 0) AS s FROM sessions").toArray()[0]).s;
      while (total + data.length > RESEARCH_BUDGET) {
        const r = this.sql.exec("SELECT id, size FROM sessions ORDER BY id LIMIT 1").toArray()[0];
        if (!r) break;
        this.forget(r.id); total -= r.size;
      }
      this.sql.exec("INSERT INTO sessions (t, ver, size, hash) VALUES (?, ?, ?, ?)", Date.now(), ver, data.length, hash);
      const id = this.sql.exec("SELECT last_insert_rowid() AS id").toArray()[0].id;
      for (let i = 0, o = 0; o < data.length; i++, o += 1048576)
        this.sql.exec("INSERT INTO parts (id, i, data) VALUES (?, ?, ?)", id, i, data.slice(o, o + 1048576));
      this.sql.exec("INSERT INTO sent (who, day, n) VALUES (?, ?, 1) ON CONFLICT (who, day) DO UPDATE SET n = n + 1", who, day);
      return new Response(`kept ${id}`);
    }
    if (u.pathname === "/summary") {              // for /stats: counts only (nothing that could tell players apart)
      const day = new Date().toISOString().slice(0, 10), since = Date.now() - DAY_MS;
      const one = (sql, ...a) => this.sql.exec(sql, ...a).toArray()[0];
      return Response.json({
        last24: one("SELECT COUNT(*) AS n FROM sessions WHERE t >= ?", since).n,
        kept: one("SELECT COUNT(*) AS n, COALESCE(SUM(size), 0) AS s FROM sessions"),
        pcs: one("SELECT COUNT(*) AS n FROM sent WHERE day = ?", day).n,
        vers: this.sql.exec("SELECT ver, COUNT(*) AS n FROM sessions GROUP BY ver ORDER BY MAX(t) DESC").toArray(),
        budget: RESEARCH_BUDGET });
    }
    if (u.pathname === "/list") {
      const rows = this.sql.exec("SELECT id, t, ver, size FROM sessions ORDER BY id").toArray();
      return new Response(rows.map((r) => `${r.id}\t${new Date(r.t).toISOString()}\t${r.ver}\t${r.size}`).join("\n") + "\n");
    }
    const id = parseInt(q("id"), 10);
    if (u.pathname === "/get") {
      const parts = this.sql.exec("SELECT data FROM parts WHERE id = ? ORDER BY i", id).toArray();
      if (!parts.length) return new Response("no such session\n", { status: 404 });
      return new Response(new Blob(parts.map((p) => new Uint8Array(p.data))), { headers: { "Content-Type": "application/zip" } });
    }
    if (u.pathname === "/del") { this.forget(id); return new Response("ok\n"); }
    return new Response("?\n", { status: 404 });
  }
}

// /stats: the totals, for anyone (there is nothing else to show)
async function stats(env) {
  let d;
  try { d = await (await env.STATS.get(env.STATS.idFromName("stats")).fetch("https://relay/stats")).json(); }
  catch (e) { return new Response("The stats can't be read right now.\n", { status: 503 }); }
  const esc = (t) => String(t).replace(/[&<>"]/g, (c) => ({ "&": "&amp;", "<": "&lt;", ">": "&gt;", '"': "&quot;" })[c]);
  const part = (kind) => {
    const rows = d.today.filter((r) => r.kind === kind).sort((a, b) => b.n - a.n);
    return rows.length ? rows.map((r) => `<tr><td>${esc(r.key)}</td><td>${r.n}</td></tr>`).join("") : "<tr><td colspan=2>none yet</td></tr>";
  };
  const days = d.days.map((r) => `<tr><td>${esc(r.day)}</td><td>${r.n}</td><td>${r.research ?? 0}</td></tr>`).join("") || "<tr><td colspan=3>none yet</td></tr>";
  let rs = null;                                    // the research sessions (counts only)
  try { rs = await (await env.RESEARCH.get(env.RESEARCH.idFromName("research")).fetch("https://relay/summary")).json(); } catch (e) {}
  const mb = (b) => b >= 1073741824 ? (b / 1073741824).toFixed(1) + " GB" : (b / 1048576).toFixed(b < 10485760 ? 1 : 0) + " MB";
  const research = `<h2>Research mode</h2>
<p>Players with research mode on, last 24 hours</p><div class=big>${d.research24 ?? 0}</div>
<table><tr><td>With research mode on today</td><td>${d.researchToday ?? 0}</td></tr>` + (rs ? `
<tr><td>Sessions received, last 24 hours</td><td>${rs.last24}</td></tr>
<tr><td>PCs that sent a session today (UTC)</td><td>${rs.pcs}</td></tr>
<tr><td>Sessions kept</td><td>${rs.kept.n}</td></tr>
<tr><td>Storage used</td><td>${mb(rs.kept.s)} of ${mb(rs.budget)}</td></tr></table>
<h2>Sessions kept, by version</h2><table>${rs.vers.map((r) => `<tr><td>${esc(r.ver)}</td><td>${r.n}</td></tr>`).join("") || "<tr><td colspan=2>none yet</td></tr>"}</table>`
    : `</table><p class=note>The research sessions can't be read right now.</p>`);
  const html = `<!doctype html><meta charset=utf-8><meta name=viewport content="width=device-width,initial-scale=1">
<title>DQIX Enhanced players</title>
<style>body{font:16px system-ui,sans-serif;max-width:640px;margin:24px auto;padding:0 16px;background:#14161c;color:#e8e6e1}
h1{font-size:22px}h2{font-size:17px;margin-top:28px}.big{font-size:44px;font-weight:700;color:#f2c14e}
table{border-collapse:collapse;width:100%}td{padding:5px 8px;border-bottom:1px solid #2c3040}td:last-child{text-align:right}
p.note{color:#9a9da8;font-size:14px}</style>
<h1>DQIX Enhanced: players</h1>
<p>Playing in the last 24 hours</p><div class=big>${d.last24 ?? d.total}</div>
<p>Today (${esc(d.day)}, Eastern time): ${d.total}</p>
<h2>Today, by version</h2><table>${part("ver")}</table>
<h2>Today, by system</h2><table>${part("sys")}</table>
<h2>Today, by the game's region</h2><table>${part("region")}</table>
${research}
<h2>Each day</h2><table><tr><td></td><td>players</td><td>research mode</td></tr>${days}</table>
<p class=note>A game is counted when it starts, and stays in the last 24 hours' count for a day
(Help &gt; Count me in the daily player count turns it off). Only these totals are kept: no names,
no saves, no addresses. Research mode is counted from v36.5-nightly5 on; a session is sent when a game
with research mode on closes after 3 minutes or more of play.</p>`;
  return new Response(html, { headers: { "content-type": "text/html; charset=utf-8", "cache-control": "max-age=60" } });
}

// /badge: the players of the last 24 hours, for the README's badge (shields.io's "endpoint" badge reads this)
async function badge(env) {
  let n = null;
  try { const d = await (await env.STATS.get(env.STATS.idFromName("stats")).fetch("https://relay/stats")).json(); n = d.last24 ?? d.total; } catch (e) {}
  return Response.json({ schemaVersion: 1, label: "daily players", message: n === null ? "..." : String(n), color: "e8a33d", cacheSeconds: 300 },
                       { headers: { "cache-control": "max-age=300" } });
}

export class Stats {
  constructor(ctx, env) {
    this.ctx = ctx; this.sql = ctx.storage.sql;
    this.sql.exec("CREATE TABLE IF NOT EXISTS meta (k TEXT PRIMARY KEY, v TEXT)");
    // the numbers seen in the last 24 hours: when last seen, when the number was made, the day it was counted in
    this.sql.exec("CREATE TABLE IF NOT EXISTS recent (id TEXT PRIMARY KEY, t INTEGER, made INTEGER, day TEXT)");
    this.sql.exec("CREATE TABLE IF NOT EXISTS daily (day TEXT, kind TEXT, key TEXT, n INTEGER, PRIMARY KEY (day, kind, key))");
    // research mode (v36.5-nightly5): on at the last visit, and the day it was last counted as on
    const cols = this.sql.exec("PRAGMA table_info(recent)").toArray().map((c) => c.name);
    if (!cols.includes("research")) this.sql.exec("ALTER TABLE recent ADD COLUMN research INTEGER DEFAULT 0");
    if (!cols.includes("rday")) this.sql.exec("ALTER TABLE recent ADD COLUMN rday TEXT DEFAULT ''");
    // (until v36.4 the count was the day's: its numbers, today's if the day hasn't changed, carry on into the last 24 hours')
    if (this.sql.exec("SELECT name FROM sqlite_master WHERE type = 'table' AND name = 'seen'").toArray().length) {
      const cur = this.sql.exec("SELECT v FROM meta WHERE k = 'day'").toArray()[0];
      if (cur && cur.v === this.today()) {
        const now = Date.now();
        this.sql.exec("INSERT OR IGNORE INTO recent (id, t, made, day) SELECT id, ?, ?, ? FROM seen", now, now, cur.v);
      }
      this.sql.exec("DROP TABLE seen");
    }
  }
  today() {                                         // the day, Eastern time (daylight saving included)
    return new Intl.DateTimeFormat("en-CA", { timeZone: "America/New_York", year: "numeric", month: "2-digit", day: "2-digit" }).format(new Date(Date.now()));
  }
  roll(now) {                                       // numbers not seen for 24 hours are deleted; each day's totals stay (400 days)
    this.sql.exec("DELETE FROM recent WHERE t < ?", now - DAY_MS);
    const day = this.today();
    const cur = this.sql.exec("SELECT v FROM meta WHERE k = 'day'").toArray()[0];
    if (!cur || cur.v !== day) {
      this.sql.exec("INSERT OR REPLACE INTO meta (k, v) VALUES ('day', ?)", day);
      this.sql.exec("DELETE FROM daily WHERE day < ?", new Date(Date.now() - 400 * DAY_MS).toISOString().slice(0, 10));
    }
    return day;
  }
  add(day, kind, key) {
    this.sql.exec("INSERT INTO daily (day, kind, key, n) VALUES (?, ?, ?, 1) ON CONFLICT (day, kind, key) DO UPDATE SET n = n + 1", day, kind, key);
  }
  newId() { return [...crypto.getRandomValues(new Uint8Array(16))].map((x) => x.toString(16).padStart(2, "0")).join(""); }
  async fetch(req) {
    const now = Date.now();
    const day = this.roll(now);
    if (new URL(req.url).pathname === "/stats") {
      const total = (this.sql.exec("SELECT n FROM daily WHERE day = ? AND kind = 'all'", day).toArray()[0] || { n: 0 }).n;
      // (everyone counted today played in the last 24 hours: never fewer than today's total)
      const last24 = Math.max(total, this.sql.exec("SELECT COUNT(*) AS n FROM recent").toArray()[0].n);
      const today = this.sql.exec("SELECT kind, key, n FROM daily WHERE day = ? AND kind != 'all'", day).toArray();
      const days = this.sql.exec("SELECT a.day, a.n, COALESCE(r.n, 0) AS research FROM daily a LEFT JOIN daily r ON r.day = a.day AND r.kind = 'research' " +
                                 "WHERE a.kind = 'all' ORDER BY a.day DESC LIMIT 60").toArray();
      const research24 = this.sql.exec("SELECT COUNT(*) AS n FROM recent WHERE research = 1").toArray()[0].n;
      const researchToday = (this.sql.exec("SELECT n FROM daily WHERE day = ? AND kind = 'research'", day).toArray()[0] || { n: 0 }).n;
      return Response.json({ day, last24, total, today: today.filter((r) => r.kind !== "research"), days, research24, researchToday });
    }
    let b = {};
    try { b = await req.json(); } catch (e) {}
    const pick = (v, ok) => (typeof v === "string" && ok(v) ? v : "other");
    const ver = pick(b.ver, (v) => /^v[0-9][0-9a-z.\-]{0,24}$/.test(v));
    const sys = pick(b.sys, (v) => ["windows", "linux", "steamdeck", "mac"].includes(v));
    const region = pick(b.region, (v) => ["usa", "eur"].includes(v));
    const given = typeof b.id === "string" && /^[0-9a-f]{32}$/.test(b.id) ? b.id : "";
    const row = given ? this.sql.exec("SELECT id, made, day FROM recent WHERE id = ?", given).toArray()[0] : undefined;
    let id, counted;
    if (row) {                                      // seen in the last 24 hours: still counted once
      id = row.id; counted = row.day;
      if (now - row.made >= DAY_MS) {               // a day-old number: a new one in its place (the count doesn't change)
        this.sql.exec("DELETE FROM recent WHERE id = ?", id);
        id = this.newId();
        this.sql.exec("INSERT INTO recent (id, t, made, day) VALUES (?, ?, ?, ?)", id, now, now, counted);
      } else this.sql.exec("UPDATE recent SET t = ? WHERE id = ?", now, id);
    } else {                                        // new, or away for more than 24 hours
      id = this.newId(); counted = "";
      this.sql.exec("INSERT INTO recent (id, t, made, day) VALUES (?, ?, ?, '')", id, now, now);
    }
    if (counted !== day) {                          // each day's totals: once per game per day, as before
      this.sql.exec("UPDATE recent SET day = ? WHERE id = ?", day, id);
      this.add(day, "all", ""); this.add(day, "ver", ver); this.add(day, "sys", sys); this.add(day, "region", region);
    }
    const research = b.research === true ? 1 : 0;   // research mode: on now (last 24 hours), and once per game per day
    this.sql.exec("UPDATE recent SET research = ? WHERE id = ?", research, id);
    if (research && (this.sql.exec("SELECT rday FROM recent WHERE id = ?", id).toArray()[0] || {}).rday !== day) {
      this.sql.exec("UPDATE recent SET rday = ? WHERE id = ?", day, id);
      this.add(day, "research", "");
    }
    return new Response(`${day} ${id}`);
  }
}
const DAY_MS = 24 * 3600 * 1000;

function refuseHere(text, code, reason) {           // a message, then closed: outside any room
  const [client, server] = Object.values(new WebSocketPair());
  server.accept();
  server.send(say(text));
  server.close(code, reason);
  return new Response(null, { status: 101, webSocket: client });
}

function msg(type, id, data) {
  const out = new Uint8Array(2 + (data ? data.length : 0));
  out[0] = type; out[1] = id;
  if (data) out.set(data, 2);
  return out;
}
const say = (text) => msg(4, 0, new TextEncoder().encode(text));
function safe(f) { try { f(); } catch (e) { /* the other side is gone already */ } }

// ---------------------------------------------------------------- open rooms
// A host who chooses "Open to anyone" adds &open=1&name=..&note=.. to its room's
// address: the room is listed (Lobby) until the session starts (the host sends
// type 7), the host leaves, or two hours pass. /rooms (a WebSocket, as /count)
// answers the list: a first line "rooms <n> players <n>", then one line per
// room: code, the host's name, the note, players, the version, minutes open
// (tab between them). Only what the host chose to show.
async function rooms(req, url, env) {
  if (req.headers.get("Upgrade") !== "websocket") return new Response("WebSocket only\n", { status: 426 });
  if (url.searchParams.get("app") !== APP) return refuseHere(WHO, 4002, "not this app");
  let text = "rooms 0 players 0";
  try {
    const r = await env.LOBBY.get(env.LOBBY.idFromName("lobby")).fetch("https://relay/list");
    if (r.ok) text = await r.text();
  } catch (e) { text = "busy"; }
  const [client, server] = Object.values(new WebSocketPair());
  server.accept();
  server.send(text);
  server.close(1000, "listed");
  return new Response(null, { status: 101, webSocket: client });
}
const clean = (t, n) => String(t || "").replace(/[\t\r\n\x00-\x1f]/g, " ").slice(0, n);

export class Lobby {
  constructor(ctx, env) {
    this.ctx = ctx; this.sql = ctx.storage.sql;
    this.sql.exec("CREATE TABLE IF NOT EXISTS rooms (code TEXT PRIMARY KEY, name TEXT, note TEXT, players INTEGER, ver TEXT, since INTEGER, seen INTEGER)");
  }
  async fetch(req) {
    const u = new URL(req.url), now = Date.now();
    this.sql.exec("DELETE FROM rooms WHERE seen < ? OR since < ?", now - 30 * 60000, now - 2 * 3600000);   // forgotten ones
    if (u.pathname === "/put") {
      const b = await req.json();
      if (!/^[A-HJ-NP-Z2-9]{8}$/.test(b.code || "")) return new Response("bad", { status: 400 });
      this.sql.exec(`INSERT INTO rooms (code, name, note, players, ver, since, seen) VALUES (?, ?, ?, ?, ?, ?, ?)
                     ON CONFLICT (code) DO UPDATE SET players = excluded.players, seen = excluded.seen`,
                    b.code, clean(b.name, 24), clean(b.note, 60), Math.max(1, Math.min(4, b.players | 0)), clean(b.ver, 24), now, now);
      return new Response("ok");
    }
    if (u.pathname === "/del") { this.sql.exec("DELETE FROM rooms WHERE code = ?", (await req.json()).code || ""); return new Response("ok"); }
    const list = this.sql.exec("SELECT code, name, note, players, ver, since FROM rooms ORDER BY since DESC LIMIT 50").toArray();
    const players = list.reduce((t, r) => t + r.players, 0);
    return new Response([`rooms ${list.length} players ${players}`,
      ...list.map((r) => [r.code, r.name, r.note, r.players, r.ver, Math.floor((now - r.since) / 60000)].join("\t"))].join("\n"));
  }
}

export class Room {
  constructor(ctx, env) { this.ctx = ctx; this.env = env; }

  // an open room: its line in the Lobby (players: the host and the friends connected)
  async listing(gone) {
    const st = await this.ctx.storage.get("open");
    if (!st) return;
    const lobby = this.env.LOBBY.get(this.env.LOBBY.idFromName("lobby"));
    try {
      if (gone) { await lobby.fetch("https://relay/del", { method: "POST", body: JSON.stringify({ code: st.code }) }); await this.ctx.storage.delete("open"); }
      else {
        const players = 1 + this.ctx.getWebSockets().filter((w) => { const a = w.deserializeAttachment(); return a && a.role === "join"; }).length;
        await lobby.fetch("https://relay/put", { method: "POST", body: JSON.stringify({ ...st, players }) });
      }
    } catch (e) { /* the list can wait */ }
  }

  host() { return this.ctx.getWebSockets("host")[0]; }

  // (only in the object named "~versions") the versions seen, kept: the stable,
  // the one before it and when the stable changed, the nightly
  async versions({ stable, nightly }) {
    const st = (await this.ctx.storage.get("v")) || {};
    const now = Date.now();
    if (stable && stable !== st.stable) { if (st.stable) { st.prev = st.stable; st.since = now; } st.stable = stable; }
    if (nightly) st.nightly = nightly;
    await this.ctx.storage.put("v", st);
    const allowed = [st.stable, st.nightly].filter(Boolean);
    if (st.prev && st.since && now - st.since < GRACE_MS) allowed.push(st.prev);
    return new Response(JSON.stringify({ allowed }), { headers: { "content-type": "application/json" } });
  }

  refuse(text) {
    const [client, server] = Object.values(new WebSocketPair());
    this.ctx.acceptWebSocket(server, ["refused"]);
    server.serializeAttachment({ role: "refused" });
    server.send(say(text));
    server.close(4000, "refused");
    return new Response(null, { status: 101, webSocket: client });
  }

  // the host's home address for a friend in the same place (NEAR above); nothing for anyone else
  async near(req) {
    const st = await this.ctx.storage.get("near");
    const ip = req.headers.get("x-ip") || "";
    return new Response(this.host() && st && ip && st.ip === ip ? st.lan : "-");
  }

  async fetch(req) {
    if (new URL(req.url).pathname === "/~versions") return this.versions(await req.json());
    if (new URL(req.url).pathname === "/~near") return this.near(req);
    const role = new URL(req.url).searchParams.get("role");
    if (role === "host") {
      if (this.host()) return this.refuse("Someone is already hosting with this code.");
      const [client, server] = Object.values(new WebSocketPair());
      this.ctx.acceptWebSocket(server, ["host"]);
      server.serializeAttachment({ role: "host", t: Date.now() });
      server.send(msg(3, 0, new Uint8Array([1])));
      const q = new URL(req.url).searchParams, code = (new URL(req.url).pathname.match(CODE) || [])[1];
      const lan = String(q.get("lan") || ""), ip = req.headers.get("CF-Connecting-IP") || "";
      if (LAN.test(lan) && ip) await this.ctx.storage.put("near", { lan, ip });   // (kept only while the host is here)
      else await this.ctx.storage.delete("near");
      if (q.get("open") === "1" && code) {                       // open to anyone: listed
        await this.ctx.storage.put("open", { code, name: clean(q.get("name"), 24), note: clean(q.get("note"), 60), ver: clean(q.get("ver"), 24) });
        await this.listing(false);
      }
      return new Response(null, { status: 101, webSocket: client });
    }
    const host = this.host();
    if (!host) return this.refuse("Nobody is hosting with this code (check it, and that your friend's game is still waiting).");
    const used = new Set();
    for (const w of this.ctx.getWebSockets()) { const a = w.deserializeAttachment(); if (a && a.id) used.add(a.id); }
    let id = 1;
    while (used.has(id) && id < 255) id++;
    if (id >= 255) return this.refuse("This session is full.");
    const [client, server] = Object.values(new WebSocketPair());
    this.ctx.acceptWebSocket(server, ["j" + id]);
    server.serializeAttachment({ role: "join", id });
    server.send(msg(3, id, new Uint8Array([1])));
    safe(() => host.send(msg(0, id)));
    await this.listing(false);                                    // (an open room: one more player)
    return new Response(null, { status: 101, webSocket: client });
  }

  webSocketMessage(ws, data) {
    if (typeof data === "string") return;
    const b = new Uint8Array(data);
    if (b.length < 2) return;
    const a = ws.deserializeAttachment() || {};
    if (a.role === "host" && a.t && Date.now() - a.t > MAX_HOURS * 3600 * 1000) {   // too long: everyone told, closed
      for (const w of this.ctx.getWebSockets()) safe(() => { w.send(say("This session has run for " + MAX_HOURS + " hours: start a new one to keep playing.")); w.close(1000, "too long"); });
      return;
    }
    if (a.role === "host" && b[0] === 6) {                      // several friends at once
      for (let p = 2; p + 3 <= b.length; ) {
        const id = b[p], n = b[p + 1] | (b[p + 2] << 8);
        if (p + 3 + n > b.length) break;
        const to = this.ctx.getWebSockets("j" + id)[0];
        if (to) { const out = new Uint8Array(2 + n); out[0] = 1; out[1] = 0; out.set(b.subarray(p + 3, p + 3 + n), 2); safe(() => to.send(out)); }
        else safe(() => ws.send(msg(2, id)));
        p += 3 + n;
      }
      return;
    }
    if (a.role === "host" && b[0] === 7) { this.ctx.waitUntil(this.listing(true)); return; }   // the session started: not listed any more
    if (a.role === "host") {
      const to = this.ctx.getWebSockets("j" + b[1])[0];
      if (!to) { if (b[0] === 1) safe(() => ws.send(msg(2, b[1]))); return; }
      if (b[0] === 1) { const out = b.slice(); out[1] = 0; safe(() => to.send(out)); }
      else if (b[0] === 2) safe(() => to.close(1000, "closed by the host"));
    } else if (a.role === "join") {
      const host = this.host();
      if (!host) { safe(() => { ws.send(say("The host has left.")); ws.close(1000, "no host"); }); return; }
      if (b[0] === 1) { const out = b.slice(); out[1] = a.id; safe(() => host.send(out)); }
      else if (b[0] === 2) safe(() => ws.close(1000, "closed"));
    }
  }

  gone(ws) {
    const a = ws.deserializeAttachment() || {};
    if (a.role === "host") { this.ctx.waitUntil(this.listing(true)); this.ctx.waitUntil(this.ctx.storage.delete("near")); }
    else if (a.role === "join") this.ctx.waitUntil(this.listing(false));
    if (a.role === "host") {
      for (const w of this.ctx.getWebSockets()) {
        if (w === ws) continue;
        safe(() => { w.send(say("The host has left.")); w.close(1000, "host left"); });
      }
    } else if (a.role === "join") {
      const host = this.host();
      if (host && host !== ws) safe(() => host.send(msg(2, a.id)));
    }
    safe(() => ws.close(1000, "bye"));
  }
  webSocketClose(ws) { this.gone(ws); }
  webSocketError(ws) { this.gone(ws); }
}
