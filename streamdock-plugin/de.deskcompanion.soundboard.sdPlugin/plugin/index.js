/*
 * Desk Companion Soundboard – Plugin für die Stream-Dock-Software (Ajazz/MiraBox, Elgato-kompatibles SDK).
 *
 * Vier Aktionen:
 *  - „Clip aufnehmen“: die Bridge hält die letzten Sekunden PC-Ton fest, das Desk-Companion-Display öffnet
 *    den Schnitt-Editor.
 *  - „Sound-Platz“: freie Plätze holen sich neue Sounds von selbst (der erste sichtbare freie Platz, sortiert
 *    nach Zeile/Spalte). Drücken spielt ab (nochmal drücken stoppt), 2 s halten entfernt den Sound.
 *  - „Musik ins Mikro“: schaltet ein, dass die anderen die Musik aus dem YouTube-Music-Fenster über dein
 *    Mikrofon hören (startet das Fenster bei Bedarf). 2 s halten öffnet nur das Fenster.
 *  - „Text mit Datum“: schreibt einen festen Text ins aktive Fenster, {datum} wird zum heutigen Datum. Bild und
 *    Titel bleiben so, wie sie in Stream Dock eingestellt sind (das Plugin setzt hier keine Bilder).
 *
 * Alles läuft über die Bridge (http://127.0.0.1:8080/api/plugin/*) mit dem Schlüssel aus token.js.
 */
/* global DC_TOKEN, DC_PORT */
"use strict";

const BASE = "http://127.0.0.1:" + (typeof DC_PORT !== "undefined" ? DC_PORT : 8080);
const TOKEN = typeof DC_TOKEN !== "undefined" ? DC_TOKEN : "";
const A_CAPTURE = "de.deskcompanion.soundboard.capture";
const A_SLOT = "de.deskcompanion.soundboard.slot";
const A_MUSIC = "de.deskcompanion.soundboard.music";
const A_TEXT = "de.deskcompanion.soundboard.text";
const LONG_MS = 2000;
const ACCENT = "#D97757";

let ws = null;
const slots = {};      // context -> {settings, coords, device, downAt, drawn}
const captures = {};   // context -> {downAt}
const musics = {};     // context -> {downAt, drawn}
const texts = {};      // context -> settings der Taste „Text mit Datum“
let music = null;      // Status „Musik ins Mikro“ von der Bridge
let sounds = {};       // id -> sound von der Bridge
let online = false;
let busy = false;
let lastRev = -1;

// ------------------------------------------------------------------ Stream Dock
function send(obj) {
  if (ws && ws.readyState === 1) ws.send(JSON.stringify(obj));
}
function setTitle(ctx, title) {
  send({ event: "setTitle", context: ctx, payload: { title: String(title || ""), target: 0 } });
}
function setImage(ctx, dataUrl) {
  send({ event: "setImage", context: ctx, payload: { image: dataUrl, target: 0 } });
}
function setSettings(ctx, settings) {
  send({ event: "setSettings", context: ctx, payload: settings });
}
function showOk(ctx) { send({ event: "showOk", context: ctx }); }
function showAlert(ctx) { send({ event: "showAlert", context: ctx }); }

// ---------------------------------------------------------------------- Bridge
async function api(path, body) {
  const opt = { method: body === undefined ? "GET" : "POST", headers: { "X-DC-Token": TOKEN } };
  if (body !== undefined) {
    opt.headers["Content-Type"] = "application/json";
    opt.body = JSON.stringify(body);
  }
  const r = await fetch(BASE + path, opt);
  return r.json();
}

