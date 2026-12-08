"use strict";
// SPDX-FileCopyrightText: 2026 Matías Alejandro Blaiotta <contacto@matiasblaiotta.ar>
// SPDX-License-Identifier: AGPL-3.0-or-later
// CueDMX Remote: SPA táctil sin dependencias (funciona en LAN aislada). El navegador solo muestra el estado que difunde el
// motor y envía comandos; nada de lo que ocurre aquí participa del ciclo de 40 Hz.
const $ = id => document.getElementById(id);
window.addEventListener("error", e => { const t = document.getElementById("toast"); if (t) { t.textContent = "Error de la página: " + e.message; t.hidden = false; } });
const PAGE = 1000;
const clamp = (v, lo, hi) => Math.max(lo, Math.min(hi, v));
let ws = null, S = null, M = null, tries = 0;
const store = { get: (k, d) => { try { return localStorage.getItem("cuedmx." + k) || d; } catch { return d; } },
                set: (k, v) => { try { localStorage.setItem("cuedmx." + k, v); } catch { /* sin almacenamiento */ } } };

// ------------------------------------------------------------------ red
function send(cmd, quiet) {
  if (!ws || ws.readyState !== 1) { toast("Sin conexión"); return false; }
  ws.send(JSON.stringify(quiet ? { cmd, quiet: true } : { cmd }));
  if (!quiet) log("> " + cmd, "me");
  return true;
}
function op(name, fields) {
  if (!ws || ws.readyState !== 1) return false;
  ws.send(JSON.stringify(Object.assign({ op: name, quiet: true }, fields || {})));
  return true;
}
function connect() {
  ws = new WebSocket((location.protocol === "https:" ? "wss://" : "ws://") + location.host + "/ws");
  ws.onopen = () => { tries = 0; $("conn").classList.add("ok"); $("offline").hidden = true; };
  ws.onclose = () => {
    $("conn").classList.remove("ok"); $("offline").hidden = false;
    setTimeout(connect, Math.min(3000, 500 + 400 * tries++));
  };
  ws.onmessage = e => {
    let m; try { m = JSON.parse(e.data); } catch { return; }
    if (m.type === "status") onStatus(m);
    else if (m.type === "model") onModel(m);
    else if (m.type === "reply") {
      if (!m.ok) { toast(m.text || "Error"); log(m.text || "Error", "err"); }
      else if (m.text && !m.quiet) { log(m.text); }
    }
  };
}
// Envío con tope de frecuencia (faders y sliders): siempre se manda el último valor.
function throttled(fn, ms) {
  let pending = null, timer = null;
  return v => {
    pending = v;
    if (timer) return;
    timer = setTimeout(function fire() { timer = null; const x = pending; pending = null; if (x != null) { fn(x); timer = setTimeout(fire, ms); } }, 0);
  };
}
let toastTimer = null;
function toast(text) {
  const t = $("toast"); t.textContent = text; t.hidden = false;
  clearTimeout(toastTimer); toastTimer = setTimeout(() => { t.hidden = true; }, 3500);
}
function log(text, cls) {
  const d = document.createElement("div"); if (cls) d.className = cls; d.textContent = text;
  const l = $("log"); l.prepend(d); while (l.childNodes.length > 60) l.lastChild.remove();
}

// ------------------------------------------------------------------ ejecutores: números y datos
const isButton = id => id % PAGE > 100;
const pageOf = id => Math.floor(id / PAGE) + 1;
const labelOf = id => id % PAGE;
const idOf = (page, label) => (page - 1) * PAGE + label;
const refOf = id => (pageOf(id) > 1 ? pageOf(id) + "." : "") + labelOf(id);
const fmt = n => n == null ? "—" : String(+(+n).toFixed(3));
let execMap = new Map(), dyn = new Map();
function execInfo(id) {
  const e = execMap.get(id);
  if (e) return e;
  return { id, name: isButton(id) ? "Sin asignar" : "Exec " + refOf(id), cc: 0, free: true };
}
const dynOf = id => dyn.get(id) || [1, 0, 0, 0]; // nivel, estado, flash, efecto

// ------------------------------------------------------------------ vistas
const VIEWS = ["layout", "cues", "faders", "buttons", "masters", "cmds"];
let view = VIEWS.includes(location.hash.slice(1)) ? location.hash.slice(1) : store.get("view", "layout");
if (!VIEWS.includes(view)) view = "layout";
function showView(v) {
  view = v; store.set("view", v);
  document.querySelectorAll(".view").forEach(el => el.classList.toggle("on", el.id === "v-" + v));
  document.querySelectorAll("#tabs button").forEach(b => b.classList.toggle("on", b.dataset.view === v));
  if (v === "layout") { resizeCanvas(); relayout(); draw(); }
  if (v === "cues") scrollToCurrent(true);
  if (v === "faders") buildFaders();
  if (v === "buttons") buildButtons();
}
document.querySelectorAll("#tabs button").forEach(b => b.onclick = () => showView(b.dataset.view));

// ------------------------------------------------------------------ cabecera
function onStatus(s) {
  const first = !S; S = s;
  dyn = new Map(); for (const e of s.ex) dyn.set(e[0], [e[1], e[2], e[3], e[4]]);
  $("cue-num").textContent = fmt(s.cue && s.cue.number); $("cue-name").textContent = s.cue ? s.cue.name || " " : " ";
  $("next-num").textContent = fmt(s.next && s.next.number); $("next-name").textContent = s.next ? s.next.name || " " : " ";
  $("progress").style.width = (s.fading ? s.progress * 100 : (s.cue ? 100 : 0)) + "%";
  const d = $("dmx"), on = s.dmx.on;
  d.textContent = (on ? "DMX ON · " : "DMX OFF · ") + ({ artnet: "Art-Net", sacn: "sACN", both: "Art-Net+sACN" }[s.dmx.net] || s.dmx.net) + (s.dmx.usb ? " + USB" : "");
  d.className = "chip " + (on ? "ok" : "bad");
  $("execsel").textContent = "Ejec. " + (M && M.exec_name ? M.exec_name : s.exec);
  setBlackout(!!s.blackout);
  $("pause").classList.toggle("on", s.transport === "Paused");
  $("go").textContent = s.awaiting_restart ? "REINICIAR" : "GO";
  setTog("lay-hl", !!s.highlight);
  renderCuesState(); renderPlayables(); renderMasters(); renderLayoutControls(); if (first && view === "layout") draw(); else scheduleDraw();
  refreshCommandStates();
}
function onModel(m) {
  const cuesChanged = !M || JSON.stringify(m.cues) !== JSON.stringify(M.cues) || m.exec !== M.exec;
  const layChanged = !M || JSON.stringify([m.layouts, m.fixtures]) !== JSON.stringify([M.layouts, M.fixtures]);
  const pagesChanged = !M || JSON.stringify(m.pages) !== JSON.stringify(M.pages);
  M = m;
  $("show").textContent = (m.show || "Show sin guardar") + (m.dirty ? " *" : "");
  execMap = new Map(); for (const e of m.execs) execMap.set(e.id, e);
  if (layChanged) { buildLayoutModel(); if (view === "layout") draw(); }
  if (cuesChanged) buildCues();
  if (pagesChanged) { clampPages(); }
  if (view === "faders") buildFaders(); else faderDirty = true;
  if (view === "buttons") buildButtons(); else buttonDirty = true;
}
function setTog(id, on) { $(id).classList.toggle("on", on); }

