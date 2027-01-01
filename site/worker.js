// Cloudflare Worker: the download page and the key server in one file.
// Variables: SECRET (same value as the FC_SECRET GitHub secret), DOWNLOAD_URL (link to the .geode).
const ALPHABET = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnpqrstuvwxyz23456789!#$%&*+=?@";
const WAIT = 180, LIFE = 86400;

const sha = async (text) => new Uint8Array(await crypto.subtle.digest("SHA-256", new TextEncoder().encode(text)));
const chars = (bytes) => Array.from(bytes, (b) => ALPHABET[b % ALPHABET.length]).join("");
const hex = (bytes) => Array.from(bytes, (b) => b.toString(16).padStart(2, "0")).join("");
const sign = async (secret, start, nonce) => hex(await sha(`${secret}|t|${start}|${nonce}`)).slice(0, 32);

export async function makeKey(secret, expires, nonce) {
  let time = "";
  for (let n = expires, i = 0; i < 6; i++, n = Math.floor(n / ALPHABET.length)) time = ALPHABET[n % ALPHABET.length] + time;
  return time + nonce + chars((await sha(`${secret}|${time}${nonce}`)).slice(0, 12));
}

const json = (body, status = 200) =>
  new Response(JSON.stringify(body), { status, headers: { "content-type": "application/json", "cache-control": "no-store" } });

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    if (url.pathname === "/") {
      const link = /^https:\/\/[^"<> ]+$/.test(env.DOWNLOAD_URL || "") ? env.DOWNLOAD_URL : "#";
      return new Response(PAGE.replace("{{DOWNLOAD}}", () => link), { headers: { "content-type": "text/html; charset=utf-8" } });
    }
    if (!env.SECRET) return json({ error: "SECRET is not set" }, 500);
    const now = Math.floor(Date.now() / 1000);

    // The start time is signed, so the 3 minutes cannot be skipped in the browser.
    if (url.pathname === "/start" && request.method === "POST") {
      const nonce = chars(crypto.getRandomValues(new Uint8Array(4)));
      return json({ token: `${now}.${nonce}.${await sign(env.SECRET, now, nonce)}`, wait: WAIT });
    }
    if (url.pathname === "/key") {
      const [start, nonce, mac] = (url.searchParams.get("token") || "").split(".");
      if (!mac || mac !== (await sign(env.SECRET, start, nonce))) return json({ error: "bad token" }, 400);
      const left = Number(start) + WAIT - now;
      if (left > 0) return json({ wait: left }, 425);
      // Counted from the start, so asking again never extends a key.
      const expires = Number(start) + WAIT + LIFE;
      if (now >= expires) return json({ error: "expired" }, 410);
      return json({ key: await makeKey(env.SECRET, expires, nonce), expires });
    }
    return new Response("Not found", { status: 404 });
  },
};

