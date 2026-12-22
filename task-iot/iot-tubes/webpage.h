// Dashboard web, disajikan oleh ESP32 (tanpa CDN, bekerja offline).
#pragma once
#include <Arduino.h>

const char INDEX_HTML[] PROGMEM = R"HTML(<!DOCTYPE html>
<html lang="id">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1, viewport-fit=cover">
<title>Arm Tilt - Sudut Siku</title>
<style>
:root{
  --bg:#f4f6f8; --card:#ffffff; --ink:#15202b; --mute:#5b6b7a; --line:#d9e0e6;
  --accent:#0b7bd1; --good:#1a9e55; --warn:#d98a00; --bad:#d6342c; --arm:#8aa4bd; --body:#e3e9ef;
}
@media (prefers-color-scheme: dark){
  :root{ --bg:#0e141a; --card:#17202a; --ink:#e8eef4; --mute:#93a4b4; --line:#2a3744;
         --accent:#4aa8f0; --good:#34c777; --warn:#f0a63a; --bad:#ff6b62; --arm:#6f8aa6; --body:#243240; }
}
*{box-sizing:border-box}
body{margin:0;background:var(--bg);color:var(--ink);font:15px/1.4 system-ui,-apple-system,"Segoe UI",Roboto,sans-serif}
header{display:flex;flex-wrap:wrap;gap:8px 16px;align-items:center;justify-content:space-between;padding:12px 16px;
       padding-top:max(12px,env(safe-area-inset-top))}
h1{font-size:18px;margin:0}
.chips{display:flex;gap:6px;flex-wrap:wrap}
.chip{display:inline-flex;align-items:center;gap:6px;padding:3px 10px;border-radius:999px;background:var(--card);
      border:1px solid var(--line);font-size:12.5px;color:var(--mute)}
.dot{width:9px;height:9px;border-radius:50%;background:var(--bad)}
.dot.on{background:var(--good)}
#banner{margin:0 16px 8px;padding:10px 14px;border-radius:10px;font-weight:600;display:none}
#banner.info{display:block;background:rgba(11,123,209,.14);color:var(--accent)}
#banner.warn{display:block;background:rgba(217,138,0,.16);color:var(--warn)}
#banner.bad{display:block;background:rgba(214,52,44,.14);color:var(--bad)}
main{display:grid;gap:12px;padding:0 16px 24px;grid-template-columns:repeat(auto-fit,minmax(310px,1fr));max-width:1200px;margin:0 auto}
.card{background:var(--card);border:1px solid var(--line);border-radius:14px;padding:14px}
.card h2{font-size:13px;margin:0 0 8px;color:var(--mute);font-weight:600;letter-spacing:.04em;text-transform:uppercase}
.wide{grid-column:1/-1}
.big{font-size:76px;font-weight:700;line-height:1;font-variant-numeric:tabular-nums}
.big small{font-size:30px;font-weight:600;color:var(--mute)}
.sub{display:flex;gap:18px;flex-wrap:wrap;margin-top:8px;color:var(--mute)}
.sub b{color:var(--ink);font-variant-numeric:tabular-nums}
.bar{position:relative;height:12px;border-radius:6px;background:var(--body);margin-top:14px}
.bar i{position:absolute;left:0;top:0;bottom:0;border-radius:6px;background:var(--accent)}
.bar u{position:absolute;top:-3px;bottom:-3px;width:2px;background:var(--mute);text-decoration:none}
canvas{width:100%;display:block}
#arm{aspect-ratio:1/1;max-height:430px;margin:0 auto}
#cAngle{height:170px} #cSpeed{height:120px}
.stats{display:grid;grid-template-columns:repeat(2,1fr);gap:10px}
.stat{background:var(--bg);border-radius:10px;padding:8px 10px}
.stat span{display:block;font-size:12px;color:var(--mute)}
.stat b{font-size:20px;font-variant-numeric:tabular-nums}
.reps{font-size:64px;font-weight:700;line-height:1}
.state{display:inline-block;padding:2px 10px;border-radius:999px;background:var(--body);font-size:13px;margin-left:8px;vertical-align:middle}
.row{display:flex;gap:8px;flex-wrap:wrap;align-items:center;margin-top:8px}
button{font:inherit;padding:10px 14px;border-radius:10px;border:1px solid var(--line);background:var(--card);color:var(--ink);cursor:pointer}
button.primary{background:var(--accent);border-color:var(--accent);color:#fff;font-weight:600}
button.rec{border-color:var(--bad);color:var(--bad)} button.rec.on{background:var(--bad);color:#fff}
button:disabled{opacity:.45;cursor:default}
input[type=number]{width:70px;font:inherit;padding:8px;border-radius:8px;border:1px solid var(--line);background:var(--bg);color:var(--ink)}
details{margin-top:10px;color:var(--mute)} details summary{cursor:pointer;color:var(--ink)}
details ul{margin:6px 0 0 18px;padding:0}
label{color:var(--mute);font-size:13px}
</style>
</head>
<body>
<header>
  <h1>Arm Tilt &middot; Sudut Siku</h1>
  <div class="chips">
    <span class="chip"><span class="dot" id="dConn"></span><span id="tConn">menghubungkan</span></span>
    <span class="chip"><span class="dot" id="dU"></span>Lengan atas</span>
    <span class="chip"><span class="dot" id="dF"></span>Lengan bawah</span>
    <span class="chip"><span id="tFs">0</span> Hz</span>
  </div>
</header>
<div id="banner"></div>
<main>
  <section class="card">
    <h2>Sudut siku (fleksi)</h2>
    <div class="big"><span id="vAngle">--</span><small>&deg;</small></div>
    <div class="bar"><i id="barFill" style="width:0"></i><u id="barLo"></u><u id="barHi"></u></div>
    <div class="sub">
      <span>Lengan atas dari vertikal: <b id="vUpper">--</b>&deg;</span>
      <span>Kecepatan sudut: <b id="vOmega">--</b> &deg;/s</span>
    </div>
  </section>

  <section class="card">
    <h2>Simulasi lengan (tampak samping)</h2>
    <canvas id="arm"></canvas>
  </section>

  <section class="card">
    <h2>Repetisi</h2>
    <div><span class="reps" id="vReps">0</span><span class="state" id="vState">Siap</span></div>
    <div class="stats" style="margin-top:10px">
      <div class="stat"><span>ROM repetisi terakhir</span><b id="vRom">--</b></div>
      <div class="stat"><span>ROM rata-rata</span><b id="vAvg">--</b></div>
      <div class="stat"><span>Sudut min / maks sesi</span><b id="vMinMax">--</b></div>
      <div class="stat"><span>Tempo naik / turun</span><b id="vTempo">--</b></div>
      <div class="stat"><span>Kecepatan puncak</span><b id="vPeak">--</b></div>
      <div class="stat"><span>Ambang awal / tekuk</span><b id="vThr">--</b></div>
    </div>
  </section>

  <section class="card wide">
    <h2>Grafik 10 detik terakhir</h2>
    <canvas id="cAngle"></canvas>
    <canvas id="cSpeed" style="margin-top:6px"></canvas>
  </section>

  <section class="card wide">
    <h2>Kontrol</h2>
    <div class="row">
      <button class="primary" id="btnCal">Kalibrasi</button>
      <button id="btnRst">Reset repetisi</button>
      <button id="btnInv">Balik arah sudut</button>
      <span style="flex:1"></span>
      <button class="rec" id="btnRec">&#9679; Rekam</button>
      <button id="btnCsv" disabled>Unduh CSV</button>
      <span id="recInfo" style="color:var(--mute)"></span>
    </div>
    <div class="row">
      <label>Ambang awal (&deg;) <input type="number" id="inLo" min="5" max="80" step="1" value="30"></label>
      <label>Ambang tekuk (&deg;) <input type="number" id="inHi" min="25" max="170" step="1" value="90"></label>
      <button id="btnThr">Terapkan</button>
    </div>
    <details>
      <summary>Panduan pemasangan dan kalibrasi</summary>
      <ul>
        <li>Pasang kedua MPU6050 dengan orientasi sama di sisi luar lengan: sumbu X menuju tangan, sumbu Z menghadap keluar dari kulit. Gerakan siku harus berputar mengelilingi sumbu Z.</li>
        <li>Sensor lengan atas di alamat 0x68 (AD0 ke GND), sensor lengan bawah di 0x69 (AD0 ke 3V3).</li>
        <li>Kalibrasi: berdiri, lengan lurus menggantung dan rileks, tekan Kalibrasi, lalu diam selama 2 detik. Sudut 0&deg; = lengan lurus.</li>
        <li>Jika menekuk siku tetapi sudut bernilai negatif, arah dibalik otomatis pada tekukan pertama di atas 30&deg;. Tombol Balik arah untuk membalik manual.</li>
        <li>Gerakan harus di bidang depan-belakang tubuh. Lengan yang memutar keluar bidang itu akan mengurangi akurasi.</li>
      </ul>
    </details>
  </section>
</main>

<script>
(function(){
"use strict";
var $ = function(id){ return document.getElementById(id); };
var st = {cs:0,cd:0,su:0,sf:0,sg:1,lo:30,hi:90,rp:0,rs:0,rom:0,ar:0,mn:0,mx:0,up:0,dn:0,pw:0,fs:0};
var STATE_TXT = ["Siap","Naik","Puncak","Turun"];
var WINDOW_MS = 10000;
var seq = null, connected = false, lastGapAt = -99999, lastOkAt = 0;
var T = [], E = [], U = [], W = [];
var rec = false, rows = [], recT0 = 0;
var calCountdown = 0, calTimer = null, thrDirty = false;

// ---------- komunikasi ----------
function cmd(q){
  return fetch("/cmd?" + q, {cache:"no-store"}).catch(function(){});
}
function handle(j){
  if (j.g === 2){ T = []; E = []; U = []; W = []; }
  if (j.g === 1) lastGapAt = performance.now();
  seq = j.q;
  ["cs","cd","su","sf","sg","lo","hi","rp","rs","rom","ar","mn","mx","up","dn","pw","fs"].forEach(function(k){ st[k] = j[k]; });
  for (var i = 0; i < j.d.length; i++){
    var d = j.d[i];
    T.push(d[0]); E.push(d[1] / 10); U.push(d[2] / 10); W.push(d[3]);
    if (rec) rows.push(((d[0] - recT0) / 1000).toFixed(3) + "," + (d[1] / 10).toFixed(1) + "," + (d[2] / 10).toFixed(1) + "," + d[3] + "," + st.rp + "," + st.cd);
  }
  if (T.length){
    var tl = T[T.length - 1], cut = 0;
    while (cut < T.length && tl - T[cut] > WINDOW_MS + 500) cut++;
    if (cut){ T.splice(0, cut); E.splice(0, cut); U.splice(0, cut); W.splice(0, cut); }
  }
}
function poll(){
  var ctl = new AbortController();
  var to = setTimeout(function(){ ctl.abort(); }, 1500);
  fetch("/api" + (seq === null ? "" : "?s=" + seq), {cache:"no-store", signal:ctl.signal})
    .then(function(r){ return r.json(); })
    .then(function(j){ clearTimeout(to); connected = true; lastOkAt = performance.now(); handle(j); setTimeout(poll, 40); })
    .catch(function(){ clearTimeout(to); connected = false; setTimeout(poll, 500); });
}

// ---------- tombol ----------
$("btnCal").onclick = function(){
  if (calTimer) return;
  calCountdown = 3;
  calTimer = setInterval(function(){
    calCountdown--;
    if (calCountdown <= 0){ clearInterval(calTimer); calTimer = null; cmd("c=cal"); }
  }, 1000);
};
$("btnRst").onclick = function(){ cmd("c=rst"); };
$("btnInv").onclick = function(){ cmd("c=inv"); };
$("inLo").oninput = $("inHi").oninput = function(){ thrDirty = true; };
$("btnThr").onclick = function(){
  cmd("c=thr&lo=" + encodeURIComponent($("inLo").value) + "&hi=" + encodeURIComponent($("inHi").value));
  setTimeout(function(){ thrDirty = false; }, 700);
};
$("btnRec").onclick = function(){
  rec = !rec;
  if (rec){ rows = []; recT0 = T.length ? T[T.length - 1] : 0; }
  $("btnRec").classList.toggle("on", rec);
  $("btnRec").innerHTML = rec ? "&#9632; Stop" : "&#9679; Rekam";
  $("btnCsv").disabled = !rows.length && rec;
};
$("btnCsv").onclick = function(){
  if (!rows.length) return;
  var blob = new Blob(["t_s,elbow_deg,upper_deg,omega_dps,reps,calibrated\n" + rows.join("\n") + "\n"], {type:"text/csv"});
  var a = document.createElement("a");
  var n = new Date(), p = function(v){ return (v < 10 ? "0" : "") + v; };
  a.href = URL.createObjectURL(blob);
  a.download = "bicep_" + n.getFullYear() + p(n.getMonth() + 1) + p(n.getDate()) + "-" + p(n.getHours()) + p(n.getMinutes()) + p(n.getSeconds()) + ".csv";
  document.body.appendChild(a); a.click(); document.body.removeChild(a);
  setTimeout(function(){ URL.revokeObjectURL(a.href); }, 2000);
};

// ---------- gambar ----------
function css(n){ return getComputedStyle(document.documentElement).getPropertyValue(n).trim(); }
function fit(cv){
  var dpr = window.devicePixelRatio || 1;
  var w = Math.max(1, Math.round(cv.clientWidth * dpr)), h = Math.max(1, Math.round(cv.clientHeight * dpr));
  if (cv.width !== w || cv.height !== h){ cv.width = w; cv.height = h; }
  return dpr;
}
function drawArm(){
  var cv = $("arm"), dpr = fit(cv), ctx = cv.getContext("2d"), W_ = cv.width, H = cv.height;
  ctx.clearRect(0, 0, W_, H);
  var e = E.length ? E[E.length - 1] : 0, u = U.length ? U[U.length - 1] : 0;
  var sx = W_ * 0.36, sy = H * 0.2, L = H * 0.33, wu = H * 0.075, wf = H * 0.062;
  // badan
  ctx.fillStyle = css("--body");
  ctx.beginPath();
  if (ctx.roundRect) ctx.roundRect(sx - H * 0.11, H * 0.03, H * 0.15, H * 0.8, H * 0.07); else ctx.rect(sx - H * 0.11, H * 0.03, H * 0.15, H * 0.8);
  ctx.fill();
  function dir(phi){ var r = phi * Math.PI / 180; return [Math.sin(r), Math.cos(r)]; }
  var du = dir(u), ex = sx + du[0] * L, ey = sy + du[1] * L;
  var df = dir(u + e), hx = ex + df[0] * L, hy = ey + df[1] * L;
  // garis ambang (lo, hi) dari siku
  function ghost(deg, col){
    var g = dir(u + deg);
    ctx.save(); ctx.setLineDash([6 * dpr, 6 * dpr]); ctx.strokeStyle = col; ctx.lineWidth = 1.5 * dpr; ctx.globalAlpha = .7;
    ctx.beginPath(); ctx.moveTo(ex, ey); ctx.lineTo(ex + g[0] * L, ey + g[1] * L); ctx.stroke(); ctx.restore();
  }
  ghost(st.lo, css("--warn")); ghost(st.hi, css("--good"));
  ctx.lineCap = "round";
  // lengan atas
  ctx.strokeStyle = css("--arm"); ctx.lineWidth = wu;
  ctx.beginPath(); ctx.moveTo(sx, sy); ctx.lineTo(ex, ey); ctx.stroke();
  // lengan bawah (warna menurut zona)
  var zc = e >= st.hi ? css("--good") : (e >= st.lo ? css("--warn") : css("--accent"));
  ctx.strokeStyle = zc; ctx.lineWidth = wf;
  ctx.beginPath(); ctx.moveTo(ex, ey); ctx.lineTo(hx, hy); ctx.stroke();
  // tangan, sendi
  ctx.fillStyle = zc; ctx.beginPath(); ctx.arc(hx, hy, wf * 0.75, 0, 7); ctx.fill();
  ctx.fillStyle = css("--ink"); ctx.beginPath(); ctx.arc(sx, sy, wu * 0.32, 0, 7); ctx.fill();
  ctx.beginPath(); ctx.arc(ex, ey, wu * 0.28, 0, 7); ctx.fill();
  // penanda sensor
  function sensor(ax, ay, bx, by, ok, ang){
    var mx = ax + (bx - ax) * 0.5, my = ay + (by - ay) * 0.5;
    ctx.save(); ctx.translate(mx, my); ctx.rotate(-ang * Math.PI / 180);
    ctx.fillStyle = ok ? css("--bad") : css("--mute"); ctx.globalAlpha = ok ? 1 : .5;
    ctx.fillRect(-wu * 0.28, -wu * 0.45, wu * 0.56, wu * 0.9); ctx.restore();
  }
  sensor(sx, sy, ex, ey, st.su, u); sensor(ex, ey, hx, hy, st.sf, u + e);
  // busur sudut di siku
  var r = L * 0.34, au = Math.atan2(du[1], du[0]), af = Math.atan2(df[1], df[0]);
  ctx.strokeStyle = css("--ink"); ctx.lineWidth = 2 * dpr;
  ctx.beginPath();
  if (e >= 0) ctx.arc(ex, ey, r, af, au, false); else ctx.arc(ex, ey, r, au, af, false);
  ctx.stroke();
  ctx.fillStyle = css("--ink"); ctx.font = "600 " + (H * 0.06) + "px system-ui,sans-serif"; ctx.textAlign = "center"; ctx.textBaseline = "middle";
  var mid = (au + af) / 2; if (Math.abs(au - af) > Math.PI) mid += Math.PI;
  ctx.fillText(d0(e) + "°", ex + Math.cos(mid) * (r + H * 0.07), ey + Math.sin(mid) * (r + H * 0.07));
}
function drawChart(cv, ys, min, max, lines, color, unit){
  var dpr = fit(cv), ctx = cv.getContext("2d"), w = cv.width, h = cv.height;
  var L = 44 * dpr, B = 16 * dpr, Tp = 6 * dpr, R = 6 * dpr;
  ctx.clearRect(0, 0, w, h);
  ctx.font = (11 * dpr) + "px system-ui,sans-serif"; ctx.textBaseline = "middle"; ctx.textAlign = "right";
  var step = (max - min) > 200 ? 100 : ((max - min) > 100 ? 50 : 25);
  ctx.lineWidth = 1; ctx.strokeStyle = css("--line"); ctx.fillStyle = css("--mute");
  function yy(v){ return Tp + (1 - (v - min) / (max - min)) * (h - Tp - B); }
  for (var v = Math.ceil(min / step) * step; v <= max; v += step){
    ctx.beginPath(); ctx.moveTo(L, yy(v)); ctx.lineTo(w - R, yy(v)); ctx.stroke();
    ctx.fillText(v + unit, L - 4 * dpr, yy(v));
  }
  (lines || []).forEach(function(l){
    ctx.save(); ctx.setLineDash([5 * dpr, 5 * dpr]); ctx.strokeStyle = l.c; ctx.lineWidth = 1.5 * dpr;
    ctx.beginPath(); ctx.moveTo(L, yy(l.v)); ctx.lineTo(w - R, yy(l.v)); ctx.stroke(); ctx.restore();
  });
  ctx.textAlign = "center"; ctx.fillStyle = css("--mute");
  ctx.fillText("-10 s", L + 12 * dpr, h - 6 * dpr); ctx.fillText("sekarang", w - R - 26 * dpr, h - 6 * dpr);
  if (T.length < 2) return;
  var tn = T[T.length - 1];
  ctx.strokeStyle = color; ctx.lineWidth = 2 * dpr; ctx.lineJoin = "round"; ctx.beginPath();
  for (var i = 0; i < T.length; i++){
    var x = L + (T[i] - (tn - WINDOW_MS)) / WINDOW_MS * (w - L - R);
    var y = yy(Math.max(min, Math.min(max, ys[i])));
    if (i) ctx.lineTo(x, y); else ctx.moveTo(x, y);
  }
  ctx.stroke();
}

// ---------- tampilan teks ----------
function setT(id, v){ var el = $(id); if (el.textContent !== v) el.textContent = v; }
function d0(v){ var r = Math.round(v); return String(r === 0 ? 0 : r); }
function sec(ms){ return ms > 0 ? (ms / 1000).toFixed(1) + " s" : "--"; }
function banner(){
  var b = $("banner"), cls = "", msg = "";
  var now = performance.now();
  if (!connected){ cls = "bad"; msg = "Tidak terhubung ke ESP32. Pastikan HP/laptop tersambung ke WiFi \"ArmTilt\"."; }
  else if (!st.sf){ cls = "bad"; msg = "Sensor lengan bawah (0x69) tidak terdeteksi. Periksa kabel SDA/SCL, VCC, GND, dan pin AD0."; }
  else if (calCountdown > 0){ cls = "info"; msg = "Kalibrasi dimulai dalam " + calCountdown + " ... berdiri, lengan lurus menggantung, jangan bergerak."; }
  else if (st.cs === 1){ cls = "info"; msg = "Mengkalibrasi ... tahan lengan diam."; }
  else if (st.cs === 3){ cls = "warn"; msg = "Kalibrasi gagal karena lengan bergerak. Tekan Kalibrasi dan tahan diam."; }
  else if (!st.cd){ cls = "warn"; msg = "Belum dikalibrasi. Berdiri, lengan lurus menggantung, lalu tekan Kalibrasi."; }
  else if (!st.su){ cls = "warn"; msg = "Sensor lengan atas (0x68) tidak terdeteksi: mode satu sensor (lengan atas dianggap diam)."; }
  else if (now - lastGapAt < 3000){ cls = "warn"; msg = "Beberapa sampel terlewat karena koneksi lambat. Grafik tetap berjalan."; }
  b.className = cls; b.textContent = msg;
}
function render(){
  var e = E.length ? E[E.length - 1] : 0, u = U.length ? U[U.length - 1] : 0, w = W.length ? W[W.length - 1] : 0;
  var have = E.length > 0 && connected;
  setT("vAngle", have ? d0(e) : "--");
  setT("vUpper", have ? d0(u) : "--");
  setT("vOmega", have ? Math.round(w).toString() : "--");
  var pct = Math.max(0, Math.min(1, e / 150)) * 100;
  $("barFill").style.width = pct + "%";
  $("barFill").style.background = e >= st.hi ? css("--good") : (e >= st.lo ? css("--warn") : css("--accent"));
  $("barLo").style.left = (st.lo / 150 * 100) + "%"; $("barHi").style.left = (st.hi / 150 * 100) + "%";
  setT("vReps", String(st.rp)); setT("vState", STATE_TXT[st.rs] || "");
  setT("vRom", st.rp ? d0(st.rom / 10) + "°" : "--");
  setT("vAvg", st.rp ? d0(st.ar / 10) + "°" : "--");
  setT("vMinMax", st.cd ? d0(st.mn / 10) + "° / " + d0(st.mx / 10) + "°" : "--");
  setT("vTempo", st.rp ? sec(st.up) + " / " + sec(st.dn) : "--");
  setT("vPeak", st.rp ? st.pw + " °/s" : "--");
  setT("vThr", st.lo + "° / " + st.hi + "°");
  setT("tFs", String(st.fs));
  $("dConn").className = "dot" + (connected ? " on" : ""); setT("tConn", connected ? "terhubung" : "terputus");
  $("dU").className = "dot" + (st.su ? " on" : ""); $("dF").className = "dot" + (st.sf ? " on" : "");
  if (!thrDirty){ $("inLo").value = st.lo; $("inHi").value = st.hi; }
  $("btnCsv").disabled = !rows.length;
  setT("recInfo", rec ? rows.length + " baris" : (rows.length ? rows.length + " baris tersimpan" : ""));
  banner();
  drawArm();
  var wmax = 150; for (var i = 0; i < W.length; i++) wmax = Math.max(wmax, Math.abs(W[i]));
  wmax = Math.ceil(wmax / 50) * 50;
  drawChart($("cAngle"), E, -10, 160, [{v:st.lo, c:css("--warn")}, {v:st.hi, c:css("--good")}], css("--accent"), "°");
  drawChart($("cSpeed"), W, -wmax, wmax, [], css("--bad"), "");
  requestAnimationFrame(render);
}
render(); poll();
})();
</script>
</body>
</html>
)HTML";