// ------------------------------------------------------------------ Blackout protegido
let boMode = store.get("safe", "hold"), boTimer = null, boArm = 0, boStart = 0, boRaf = 0;
function setBlackout(active) {
  const b = $("bo"); b.classList.toggle("active", active);
  b.querySelector(".lbl").textContent = active ? "BLACKOUT ACTIVO · liberar" : (b.classList.contains("armed") ? "¿CONFIRMAR?" : "BLACKOUT");
}
function fireBlackout() { send("Blackout " + (S && S.blackout ? "Off" : "On"), true); }
(function () {
  const b = $("bo"), fill = b.querySelector(".fill");
  const reset = () => { cancelAnimationFrame(boRaf); fill.style.width = "0"; clearTimeout(boTimer); boTimer = null; };
  b.addEventListener("pointerdown", e => {
    e.preventDefault();
    if (S && S.blackout) { fireBlackout(); return; }          // soltar el blackout es seguro: inmediato
    if (boMode === "direct") { fireBlackout(); return; }
    if (boMode === "confirm") {
      if (Date.now() < boArm) { boArm = 0; b.classList.remove("armed"); fireBlackout(); }
      else { boArm = Date.now() + 3000; b.classList.add("armed"); setBlackout(false); setTimeout(() => { b.classList.remove("armed"); setBlackout(!!(S && S.blackout)); }, 3000); }
      return;
    }
    boStart = performance.now();                               // mantener pulsado 1 s
    const tick = () => { const p = Math.min(1, (performance.now() - boStart) / 1000); fill.style.width = p * 100 + "%"; if (p < 1) boRaf = requestAnimationFrame(tick); };
    tick(); boTimer = setTimeout(() => { reset(); fireBlackout(); if (navigator.vibrate) navigator.vibrate(60); }, 1000);
  });
  ["pointerup", "pointercancel", "pointerleave"].forEach(ev => b.addEventListener(ev, reset));
  b.addEventListener("contextmenu", e => e.preventDefault());
})();
$("safe").value = boMode;
$("safe").onchange = e => { boMode = e.target.value; store.set("safe", boMode); $("bo").classList.remove("armed"); };

// ------------------------------------------------------------------ Layout
const cv = $("lay"), ctx = cv.getContext("2d");
let nodes = [], cam = { x: 0, y: 0, k: 1 }, activeLayout = 0, multi = store.get("multi", "0") === "1", bbox = { x: 0, y: 0, w: 1, h: 1 };
let objs = [], liveFx = new Map(), gridCols = 0;
const COLORS = [["Rojo", "#ff2a2a"], ["Ámbar", "#ffb000"], ["Amarillo", "#ffe100"], ["Verde", "#22c55e"], ["Cian", "#06b6d4"], ["Azul", "#2563eb"],
                ["Lavanda", "#a78bfa"], ["Magenta", "#e11d9a"], ["Rosa", "#fb7185"], ["Cálido", "#ffc98a"], ["Blanco", "#ffffff"]];
$("swatches").innerHTML = "";
for (const [n, c] of COLORS) { const b = document.createElement("button"); b.textContent = n; b.style.background = c; b.onclick = () => send("Color " + c, true); $("swatches").appendChild(b); }
$("lay-color").onchange = e => send("Color " + e.target.value, true);
setTog("lay-multi", multi);
$("lay-multi").onclick = () => { multi = !multi; store.set("multi", multi ? "1" : "0"); setTog("lay-multi", multi); };
$("lay-all").onclick = () => send("Fixture All", true);
$("lay-none").onclick = () => op("deselect");
$("lay-hl").onclick = () => send("Highlight " + (S && S.highlight ? "Off" : "On"), true);
document.querySelectorAll("[data-at]").forEach(b => b.onclick = () => send("At " + b.dataset.at, true));
const sendDim = throttled(v => send("At " + v, true), 50);
let dimDrag = false;
$("lay-dim").oninput = e => { dimDrag = true; $("lay-dim-v").textContent = e.target.value + "%"; sendDim(+e.target.value); };
$("lay-dim").onchange = () => { dimDrag = false; };
$("lay-sel").onchange = e => { activeLayout = +e.target.value; buildLayoutModel(); fit(); };
$("lay-fit").onclick = () => { fit(); scheduleDraw(); };
$("lay-in").onclick = () => zoomAt(1.4, cv.clientWidth / 2, cv.clientHeight / 2);
$("lay-out").onclick = () => zoomAt(1 / 1.4, cv.clientWidth / 2, cv.clientHeight / 2);