const PAGE = `<!doctype html>
<html lang="sk">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>FilipHov FC – Každý frame sa počíta</title>
<style>
*{box-sizing:border-box;margin:0}
body{font:16px/1.5 system-ui,Segoe UI,sans-serif;color:#f4f2ff;background:#0d0a1f;min-height:100vh;overflow-x:hidden}
body::before{content:"";position:fixed;inset:-40%;z-index:-1;background:radial-gradient(circle at 25% 30%,#ff2e8855,transparent 35%),radial-gradient(circle at 75% 35%,#00e5ff44,transparent 35%),radial-gradient(circle at 50% 80%,#8b5cff55,transparent 38%);animation:drift 18s ease-in-out infinite alternate}
@keyframes drift{to{transform:translate(6%,-5%) rotate(8deg)}}
main{max-width:900px;margin:auto;padding:56px 20px;text-align:center}
.logo{display:inline-block;font-weight:800;letter-spacing:.2em;border:2px solid #00e5ff;border-radius:99px;padding:6px 18px;color:#00e5ff}
h1{font-size:clamp(2.4rem,9vw,5rem);line-height:1.05;margin:22px 0 12px;background:linear-gradient(90deg,#ff4d5e,#ffd140,#3ddc84,#38bdf8,#b46eff);-webkit-background-clip:text;background-clip:text;color:transparent}
p.lead{font-size:1.15rem;color:#c9c4ee;max-width:560px;margin:auto}
.buttons{display:flex;flex-wrap:wrap;gap:14px;justify-content:center;margin:30px 0 44px}
.btn{font:700 1.05rem system-ui,sans-serif;border:0;border-radius:14px;padding:15px 30px;cursor:pointer;text-decoration:none;color:#0d0a1f;background:linear-gradient(135deg,#00e5ff,#3ddc84);transition:transform .15s,box-shadow .15s}
.btn.pink{background:linear-gradient(135deg,#ff70b4,#ffd140)}
.btn:hover{transform:translateY(-3px);box-shadow:0 10px 30px #00e5ff44}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(230px,1fr));gap:16px;text-align:left}
.card{background:#ffffff0d;border:1px solid #ffffff1f;border-top:4px solid var(--c);border-radius:16px;padding:20px}
.card h2{font-size:1.1rem;color:var(--c);margin-bottom:6px}
.card p{color:#c9c4ee;font-size:.95rem}
dialog{margin:auto;width:min(440px,92vw);border:2px solid #8b5cff;border-radius:22px;background:#171232;color:inherit;padding:28px;text-align:center}
dialog::backdrop{background:#05030fcc;backdrop-filter:blur(5px)}
.ring{width:190px;height:190px;border-radius:50%;margin:18px auto;display:grid;place-items:center;background:conic-gradient(#00e5ff,#b46eff,#ff70b4 var(--p),#ffffff18 0)}
.ring span{width:162px;height:162px;border-radius:50%;background:#171232;display:grid;place-items:center;font:800 2.6rem ui-monospace,monospace}
output{display:block;font:700 1.15rem ui-monospace,monospace;background:#0d0a1f;border:1px dashed #ffd140;border-radius:12px;padding:16px;margin:18px 0;word-break:break-all;user-select:all}
.close{background:none;border:0;color:#c9c4ee;margin-top:14px;cursor:pointer;font:inherit;text-decoration:underline}
[hidden]{display:none!important}
@media (prefers-reduced-motion:reduce){body::before{animation:none}.btn{transition:none}}
</style>
</head>
<body>
<main>
  <span class="logo">FILIPHOV FC</span>
  <h1>Každý frame sa počíta.</h1>
  <p class="lead">Frame Window Counter pre Geometry Dash 2.2091. Nahraj, naskenuj a pozri sa, aké presné sú tvoje kliky.</p>
  <div class="buttons">
    <a class="btn" href="{{DOWNLOAD}}">⬇ Stiahnuť mod</a>
    <button class="btn pink" id="open">🔑 Get Key</button>
  </div>
  <div class="grid">
    <div class="card" style="--c:#ff70b4"><h2>1. Stiahni</h2><p>Súbor <b>filiphov.fc.geode</b> vlož do priečinka <b>geode/mods</b> a reštartuj hru.</p></div>
    <div class="card" style="--c:#ffd140"><h2>2. Získaj kľúč</h2><p>Klikni na Get Key a počkaj 3 minúty. Kľúč platí 24 hodín.</p></div>
    <div class="card" style="--c:#00e5ff"><h2>3. Hraj</h2><p>V practice mode pauzni, stlač <b>FC</b> a vlož kľúč. Stačí raz po každom zapnutí hry.</p></div>
  </div>
</main>
<dialog id="box" aria-labelledby="title">
  <h2 id="title">Tvoj aktivačný kľúč</h2>
  <p id="status" role="status"></p>
  <div class="ring" id="ring"><span id="time">3:00</span></div>
  <div id="done" hidden><output id="key"></output><button class="btn" id="copy">Kopírovať</button> <button class="btn pink" id="again">Nový kľúč</button></div>
  <button class="btn pink" id="retry" hidden>Skúsiť znova</button>
  <br><button class="close" id="close">Zavrieť</button>
</dialog>
<script>
const $ = (id) => document.getElementById(id);
const store = {
  get() { try { return localStorage.getItem("fc-token"); } catch { return this.v; } },
  set(v) { this.v = v; try { v ? localStorage.setItem("fc-token", v) : localStorage.removeItem("fc-token"); } catch {} },
};
let timer, busy = false;
const show = (state) => { $("ring").hidden = state !== "wait"; $("done").hidden = state !== "done"; $("retry").hidden = state !== "error"; };
function fail() { show("error"); $("status").textContent = "Niečo sa pokazilo. Skús to znova."; }
function countdown(seconds) {
  const end = Date.now() + seconds * 1000;
  show("wait");
  $("status").textContent = "Počkaj, kľúč sa pripravuje…";
  const tick = () => {
    const left = Math.max(0, Math.ceil((end - Date.now()) / 1000));
    $("time").textContent = Math.floor(left / 60) + ":" + String(left % 60).padStart(2, "0");
    $("ring").style.setProperty("--p", 100 - Math.min(100, left / 1.8) + "%");
    if (!left) { clearInterval(timer); redeem(); }
  };
  clearInterval(timer);
  timer = setInterval(tick, 500);
  tick();
}
async function redeem() {
  const token = store.get();
  if (!token) return start();
  try {
    const res = await fetch("/key?token=" + encodeURIComponent(token));
    const data = await res.json();
    if (res.status === 425) return countdown(data.wait);
    if (res.status === 410 || res.status === 400) { store.set(null); return start(); }
    if (!res.ok) return fail();
    show("done");
    $("key").textContent = data.key;
    $("status").textContent = "Platí do " + new Date(data.expires * 1000).toLocaleString("sk-SK");
  } catch { fail(); }
}
async function start() {
  try {
    const res = await fetch("/start", { method: "POST" });
    if (!res.ok) return fail();
    const data = await res.json();
    store.set(data.token);
    countdown(data.wait);
  } catch { fail(); }
}
async function run() {
  if (busy) return;
  busy = true;
  show("");
  $("status").textContent = "Načítavam…";
  await redeem();
  busy = false;
}
$("open").onclick = () => { $("box").showModal(); run(); };
$("retry").onclick = run;
$("again").onclick = () => { store.set(null); $("copy").textContent = "Kopírovať"; run(); };
$("close").onclick = () => $("box").close();
$("box").onclose = () => clearInterval(timer);
$("copy").onclick = async () => {
  try { await navigator.clipboard.writeText($("key").textContent); $("copy").textContent = "Skopírované ✓"; }
  catch { getSelection().selectAllChildren($("key")); }
};
</script>
</body>
</html>`;