// ---------------------------------------------------------------------- Bilder
function canvas() {
  const c = document.createElement("canvas");
  c.width = c.height = 144;
  return c;
}
function roundRect(g, x, y, w, h, r) {
  g.beginPath();
  g.moveTo(x + r, y);
  g.arcTo(x + w, y, x + w, y + h, r);
  g.arcTo(x + w, y + h, x, y + h, r);
  g.arcTo(x, y + h, x, y, r);
  g.arcTo(x, y, x + w, y, r);
  g.closePath();
}
// Emoji-Bilder der Sounds (von der Bridge gerendert, damit Taste und Handy dasselbe zeigen)
const icons = {};      // "id:emoji" -> Image (geladen) | "loading" | "none"
function iconFor(s) {
  if (!s || !s.icon) return null;
  const key = s.id + ":" + s.icon;
  const cur = icons[key];
  if (cur && cur !== "loading" && cur !== "none") return cur;
  if (!cur) {
    icons[key] = "loading";
    api("/api/plugin/icon", { id: s.id }).then((r) => {
      if (!r.ok || !r.png) { icons[key] = "none"; return; }
      const im = new Image();
      im.onload = () => {
        icons[key] = im;
        for (const ctx in slots) { slots[ctx].drawn = null; renderSlot(ctx); }
      };
      im.onerror = () => { icons[key] = "none"; };
      im.src = "data:image/png;base64," + r.png;
    }).catch(() => { delete icons[key]; });
  }
  return null;
}
// Titel auf zwei Zeilen verteilen (die Taste zeigt ~10 Zeichen pro Zeile)
function wrapTitle(t) {
  t = String(t || "");
  if (t.length <= 10 || t.indexOf(" ") < 0) return t;
  const words = t.split(" ");
  let a = "", i = 0;
  while (i < words.length && (a + " " + words[i]).trim().length <= Math.max(10, Math.ceil(t.length / 2))) {
    a = (a + " " + words[i]).trim();
    i++;
  }
  if (!a) { a = words[0]; i = 1; }
  const b = words.slice(i).join(" ");
  return b ? a + String.fromCharCode(10) + b : a;
}
function imgSound(s, playing) {
  const c = canvas(), g = c.getContext("2d");
  g.fillStyle = playing ? "#3a1d12" : "#111";
  g.fillRect(0, 0, 144, 144);
  const im = iconFor(s);
  if (im) {
    g.drawImage(im, 24, 2, 96, 96);
    if (playing) { g.fillStyle = "#fff"; g.fillRect(118, 10, 16, 16); }
    return c.toDataURL("image/png");
  }
  const peaks = (s && s.peaks) || [];
  const n = Math.max(1, peaks.length), bw = 112 / n, mid = 60;
  g.fillStyle = playing ? "#ffb08f" : ACCENT;
  for (let i = 0; i < peaks.length; i++) {
    const h = Math.max(2, (peaks[i] / 100) * 40);
    g.fillRect(16 + i * bw + bw * 0.15, mid - h, Math.max(1, bw * 0.7), h * 2);
  }
  if (playing) {   // Stop-Symbol
    g.fillStyle = "#fff";
    g.fillRect(118, 10, 16, 16);
  }
  return c.toDataURL("image/png");
}
function imgEmpty() {
  const c = canvas(), g = c.getContext("2d");
  g.fillStyle = "#0b0b0b";
  g.fillRect(0, 0, 144, 144);
  g.setLineDash([8, 7]);
  g.strokeStyle = "#444";
  g.lineWidth = 3;
  roundRect(g, 18, 18, 108, 108, 18);
  g.stroke();
  g.setLineDash([]);
  g.strokeStyle = "#666";
  g.lineWidth = 5;
  g.beginPath();
  g.moveTo(72, 52); g.lineTo(72, 92); g.moveTo(52, 72); g.lineTo(92, 72);
  g.stroke();
  return c.toDataURL("image/png");
}
function imgCapture(state) {
  const c = canvas(), g = c.getContext("2d");
  g.fillStyle = "#111";
  g.fillRect(0, 0, 144, 144);
  const col = state === "off" ? "#555" : state === "busy" ? "#ffb08f" : "#e5484d";
  g.fillStyle = col;
  g.beginPath(); g.arc(72, 58, 26, 0, Math.PI * 2); g.fill();
  g.strokeStyle = col; g.lineWidth = 4;
  g.beginPath(); g.arc(72, 58, 36, -0.9, 0.9); g.stroke();
  g.beginPath(); g.arc(72, 58, 36, Math.PI - 0.9, Math.PI + 0.9); g.stroke();
  g.fillStyle = state === "off" ? "#777" : "#eee";
  g.font = "bold 22px sans-serif";
  g.textAlign = "center";
  g.fillText(state === "off" ? "Bridge aus" : "CLIP", 72, 122);
  return c.toDataURL("image/png");
}

function imgMusic(m) {
  const c = canvas(), g = c.getContext("2d");
  const off = !m, on = !!(m && m.on), live = on && m.active;
  g.fillStyle = on ? "#3a1d12" : "#111";
  g.fillRect(0, 0, 144, 144);
  // zwei Achtelnoten mit Balken
  const col = off ? "#555" : on ? ACCENT : "#8a8a8a";
  g.fillStyle = col; g.strokeStyle = col; g.lineWidth = 7;
  g.beginPath(); g.ellipse(46, 78, 15, 11, -0.4, 0, Math.PI * 2); g.fill();
  g.beginPath(); g.ellipse(96, 68, 15, 11, -0.4, 0, Math.PI * 2); g.fill();
  g.beginPath(); g.moveTo(58, 74); g.lineTo(58, 22); g.moveTo(108, 64); g.lineTo(108, 14); g.stroke();
  g.lineWidth = 12;
  g.beginPath(); g.moveTo(55, 26); g.lineTo(111, 16); g.stroke();
  // Pegel (nur wenn wirklich Ton abgegriffen wird)
  if (live) {
    const w = Math.round(Math.min(1, (m.level || 0) * 3) * 104);
    g.fillStyle = "#2a2a2a"; g.fillRect(20, 100, 104, 6);
    g.fillStyle = "#ffb08f"; g.fillRect(20, 100, w, 6);
  }
  g.font = "bold 20px sans-serif";
  g.textAlign = "center";
  g.fillStyle = off ? "#777" : on ? (live ? "#fff" : "#ffb08f") : "#bbb";
  g.fillText(off ? "Bridge aus" : on ? (live ? "IM MIKRO" : "WARTE …") : "MIKRO AUS", 72, 132);
  return c.toDataURL("image/png");
}