function buildLayoutModel() {
  if (!M) return;
  const sel = $("lay-sel"); sel.innerHTML = "";
  M.layouts.forEach((l, i) => { const o = document.createElement("option"); o.value = i; o.textContent = l.name; sel.appendChild(o); });
  sel.hidden = M.layouts.length < 2;
  activeLayout = Math.min(activeLayout, M.layouts.length - 1); sel.value = activeLayout;
  const lay = M.layouts[activeLayout] || { pos: {}, objs: [], auto: true };
  const list = M.fixtures.slice().sort((a, b) => a.id - b.id);
  const unplaced = list.filter(f => !lay.pos[f.id]), placed = list.filter(f => lay.pos[f.id]);
  // Aparatos sin posición propia (layout automático): rejilla cuya proporción imita la del canvas, para aprovechar
  // todo el área en vez de un bloque cuadrado con huecos a los lados. Con aparatos ya ubicados, la rejilla va debajo.
  gridCols = autoCols(unplaced.length);
  let gx = 0, gy = 0, gs = 1;
  if (placed.length) {
    let x0 = Infinity, x1 = -Infinity, y1 = -Infinity;
    for (const f of placed) { const p = lay.pos[f.id]; x0 = Math.min(x0, p[0]); x1 = Math.max(x1, p[0]); y1 = Math.max(y1, p[1]); }
    gs = Math.max(0.06, (x1 - x0) / Math.max(1, gridCols - 1) || 0.1); gx = x0; gy = y1 + gs * 1.5;
  }
  nodes = [];
  list.forEach(f => {
    let p = lay.pos[f.id];
    if (!p) {
      if (!lay.auto) return;                                    // un layout manual solo muestra lo que tiene posición
      const i = unplaced.indexOf(f); p = [gx + (i % gridCols) * gs, gy + Math.floor(i / gridCols) * gs];
    }
    nodes.push({ id: f.id, name: f.name, x: p[0], y: p[1], cells: f.cells || 0 });
  });
  objs = lay.objs || [];
  computeBBox(); computeRooms(); if (!cam.fitted) fit(); scheduleDraw();
}
// Con un layout automático, al cambiar la proporción del canvas (girar el celular) la rejilla se rehace y se reencuadra.
function relayout() {
  if (!M || !nodes.length) return;
  const lay = M.layouts[activeLayout];
  const unplaced = lay && lay.auto ? M.fixtures.filter(f => !lay.pos[f.id]).length : 0;
  if (unplaced && autoCols(unplaced) !== gridCols) { buildLayoutModel(); fit(); return; }
  // Si el canvas cambió de tamaño (se mostró la pestaña, se giró el celular) y el operador no movió la cámara, se reencuadra.
  if (!cam.touched && (cam.fw !== cv.clientWidth || cam.fh !== cv.clientHeight)) fit();
}
function autoCols(count) {   // columnas de la rejilla para que su proporción se parezca a la del canvas
  const w = cv.clientWidth || 360, h = cv.clientHeight || 360;
  return Math.max(1, Math.min(Math.max(1, count), Math.round(Math.sqrt(count * w / h))));
}
function computeBBox() {
  let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
  for (const n of nodes) { x0 = Math.min(x0, n.x); y0 = Math.min(y0, n.y); x1 = Math.max(x1, n.x); y1 = Math.max(y1, n.y); }
  for (const o of objs) { x0 = Math.min(x0, o.x - o.w / 2); y0 = Math.min(y0, o.y - o.h / 2); x1 = Math.max(x1, o.x + o.w / 2); y1 = Math.max(y1, o.y + o.h / 2); }
  if (!isFinite(x0)) { x0 = 0; y0 = 0; x1 = 1; y1 = 1; }
  bbox = { x: x0, y: y0, w: Math.max(0.05, x1 - x0), h: Math.max(0.05, y1 - y0) };
}
function resizeCanvas() {
  const r = window.devicePixelRatio || 1, w = cv.clientWidth, h = cv.clientHeight;
  if (cv.width !== Math.round(w * r) || cv.height !== Math.round(h * r)) { cv.width = Math.round(w * r); cv.height = Math.round(h * r); }
  ctx.setTransform(r, 0, 0, r, 0, 0);
}
// Cámara: (x, y) = origen del mundo en píxeles; k = píxeles por unidad del mundo.
// Fit: el contenido ocupa el área útil del canvas. El margen es el radio máximo de un nodo (para que el círculo de los
// extremos no se corte) más un pequeño aire; abajo se reserva además una fila de texto (nombre del aparato).
const nodeRmax = (w, h) => clamp(Math.min(w, h) * 0.065, 12, 28);
function fit() {
  resizeCanvas();
  const w = cv.clientWidth, h = cv.clientHeight, m = nodeRmax(w, h) + 8, top = m, bottom = m + 12;
  const aw = Math.max(40, w - 2 * m), ah = Math.max(40, h - top - bottom);
  cam.k = clamp(Math.min(aw / bbox.w, ah / bbox.h), 0.5, 4000); cam.fitted = true; cam.touched = false; cam.fw = w; cam.fh = h;
  cam.x = m + aw / 2 - (bbox.x + bbox.w / 2) * cam.k; cam.y = top + ah / 2 - (bbox.y + bbox.h / 2) * cam.k;
}
const toScreen = (x, y) => [x * cam.k + cam.x, y * cam.k + cam.y];
function zoomAt(f, px, py) {
  const nk = clamp(cam.k * f, 0.5, 8000), r = nk / cam.k;
  cam.x = px - (px - cam.x) * r; cam.y = py - (py - cam.y) * r; cam.k = nk; cam.touched = true; scheduleDraw();
}
let raf = 0;
let lastDraw = 0;
function scheduleDraw() {   // como mucho ~25 imágenes por segundo; si ya pasó el intervalo se dibuja en el acto
  if (view !== "layout" || raf) return;
  const wait = Math.max(0, 40 - (performance.now() - lastDraw));
  if (wait === 0) draw(); else raf = setTimeout(() => { raf = 0; draw(); }, wait);
}
const selSet = () => new Set(S ? S.selection : []);
function cellGrid(n) { const c = Math.min(n, 12); return { c, r: Math.ceil(n / c) }; }
// Distancia mundial de cada aparato a su vecino más cercano (rejilla espacial: O(n)). Con ella, y la cámara, se sabe cuánto
// sitio tiene cada nodo en pantalla y se dimensionan círculos y etiquetas para que no se pisen.
function computeRooms() {
  const n = nodes.length; if (!n) return;
  const cell = Math.max(1e-4, Math.max(bbox.w, bbox.h) / Math.max(1, Math.ceil(Math.sqrt(n)))), grid = new Map(), keyOf = (i, j) => i + "," + j;
  for (const nd of nodes) { nd.ci = Math.floor(nd.x / cell); nd.cj = Math.floor(nd.y / cell); const k = keyOf(nd.ci, nd.cj); (grid.get(k) || grid.set(k, []).get(k)).push(nd); }
  for (const nd of nodes) {
    let best = Infinity;
    for (let di = -1; di <= 1; di++) for (let dj = -1; dj <= 1; dj++) {
      const list = grid.get(keyOf(nd.ci + di, nd.cj + dj)); if (!list) continue;
      for (const o of list) if (o !== nd) best = Math.min(best, Math.hypot(o.x - nd.x, o.y - nd.y));
    }
    nd.md = best === Infinity ? cell * 1.5 : best;   // sin vecino a la vista: al menos una celda de la rejilla
  }
}
// Radio, bloque de celdas y líneas de texto de cada nodo según el espacio real: el círculo nunca pasa del ~40 % de la
// distancia al vecino, y solo hay texto debajo si cabe entre ambos.
function sizeNodes() {
  const Rmax = nodeRmax(cv.clientWidth, cv.clientHeight);
  for (const n of nodes) {
    const room = (n.md || 1) * cam.k; n.room = room;
    if (!n.cells) { n.hw = n.hh = Math.max(4, Math.min(Rmax, room * 0.4)); }
    else {
      n.g = cellGrid(n.cells); n.cw = Math.max(4, Math.min(Rmax * 0.62, room * 0.8 / Math.max(n.g.c, n.g.r)));
      n.hw = n.g.c * n.cw / 2; n.hh = n.g.r * n.cw / 2;
    }
    n.lines = Math.max(0, Math.floor((room - 2 * n.hh - 4) / 12));   // filas de texto de 12 px que caben debajo sin tocar al vecino
    n.labelW = Math.max(0, room - 4);
  }
}
function nodeBox(n) {   // rectángulo en pantalla de un aparato (círculo o bloque de celdas); requiere sizeNodes()
  const [sx, sy] = toScreen(n.x, n.y);
  return { x: sx - n.hw, y: sy - n.hh, w: 2 * n.hw, h: 2 * n.hh, sx, sy, cw: n.cw, g: n.g };
}
function fitText(t, maxW) {   // elide con «…» para no pasar de maxW píxeles (el contexto ya tiene su fuente)
  if (maxW < 16 || !t) return "";
  if (ctx.measureText(t).width <= maxW) return t;
  let end = t.length; while (end > 1 && ctx.measureText(t.slice(0, end) + "…").width > maxW) end--;
  return end > 1 ? t.slice(0, end) + "…" : "";
}
function draw() {
  lastDraw = performance.now(); resizeCanvas();
  const w = cv.clientWidth, h = cv.clientHeight; ctx.clearRect(0, 0, w, h);
  // rejilla suave
  const step = Math.max(24, cam.k * 0.1); ctx.strokeStyle = "#11161d"; ctx.lineWidth = 1; ctx.beginPath();
  for (let x = ((cam.x % step) + step) % step; x < w; x += step) { ctx.moveTo(x, 0); ctx.lineTo(x, h); }
  for (let y = ((cam.y % step) + step) % step; y < h; y += step) { ctx.moveTo(0, y); ctx.lineTo(w, y); }
  ctx.stroke();
  ctx.font = "12px system-ui"; ctx.textAlign = "center"; ctx.textBaseline = "middle";
  for (const o of objs) {                                       // objetos del mapa
    const [sx, sy] = toScreen(o.x, o.y), ow = o.w * cam.k, oh = o.h * cam.k, col = o.c || "#968c64c8";
    const css = "#" + col.slice(1, 7), alpha = col.length >= 9 ? parseInt(col.slice(7, 9), 16) / 255 : 0.8;
    if (o.k === "rect") { ctx.globalAlpha = Math.min(0.3, alpha * 0.4); ctx.fillStyle = css; ctx.fillRect(sx - ow / 2, sy - oh / 2, ow, oh); ctx.globalAlpha = 0.9; ctx.strokeStyle = css; ctx.strokeRect(sx - ow / 2, sy - oh / 2, ow, oh); ctx.globalAlpha = 1; }
    else if (o.k === "group" || o.k === "preset") { const bw = Math.max(70, ow), bh = Math.max(34, oh); ctx.fillStyle = "#1b2430"; ctx.strokeStyle = o.k === "group" ? "#06b6d4" : "#e5a93c"; ctx.beginPath(); ctx.roundRect(sx - bw / 2, sy - bh / 2, bw, bh, 8); ctx.fill(); ctx.stroke(); }
    if (o.t) { ctx.fillStyle = "#c8ccd2"; ctx.fillText(o.t, sx, sy, Math.max(60, ow)); }
  }
  sizeNodes();
  const sel = selSet();
  for (const n of nodes) {
    const b = nodeBox(n), live = liveFx.get(n.id), R = n.hw;
    if (b.sx < -80 || b.sx > w + 80 || b.sy < -80 || b.sy > h + 80) continue;
    const fullSel = sel.has(n.id), ring = Math.min(4, Math.max(1.5, R * 0.18));
    if (!n.cells) {
      ctx.beginPath(); ctx.arc(b.sx, b.sy, R, 0, 7); ctx.fillStyle = "#0e1319"; ctx.fill();
      ctx.beginPath(); ctx.arc(b.sx, b.sy, Math.max(2, R - ring * 0.8), 0, 7); ctx.fillStyle = fillOf(live); ctx.fill();
      ctx.lineWidth = fullSel ? ring : 1.5; ctx.strokeStyle = fullSel ? "#38bdf8" : "#3a4350"; ctx.beginPath(); ctx.arc(b.sx, b.sy, R, 0, 7); ctx.stroke();
    } else {
      ctx.fillStyle = "#0e1319"; ctx.fillRect(b.x - 2, b.y - 2, b.w + 4, b.h + 4);
      const gap = n.cw > 8 ? 1 : 0.5;
      for (let k = 1; k <= n.cells; k++) {
        const i = k - 1, cx = b.x + (i % b.g.c) * b.cw, cy = b.y + Math.floor(i / b.g.c) * b.cw, c = live && live.cells && live.cells[i];
        ctx.fillStyle = cellFill(c); ctx.fillRect(cx + gap, cy + gap, b.cw - 2 * gap, b.cw - 2 * gap);
        if (sel.has(n.id + k * 1048576)) { ctx.lineWidth = Math.min(3, Math.max(1.5, b.cw * 0.2)); ctx.strokeStyle = "#38bdf8"; ctx.strokeRect(cx + gap, cy + gap, b.cw - 2 * gap, b.cw - 2 * gap); }
      }
      ctx.lineWidth = fullSel ? ring : 1.5; ctx.strokeStyle = fullSel ? "#38bdf8" : "#3a4350"; ctx.strokeRect(b.x - 2, b.y - 2, b.w + 4, b.h + 4);
    }
    // Texto legible sin zoom: dentro del círculo van el ID y, si cabe (R >= 14), también el %; debajo va el nombre (elidido con «…»)
    // solo si hay una fila libre hasta el vecino. El color del texto se adapta a la luminosidad del relleno.
    ctx.textAlign = "center"; ctx.textBaseline = "middle";
    const pct = live && live.intensity != null ? Math.round(live.intensity * 100) + "%" : "";
    const bright = lum(live) > 0.55, idColor = bright ? "#14100a" : "#f0b84a", pctColor = bright ? "#2a2418" : "#c8ccd2";
    if (!n.cells) {
      if (R >= 14 && pct) {
        ctx.fillStyle = idColor; ctx.font = "bold " + clamp(Math.round(R * 0.62), 9, 13) + "px system-ui"; ctx.fillText(String(n.id), b.sx, b.sy - R * 0.28, R * 1.6);
        ctx.fillStyle = pctColor; ctx.font = clamp(Math.round(R * 0.46), 8, 10) + "px system-ui"; ctx.fillText(pct, b.sx, b.sy + R * 0.42, R * 1.7);
      } else if (R >= 9) { ctx.fillStyle = idColor; ctx.font = "bold " + clamp(Math.round(R * 0.85), 8, 13) + "px system-ui"; ctx.fillText(String(n.id), b.sx, b.sy, R * 1.7); }
    } else if (n.lines >= 1) { ctx.fillStyle = "#f0b84a"; ctx.font = "bold 11px system-ui"; ctx.fillText(String(n.id), b.sx, b.y - 8, n.labelW); }
    const fs = clamp(Math.round(n.room / 8), 9, 11); ctx.font = fs + "px system-ui"; let y = b.y + b.h + 3 + fs * 0.65;
    if (n.lines >= 1) { const name = fitText(n.name, n.labelW); if (name) { ctx.fillStyle = "#8a919b"; ctx.fillText(name, b.sx, y); y += 12; } }
    if (n.cells && n.lines >= 2 && pct) { ctx.fillStyle = "#c8ccd2"; ctx.fillText(pct, b.sx, y); }
  }
}
function lum(live) {   // luminosidad (0..1) del relleno del nodo
  if (!live) return 0;
  if (live.color) return (0.299 * live.color[0] + 0.587 * live.color[1] + 0.114 * live.color[2]) / 255;
  return live.intensity * 0.8;
}
function fillOf(live) {
  if (!live) return "#161b22";
  if (live.color) return "rgb(" + live.color.join(",") + ")";
  const v = Math.round(255 * live.intensity); return "rgb(" + v + "," + Math.round(v * 0.82) + "," + Math.round(v * 0.55) + ")";
}
function cellFill(c) {
  if (!c) return "#161b22";
  if (c.length >= 4) return "rgb(" + c[1] + "," + c[2] + "," + c[3] + ")";
  const v = Math.round(255 * c[0]); return "rgb(" + v + "," + Math.round(v * 0.82) + "," + Math.round(v * 0.55) + ")";
}
// Entrada táctil: un dedo selecciona o desplaza; dos dedos hacen zoom y desplazamiento.
const ptrs = new Map(); let gest = null;
cv.addEventListener("pointerdown", e => {
  cv.setPointerCapture(e.pointerId); ptrs.set(e.pointerId, { x: e.offsetX, y: e.offsetY });
  gest = { moved: false, sx: e.offsetX, sy: e.offsetY, cx: cam.x, cy: cam.y, d: 0, k: cam.k, mx: 0, my: 0 };
  if (ptrs.size === 2) pinchInit();
});
function pinchInit() { const [a, b] = [...ptrs.values()]; gest.d = Math.hypot(a.x - b.x, a.y - b.y) || 1; gest.k = cam.k; gest.mx = (a.x + b.x) / 2; gest.my = (a.y + b.y) / 2; gest.cx = cam.x; gest.cy = cam.y; gest.moved = true; }
cv.addEventListener("pointermove", e => {
  if (!ptrs.has(e.pointerId)) return; ptrs.set(e.pointerId, { x: e.offsetX, y: e.offsetY });
  if (ptrs.size >= 2) {
    const [a, b] = [...ptrs.values()], d = Math.hypot(a.x - b.x, a.y - b.y) || 1, mx = (a.x + b.x) / 2, my = (a.y + b.y) / 2;
    const nk = clamp(gest.k * d / gest.d, 0.5, 8000), r = nk / gest.k;
    cam.k = nk; cam.x = mx - (gest.mx - gest.cx) * r; cam.y = my - (gest.my - gest.cy) * r; cam.touched = true; scheduleDraw(); return;
  }
  const dx = e.offsetX - gest.sx, dy = e.offsetY - gest.sy;
  if (!gest.moved && Math.hypot(dx, dy) > 8) gest.moved = true;
  if (gest.moved) { cam.x = gest.cx + dx; cam.y = gest.cy + dy; cam.touched = true; scheduleDraw(); }
});
function endPtr(e) {
  const wasTap = gest && !gest.moved && ptrs.size === 1; ptrs.delete(e.pointerId);
  if (wasTap) tapAt(e.offsetX, e.offsetY);
  if (ptrs.size === 1) { const p = [...ptrs.values()][0]; gest = { moved: true, sx: p.x, sy: p.y, cx: cam.x, cy: cam.y }; }
}
cv.addEventListener("pointerup", endPtr); cv.addEventListener("pointercancel", e => { ptrs.delete(e.pointerId); gest = null; });
cv.addEventListener("wheel", e => { e.preventDefault(); zoomAt(e.deltaY < 0 ? 1.15 : 1 / 1.15, e.offsetX, e.offsetY); }, { passive: false });
function tapAt(px, py) {
  for (const o of objs) {                                       // botones de grupo / preset del mapa
    if (o.k !== "group" && o.k !== "preset") continue;
    const [sx, sy] = toScreen(o.x, o.y), bw = Math.max(70, o.w * cam.k), bh = Math.max(34, o.h * cam.k);
    if (Math.abs(px - sx) <= bw / 2 && Math.abs(py - sy) <= bh / 2) {
      if (o.k === "group" && o.f && o.f.length) send("Fixture " + o.f.join(" + "), true); else if (o.k === "preset") send("P" + o.p, true);
      return;
    }
  }
  let best = null, bestD = 1e9;
  sizeNodes();
  for (const n of nodes) {
    const b = nodeBox(n), d = Math.hypot(px - b.sx, py - b.sy);
    // Zona táctil mínima de ~18 px aunque el círculo se dibuje pequeño; entre varios candidatos gana el centro más cercano.
    const inside = n.cells ? px >= b.x - 6 && px <= b.x + b.w + 6 && py >= b.y - 6 && py <= b.y + b.h + 6 : d <= Math.max(n.hw, 18);
    if (inside && d < bestD) { bestD = d; best = { n, b }; }
  }
  if (!best) { if (!multi) op("deselect"); return; }
  let target = best.n.id;
  if (best.n.cells) {                                           // dentro de un bloque: celda; sobre el borde: aparato entero
    const b = best.b, cx = px - b.x, cy = py - b.y;
    if (cx >= 0 && cy >= 0 && cx < b.w && cy < b.h) { const col = Math.floor(cx / b.cw), row = Math.floor(cy / b.cw), k = row * b.g.c + col + 1; if (k <= best.n.cells) target = best.n.id + "." + k; }
  }
  selectTarget(target);
}
const tgtKey = t => { const s = String(t), i = s.indexOf("."); return i < 0 ? +s : +s.slice(0, i) + (+s.slice(i + 1)) * 1048576; };
const tgtText = t => { const f = t & 0xFFFFF, i = Math.floor(t / 1048576); return i ? f + "." + i : String(f); };
function selectTarget(t) {
  const key = tgtKey(t), cur = S ? S.selection.slice() : [], at = cur.indexOf(key);
  if (!multi) { send("Fixture " + t, true); return; }
  if (at >= 0) cur.splice(at, 1); else cur.push(key);
  if (!cur.length) op("deselect"); else send("Fixture " + cur.map(tgtText).join(" + "), true);
}
function renderLayoutControls() {
  liveFx = new Map(); for (const f of S.fixtures) liveFx.set(f.id, f);
  const n = S.selection.length;
  const ids = [...new Set(S.selection.map(t => t & 0xFFFFF))];
  $("lay-info").textContent = n ? (n === 1 ? "sel: " + tgtText(S.selection[0]) : n + " seleccionados") : "sin selección";
  if (!dimDrag) {
    const first = ids.length ? liveFx.get(ids[0]) : null, v = first ? Math.round(first.intensity * 100) : 0;
    $("lay-dim").value = v; $("lay-dim-v").textContent = v + "%";
  }
}

