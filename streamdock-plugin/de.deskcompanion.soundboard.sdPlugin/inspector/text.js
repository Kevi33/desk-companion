/* Eigenschaften der Taste „Text mit Datum“: speichert settings.text, die Bridge setzt {datum} beim Drücken ein. */
"use strict";

let ws = null, uuid = "", action = "", settings = {};
const box = document.getElementById("text");

function preview() {
  const d = new Date(), two = (n) => String(n).padStart(2, "0");
  const today = two(d.getDate()) + "." + two(d.getMonth() + 1) + "." + two(d.getFullYear() % 100);
  document.getElementById("preview").textContent = box.value.replace(/\{datum\}/gi, today);
}
function load(s) {
  settings = s || {};
  if (document.activeElement !== box) box.value = settings.text || "";
  preview();
}
function save() {
  preview();
  settings = Object.assign({}, settings, { text: box.value });
  if (ws && ws.readyState === 1) {
    ws.send(JSON.stringify({ event: "setSettings", action: action, context: uuid, payload: settings }));
  }
}

// eslint-disable-next-line no-unused-vars
function connectElgatoStreamDeckSocket(inPort, inUUID, inRegisterEvent, inInfo, inActionInfo) {
  uuid = inUUID;
  const info = JSON.parse(inActionInfo || "{}");
  action = info.action || "";
  load(info.payload && info.payload.settings);
  ws = new WebSocket("ws://127.0.0.1:" + inPort);
  ws.onopen = () => {
    ws.send(JSON.stringify({ event: inRegisterEvent, uuid: uuid }));
    ws.send(JSON.stringify({ event: "getSettings", action: action, context: uuid }));
  };
  ws.onmessage = (e) => {
    const d = JSON.parse(e.data);
    if (d.event === "didReceiveSettings") load(d.payload && d.payload.settings);
  };
}

box.addEventListener("input", save);