// ----------------------------------------------------------------- Darstellen
function renderSlot(ctx) {
  const sl = slots[ctx];
  if (!sl) return;
  const id = sl.settings && sl.settings.soundId;
  const s = id ? sounds[id] : null;
  const hasIcon = s && s.icon && iconFor(s) ? 1 : 0;
  const key = s ? s.id + ":" + (s.playing ? 1 : 0) + ":" + s.name + ":" + (s.icon || "") + ":" + hasIcon : "empty";
  if (sl.drawn === key) return;
  sl.drawn = key;
  if (s) {
    setImage(ctx, imgSound(s, s.playing));
    setTitle(ctx, wrapTitle(s.name));
  } else {
    setImage(ctx, imgEmpty());
    setTitle(ctx, "");
  }
}
function renderCaptures(state) {
  for (const ctx in captures) {
    if (captures[ctx].drawn !== state) {
      captures[ctx].drawn = state;
      setImage(ctx, imgCapture(state));
      setTitle(ctx, "");
    }
  }
}

function renderMusic() {
  const m = online ? (music || { on: false }) : null;
  const key = m ? [m.on, m.active, Math.round(Math.min(1, (m.level || 0) * 3) * 8)].join(":") : "off";
  for (const ctx in musics) {
    if (musics[ctx].drawn !== key) {
      musics[ctx].drawn = key;
      setImage(ctx, imgMusic(m));
      setTitle(ctx, "");
    }
  }
}

// --------------------------------------------------------------- Abgleich
/*
 * Sichtbare Reihenfolge (oben links = 0, zeilenweise). Beim Ajazz AKP153/AKP153E meldet die Software die
 * Koordinaten in der internen Tastennummerierung (spaltenweise von unten rechts): Taste h = row*5 + column + 1,
 * sichtbar an Position AKP153[h]. Nachgerechnet am echten Profil (CLIP, Sound 1/2, Seite zurück, Drehen).
 * DC_KEY_ORDER schreibt das Installationsskript ("akp153" oder "normal").
 */
const AKP153 = [13, 10, 7, 4, 1, 14, 11, 8, 5, 2, 15, 12, 9, 6, 3];   // sichtbare Position -> interne Taste
function visualIndex(c) {
  const col = (c && c.column) || 0, row = (c && c.row) || 0;
  if (typeof DC_KEY_ORDER !== "undefined" && DC_KEY_ORDER === "akp153") {
    const v = AKP153.indexOf(row * 5 + col + 1);
    if (v >= 0) return v;
  }
  return row * 100 + col;
}
function orderedEmptySlots() {
  return Object.keys(slots)
    .filter((ctx) => {
      const id = slots[ctx].settings && slots[ctx].settings.soundId;
      return !id || !sounds[id];
    })
    .sort((a, b) => {
      const A = slots[a], B = slots[b];
      if ((A.device || "") !== (B.device || "")) return (A.device || "") < (B.device || "") ? -1 : 1;
      return visualIndex(A.coords) - visualIndex(B.coords);
    });
}

async function poll() {
  if (busy) return;
  busy = true;
  try {
    const r = await api("/api/plugin/sounds");
    if (!r.ok) throw new Error(r.error || "Fehler");
    online = true;
    const map = {};
    for (const s of r.sounds) map[s.id] = s;
    sounds = map;
    // Sounds ohne Platz auf die freien sichtbaren Plätze verteilen (ältester zuerst)
    const pending = r.sounds.filter((s) => !s.slot).length;
    if (pending > 0) {
      for (const ctx of orderedEmptySlots()) {
        const c = await api("/api/plugin/claim", { slot: ctx });
        if (!c.ok || !c.sound) break;
        sounds[c.sound.id] = c.sound;
        slots[ctx].settings = Object.assign({}, slots[ctx].settings, { soundId: c.sound.id });
        setSettings(ctx, slots[ctx].settings);
        showOk(ctx);
      }
    }
    lastRev = r.rev;
    music = r.music || null;
    renderCaptures(r.recording ? "ready" : "off");
  } catch (e) {
    online = false;
    renderCaptures("off");
  } finally {
    renderMusic();
    for (const ctx in slots) renderSlot(ctx);
    busy = false;
  }
}