// ------------------------------------------------------------------ Lista de cues
let picked = null, lastScroll = 0;
const timesOf = c => "↑" + fmt(c.fi) + " ↓" + fmt(c.fo) + (c.d ? " ⏱" + fmt(c.d) : "") + (c.tr !== "Go" ? " · " + (c.tr === "Time" ? "Tiempo " + fmt(c.tt) + "s" : "Seguir") : "");
function buildCues() {
  const box = $("cuelist"); box.innerHTML = "";
  for (const c of M.cues) {
    const r = document.createElement("div"); r.className = "cr"; r.dataset.n = c.n;
    const nt = c.notes ? '<div class="nt"></div>' : "";
    r.innerHTML = '<b></b><span class="nm"></span><span class="tm"></span>' + nt;
    r.querySelector("b").textContent = fmt(c.n); r.querySelector(".nm").textContent = c.name || "";
    r.querySelector(".tm").textContent = timesOf(c); if (c.notes) r.querySelector(".nt").textContent = "📝 " + c.notes;
    r.onclick = () => { picked = c.n; renderCuesState(); };
    box.appendChild(r);
  }
  if (picked != null && !M.cues.some(c => c.n === picked)) picked = null;
  renderCuesState();
}
function renderCuesState() {
  if (!M || !S) return;
  const cur = S.cue ? S.cue.number : null, nxt = S.next ? S.next.number : null;
  let curRow = null;
  for (const r of $("cuelist").children) {
    const n = +r.dataset.n, isCur = n === cur, isNxt = n === nxt;
    r.classList.toggle("cur", isCur); r.classList.toggle("nxt", isNxt); r.classList.toggle("pick", n === picked);
    const nm = r.querySelector(".nm"); let tag = nm.querySelector(".badge");
    if (isCur || isNxt) { if (!tag) { tag = document.createElement("span"); nm.appendChild(tag); } tag.className = "badge " + (isCur ? "c" : "n"); tag.textContent = isCur ? "ACTUAL" : "PRÓXIMO"; }
    else if (tag) tag.remove();
    if (isCur) curRow = r;
  }
  const cue = M.cues.find(c => c.n === cur), pr = cue && cue.pr;
  $("prompt").hidden = !pr; $("prompt").textContent = pr ? "Pie técnico: " + pr : "";
  $("goto").disabled = picked == null; $("goto").textContent = picked == null ? "IR A CUE" : "IR A " + fmt(picked);
  $("goto-hint").hidden = picked != null;
  if (curRow && curRow.dataset.n !== renderCuesState.last) { renderCuesState.last = curRow.dataset.n; scrollToCurrent(false); }
}
function scrollToCurrent(force) {
  if (!force && Date.now() - lastScroll < 4000) return;           // no pelear con el dedo del operador
  const r = document.querySelector("#cuelist .cr.cur"); if (r) r.scrollIntoView({ block: "center", behavior: force ? "auto" : "smooth" });
}
$("v-cues").addEventListener("scroll", () => { lastScroll = Date.now(); }, { passive: true });
$("go").onclick = () => send("Go", true); $("pause").onclick = () => send("Pause", true); $("back").onclick = () => send("Back", true);
$("goto").onclick = () => { if (picked != null) send("Goto Cue " + picked, true); };

// ------------------------------------------------------------------ Faders y botones (páginas y bloques)
let fpage = 1, fbank = 0, bpage = 1, bblock = 1, bbank = 0, faderDirty = true, buttonDirty = true;
const pageCount = () => (M && M.pages.length) || 1;
const blockCount = p => (M && M.pages[p - 1]) || 2;
function clampPages() { fpage = Math.min(fpage, pageCount()); bpage = Math.min(bpage, pageCount()); bblock = Math.min(bblock, blockCount(bpage)); }
// Faders por pantalla según el ancho REAL del contenedor: cada tarjeta necesita ~96 px para que FLASH, GO y OFF entren completos;
// con menos ancho se muestran menos columnas y se pagina (nunca hay una tarjeta cortada contra el borde).
function perBank() {
  const el = $("v-faders"), cs = getComputedStyle(el);
  const avail = el.clientWidth ? el.clientWidth - parseFloat(cs.paddingLeft) - parseFloat(cs.paddingRight) : window.innerWidth - 24;
  return clamp(Math.floor((avail + 8) / (96 + 8)), 2, 8);
}
let lastPerBank = 0, firstFader = 1;
function navBar(box, page, setPage, extra) {
  box.innerHTML = "";
  const mk = (txt, fn, dis) => { const b = document.createElement("button"); b.type = "button"; b.textContent = txt; b.disabled = !!dis; b.onclick = fn; box.appendChild(b); return b; };
  mk("◀", () => setPage(page - 1), page <= 1);
  const l = document.createElement("span"); l.className = "lab"; l.textContent = "Página " + page + " / " + pageCount(); box.appendChild(l);
  mk("▶", () => setPage(page + 1), page >= pageCount());
  extra(mk);
}
const pfx = p => (p > 1 ? p + "." : "");
function buildFaders() {
  faderDirty = false; if (!M) return; clampPages();
  const n = perBank(), banks = Math.ceil(99 / n);
  if (lastPerBank && n !== lastPerBank) fbank = Math.floor((firstFader - 1) / n);   // al girar la pantalla se conserva el primer fader visible
  lastPerBank = n; fbank = clamp(fbank, 0, banks - 1); firstFader = fbank * n + 1;
  $("faders").style.setProperty("--n", n);
  navBar($("fd-nav"), fpage, p => { fpage = p; fbank = 0; buildFaders(); }, mk => {
    mk("◀", () => { fbank--; buildFaders(); }, fbank <= 0).title = "Faders anteriores";
    const l = document.createElement("span"); l.className = "lab";
    l.textContent = pfx(fpage) + (fbank * n + 1) + ".." + pfx(fpage) + Math.min(99, fbank * n + n); $("fd-nav").appendChild(l);
    mk("▶", () => { fbank++; buildFaders(); }, fbank >= banks - 1).title = "Faders siguientes";
  });
  const box = $("faders"); box.innerHTML = "";
  for (let l = fbank * n + 1; l <= Math.min(99, fbank * n + n); l++) {
    const id = idOf(fpage, l), el = document.createElement("div"); el.className = "fd"; el.dataset.id = id;
    el.innerHTML = '<div class="stripe"></div><div class="hd"><b></b> <span class="nmx"></span></div><div class="sub"></div><div class="trk"><div class="lvl"></div><div class="cap"></div></div><div class="pc"></div><button class="fl" type="button">FLASH</button><div class="two"><button class="go" type="button">GO</button><button class="of" type="button">OFF</button></div>';
    box.appendChild(el); wireFader(el, id);
  }
  renderPlayables();
}
function wireFader(el, id) {
  const trk = el.querySelector(".trk"), send_ = throttled(v => op("fader", { exec: id, v }), 40);
  let drag = false;
  const set = e => { const r = trk.getBoundingClientRect(), v = Math.max(0, Math.min(1, 1 - (e.clientY - r.top) / r.height)); send_(Math.round(v * 100) / 100); paintFader(el, id, v); };
  trk.addEventListener("pointerdown", e => { drag = true; el.dataset.drag = "1"; trk.setPointerCapture(e.pointerId); set(e); });
  trk.addEventListener("pointermove", e => { if (drag) set(e); });
  const end = () => { drag = false; delete el.dataset.drag; };
  trk.addEventListener("pointerup", end); trk.addEventListener("pointercancel", end);
  const fl = el.querySelector(".fl");
  fl.addEventListener("pointerdown", e => { e.preventDefault(); fl.setPointerCapture(e.pointerId); op("flash", { exec: id, down: true }); });
  const up = () => op("flash", { exec: id, down: false }); fl.addEventListener("pointerup", up); fl.addEventListener("pointercancel", up);
  el.querySelector(".go").onclick = () => send("Go Exec " + refOf(id), true);
  el.querySelector(".of").onclick = () => send("Off Exec " + refOf(id), true);
}
function paintFader(el, id, level) {
  el.querySelector(".lvl").style.height = level * 100 + "%";
  el.querySelector(".cap").style.top = (1 - level) * 100 + "%";
  el.querySelector(".pc").textContent = Math.round(level * 100) + "%";
}
function buildButtons() {
  buttonDirty = false; if (!M) return; clampPages();
  navBar($("bt-nav"), bpage, p => { bpage = p; bblock = 1; buildButtons(); }, mk => {
    const l = document.createElement("span"); l.className = "lab"; l.textContent = "Bloque"; $("bt-nav").appendChild(l);
    for (let b = 1; b <= blockCount(bpage); b++) { const x = mk(pfx(bpage) + b + "01..", () => { bblock = b; buildButtons(); }); x.textContent = b + "01–" + b + "99"; if (b === bblock) x.classList.add("on"); }
  });
  const box = $("btns"); box.innerHTML = "";
  for (let i = 1; i <= 99; i++) {
    const id = idOf(bpage, bblock * 100 + i), el = document.createElement("button"); el.type = "button"; el.className = "bt"; el.dataset.id = id;
    el.innerHTML = '<span class="stripe"></span><b></b><span class="nm"></span><span class="md"></span>'; box.appendChild(el);
    el.addEventListener("pointerdown", e => { e.preventDefault(); el.setPointerCapture(e.pointerId); op("press", { exec: id, down: true }); });
    const up = () => op("press", { exec: id, down: false }); el.addEventListener("pointerup", up); el.addEventListener("pointercancel", up);
    el.addEventListener("contextmenu", e => e.preventDefault());
  }
  renderPlayables();
}
function renderPlayables() {
  if (!M || !S) return;
  for (const el of document.querySelectorAll("#faders .fd")) {
    const id = +el.dataset.id, e = execInfo(id), d = dynOf(id);
    el.classList.toggle("run", d[1] === 1); el.querySelector(".fl").classList.toggle("on", !!d[2]);
    el.querySelector("b").textContent = refOf(id); el.querySelector(".nmx").textContent = e.name;
    el.querySelector(".sub").textContent = e.mode && e.mode !== "Playback" ? e.mode : (e.cc ? e.cc + " cue" + (e.cc > 1 ? "s" : "") : "vacío");
    el.querySelector(".stripe").style.background = e.col ? "#" + e.col.slice(1, 7) : "";
    if (!el.dataset.drag) paintFader(el, id, d[0]);
  }
  for (const el of document.querySelectorAll("#btns .bt")) {
    const id = +el.dataset.id, e = execInfo(id), d = dynOf(id);
    el.classList.toggle("run", d[1] !== 0 || !!d[3]); el.classList.toggle("free", !!e.free);
    el.querySelector("b").textContent = refOf(id); el.querySelector(".nm").textContent = e.fx ? "FX " + e.fx : e.name;
    const tgt = e.bt === "Cue" ? " → Cue " + fmt(e.bc) : e.bt === "Macro" ? " → Macro" : "";
    el.querySelector(".md").textContent = (e.bm || "Toggle") + tgt;
    el.querySelector(".stripe").style.background = e.col ? "#" + e.col.slice(1, 7) : "";
  }
}
window.addEventListener("resize", () => { if (view === "faders" && perBank() !== lastPerBank) buildFaders(); if (view === "layout") { resizeCanvas(); relayout(); scheduleDraw(); } });