// ------------------------------------------------------------------- Tasten
async function onCaptureUp(ctx) {
  renderCaptures("busy");
  try {
    const r = await api("/api/plugin/capture", {});
    if (r.ok) showOk(ctx); else showAlert(ctx);
  } catch (e) {
    showAlert(ctx);
  }
  setTimeout(() => { if (captures[ctx]) captures[ctx].drawn = null; poll(); }, 600);
}

async function onSlotUp(ctx, heldMs) {
  const sl = slots[ctx];
  const id = sl && sl.settings && sl.settings.soundId;
  if (!id || !sounds[id]) return;
  try {
    if (heldMs >= LONG_MS) {
      const r = await api("/api/plugin/remove", { id });
      sl.settings = Object.assign({}, sl.settings, { soundId: null });
      setSettings(ctx, sl.settings);
      if (r.ok) showOk(ctx); else showAlert(ctx);
    } else {
      const r = await api("/api/plugin/play", { id });
      if (!r.ok) showAlert(ctx);
      else sounds[id].playing = !!r.playing;
    }
  } catch (e) {
    showAlert(ctx);
  }
  sl.drawn = null;
  renderSlot(ctx);
}

async function onMusicUp(ctx, heldMs) {
  try {
    const r = await api("/api/plugin/music", { action: heldMs >= LONG_MS ? "open" : "toggle" });
    if (!r.ok) showAlert(ctx);
    else if (heldMs >= LONG_MS) showOk(ctx);
    if (r.on !== undefined) music = r;
  } catch (e) {
    showAlert(ctx);
  }
  renderMusic();
}

async function onTextDown(ctx, settings) {
  try {
    const r = await api("/api/plugin/text", { text: (settings && settings.text) || "" });
    if (!r.ok) showAlert(ctx);
  } catch (e) {
    showAlert(ctx);
  }
}

// ----------------------------------------------------------- Registrierung
// eslint-disable-next-line no-unused-vars
function connectElgatoStreamDeckSocket(inPort, inPluginUUID, inRegisterEvent) {
  ws = new WebSocket("ws://127.0.0.1:" + inPort);
  ws.onopen = () => {
    send({ event: inRegisterEvent, uuid: inPluginUUID });
    poll();
  };
  ws.onmessage = (e) => {
    const d = JSON.parse(e.data);
    const ctx = d.context, p = d.payload || {};
    if (d.action === A_SLOT) {
      switch (d.event) {
        case "willAppear":
          slots[ctx] = { settings: p.settings || {}, coords: p.coordinates, device: d.device, drawn: null };
          renderSlot(ctx);
          setTimeout(poll, 200);   // neue/umgeschaltete Seite: freie Plätze sofort füllen
          break;
        case "willDisappear":
          delete slots[ctx];
          break;
        case "didReceiveSettings":
          if (slots[ctx]) { slots[ctx].settings = p.settings || {}; slots[ctx].drawn = null; renderSlot(ctx); }
          break;
        case "keyDown":
          if (slots[ctx]) slots[ctx].downAt = Date.now();
          break;
        case "keyUp":
          if (slots[ctx]) onSlotUp(ctx, Date.now() - (slots[ctx].downAt || Date.now()));
          break;
        default:
          break;
      }
    } else if (d.action === A_MUSIC) {
      switch (d.event) {
        case "willAppear":
          musics[ctx] = { drawn: null };
          renderMusic();
          break;
        case "willDisappear":
          delete musics[ctx];
          break;
        case "keyDown":
          if (musics[ctx]) musics[ctx].downAt = Date.now();
          break;
        case "keyUp":
          if (musics[ctx]) onMusicUp(ctx, Date.now() - (musics[ctx].downAt || Date.now()));
          break;
        default:
          break;
      }
    } else if (d.action === A_TEXT) {
      if (d.event === "willAppear" || d.event === "didReceiveSettings") texts[ctx] = p.settings || {};
      else if (d.event === "willDisappear") delete texts[ctx];
      else if (d.event === "keyDown") onTextDown(ctx, p.settings && p.settings.text ? p.settings : texts[ctx]);
    } else if (d.action === A_CAPTURE) {
      switch (d.event) {
        case "willAppear":
          captures[ctx] = { drawn: null };
          renderCaptures(online ? "ready" : "off");
          break;
        case "willDisappear":
          delete captures[ctx];
          break;
        case "keyUp":
          onCaptureUp(ctx);
          break;
        default:
          break;
      }
    }
  };
  ws.onclose = () => { ws = null; };
}

setInterval(poll, 1000);