// ------------------------------------------------------------------ Masters (con bloqueo anti-toque)
let unlockUntil = 0;
function setLocked(l) { document.body.classList.toggle("locked", l); $("lock").classList.toggle("on", !l); $("lock").textContent = l ? "🔒 Bloqueado · tocar para desbloquear" : "🔓 Desbloqueado · tocar para bloquear"; if (l) $("lock-left").textContent = ""; }
setLocked(true);
$("lock").onclick = () => { if (document.body.classList.contains("locked")) { unlockUntil = Date.now() + 20000; setLocked(false); } else { unlockUntil = 0; setLocked(true); } };
document.addEventListener("pointerdown", e => { if (unlockUntil && e.target.closest && e.target.closest("#v-masters")) unlockUntil = Date.now() + 20000; }, true);
setInterval(() => {
  if (!unlockUntil) return; const left = unlockUntil - Date.now();
  if (left <= 0) { unlockUntil = 0; setLocked(true); } else $("lock-left").textContent = "se bloquea en " + Math.ceil(left / 1000) + " s";
}, 500);
const sendGM = throttled(v => send("GrandMaster At " + v, true), 50);
let gmDrag = false;
$("gm").oninput = e => { gmDrag = true; $("gm-v").textContent = e.target.value + "%"; sendGM(+e.target.value); };
$("gm").onchange = () => { gmDrag = false; };
function timeMaster(slider, on, val, cmd) {
  const s = $(slider), b = $(on), sendT = throttled(v => send(cmd + " " + v, true), 80);
  let drag = false;
  s.oninput = () => { drag = true; $(slider + "-v").textContent = (s.value / 10).toFixed(1) + " s"; sendT((s.value / 10).toFixed(1)); };
  s.onchange = () => { drag = false; };
  b.onclick = () => { const active = b.classList.contains("on"); send(active ? cmd + " Off" : cmd + " " + (s.value / 10).toFixed(1), true); };
  return st => { const [en, sec] = st; b.classList.toggle("on", en); b.textContent = en ? "ACTIVO" : "MANUAL"; if (!drag) { s.value = Math.round(sec * 10); $(slider + "-v").textContent = (+sec).toFixed(1) + " s"; } };
}
const paintPT = timeMaster("pt", "pt-on", 0, "ProgramTime"), paintET = timeMaster("et", "et-on", 0, "ExecTime");
const bpmSenders = [0, 1, 2, 3].map(n => throttled(v => op("bpm", { n, v }), 80));
(function buildSpeeds() {
  const box = $("speeds");
  for (let n = 0; n < 4; n++) {
    const r = document.createElement("div"); r.className = "sp"; r.dataset.n = n;
    r.innerHTML = '<span class="dim">V' + (n + 1) + '</span><input type="range" min="20" max="240" value="120" data-m><span class="v">120 BPM</span><button type="button" data-m>TAP</button>';
    const rg = r.querySelector("input");
    rg.oninput = () => { rg.dataset.drag = "1"; r.querySelector(".v").textContent = rg.value + " BPM"; bpmSenders[n](+rg.value); };
    rg.onchange = () => { delete rg.dataset.drag; };
    r.querySelector("button").onclick = () => op("tap", { n });
    box.appendChild(r);
  }
})();
function renderMasters() {
  const m = S.masters;
  if (!gmDrag) { $("gm").value = Math.round(S.grand_master * 100); $("gm-v").textContent = Math.round(S.grand_master * 100) + "%"; }
  paintPT(m.prog_time); paintET(m.exec_time);
  $("rate-info").textContent = "Rate Master: " + (+m.rate).toFixed(2) + "×";
  document.querySelectorAll("#speeds .sp").forEach(r => {
    const n = +r.dataset.n, rg = r.querySelector("input");
    if (!rg.dataset.drag) { rg.value = Math.round(m.bpm[n]); r.querySelector(".v").textContent = Math.round(m.bpm[n]) + " BPM"; }
  });
}
$("allstop").onclick = () => { if (confirm("ALL STOP: detener todos los ejecutores y efectos. ¿Continuar?")) op("allstop"); };

// ------------------------------------------------------------------ Botones de comandos
const GROUPS = {
  "g-sel": [["Todo", "Fixture All"], ["Limpiar", () => op("deselect")], ["Prev", () => stepSel(-1)], ["Next", () => stepSel(1)], ["Impar", "Odd"], ["Par", "Even"]],
  "g-int": [["At Full", "At Full"], ["At 50%", "At 50"], ["At 0", "At 0"],
            ["Highlight", () => send("Highlight " + (S && S.highlight ? "Off" : "On"), true), "hl"], ["Blind / Ciego", () => send("Blind " + (S && S.blind ? "Off" : "On"), true), "blind"],
            ["Park", "Park"], ["Unpark", "Unpark"], ["Stomp", "Stomp All", null, "warn"]]
};
for (const [gid, list] of Object.entries(GROUPS)) {
  for (const [label, action, key, cls] of list) {
    const b = document.createElement("button"); b.type = "button"; b.textContent = label; if (cls) b.className = cls; if (key) b.dataset.state = key;
    b.onclick = typeof action === "string" ? () => send(action, true) : action; $(gid).appendChild(b);
  }
}
function refreshCommandStates() {
  document.querySelectorAll("#g-int [data-state]").forEach(b => b.classList.toggle("act", b.dataset.state === "hl" ? !!S.highlight : !!S.blind));
}
function stepSel(dir) {
  if (!M || !M.fixtures.length) return;
  const ids = M.fixtures.map(f => f.id).sort((a, b) => a - b), cur = S && S.selection.length ? S.selection[S.selection.length - 1] & 0xFFFFF : null;
  let i = cur == null ? (dir > 0 ? 0 : ids.length - 1) : ids.indexOf(cur) + dir;
  if (i < 0) i = ids.length - 1; if (i >= ids.length) i = 0;
  send("Fixture " + ids[i], true);
}
$("cmd-form").onsubmit = e => { e.preventDefault(); const c = $("cmd").value.trim(); if (c) { send(c); $("cmd").value = ""; } };
let entry = "";
const showEntry = () => { $("entry-text").textContent = "Fixture " + entry + (entry ? "" : "_"); };
for (const [t, v, cls] of [["7", "7"], ["8", "8"], ["9", "9"], ["THRU", " Thru ", "op"], ["4", "4"], ["5", "5"], ["6", "6"], ["+", " + ", "op"], ["1", "1"], ["2", "2"], ["3", "3"], ["−", " - ", "op"],
                          ["CLR", null, "op"], ["0", "0"], ["⌫", null, "op"], ["ENTER", null, "on"]]) {
  const b = document.createElement("button"); b.type = "button"; b.textContent = t; if (cls) b.className = cls;
  b.onclick = () => {
    if (v != null) entry += v; else if (t === "CLR") entry = ""; else if (t === "⌫") entry = entry.replace(/( Thru | \+ | - |.)$/, "");
    else if (entry.trim()) { send("Fixture " + entry.trim(), true); entry = ""; }
    showEntry();
  };
  $("keys").appendChild(b);
}
showEntry();

showView(view); connect();
