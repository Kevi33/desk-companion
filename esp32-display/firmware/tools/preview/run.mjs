// Lädt preview.wasm, zeichnet alle Szenarien und schreibt sie als PNG.
// Aufruf: node run.mjs <preview.wasm> <Ausgabeordner>
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';

const [wasmPath, outDir] = process.argv.slice(2);
const NAMES = ['stats_aktiv', 'stats_alert', 'stats_uhr', 'matrix', 'morph_matrix', 'morph_kugel', 'kugel', 'wetter_wolkig', 'wetter_regen_nacht', 'wetter_schnee', 'stats_mit_wetter', 'geraet', 'einstellungen', 'einstellungen_auswahl', 'auswahl', 'auswahl_ki', 'clip_editor', 'clip_schnitt'];

const math = {
  sinf: Math.sin, cosf: Math.cos, powf: Math.pow, expf: Math.exp, atan2f: Math.atan2,
  sin: Math.sin, cos: Math.cos, pow: Math.pow, exp: Math.exp, atan2: Math.atan2,
  fmodf: (a, b) => a % b, fmod: (a, b) => a % b,
  cbrt: Math.cbrt, acos: Math.acos, asin: Math.asin, tan: Math.tan, log: Math.log, atan: Math.atan, hypot: Math.hypot,
  acosf: Math.acos, asinf: Math.asin, tanf: Math.tan, logf: Math.log, atanf: Math.atan, hypotf: Math.hypot,
};
const env = new Proxy(math, {
  get: (t, name) => t[name] ?? (() => { throw new Error(`Vorschau: ${String(name)} fehlt`); }),
});

const { instance } = await WebAssembly.instantiate(fs.readFileSync(wasmPath), { env });
const ex = instance.exports;
const w = ex.width(), h = ex.height();

function png(rgb) {
  const raw = Buffer.alloc((w * 3 + 1) * h);
  for (let y = 0; y < h; y++) rgb.copy(raw, y * (w * 3 + 1) + 1, y * w * 3, (y + 1) * w * 3);
  const chunk = (type, data) => {
    const td = Buffer.concat([Buffer.from(type, 'ascii'), data]);
    const len = Buffer.alloc(4); len.writeUInt32BE(data.length);
    const crc = Buffer.alloc(4); crc.writeUInt32BE(zlib.crc32(td) >>> 0);
    return Buffer.concat([len, td, crc]);
  };
  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(w, 0); ihdr.writeUInt32BE(h, 4); ihdr[8] = 8; ihdr[9] = 2;
  return Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', ihdr),
    chunk('IDAT', zlib.deflateSync(raw, { level: 9 })), chunk('IEND', Buffer.alloc(0))]);
}

fs.mkdirSync(outDir, { recursive: true });
NAMES.forEach((name, k) => {
  const t0 = performance.now();
  const ptr = ex.render(k);
  const ms = performance.now() - t0;
  const px = new Uint16Array(ex.memory.buffer, ptr, w * h);
  const rgb = Buffer.alloc(w * h * 3);
  for (let i = 0; i < w * h; i++) {
    const v = px[i];
    const r = (v >> 11) & 31, g = (v >> 5) & 63, b = v & 31;
    rgb[i * 3] = (r << 3) | (r >> 2); rgb[i * 3 + 1] = (g << 2) | (g >> 4); rgb[i * 3 + 2] = (b << 3) | (b >> 2);
  }
  const file = path.join(outDir, `${name}.png`);
  fs.writeFileSync(file, png(rgb));
  console.log(`${file} (${ms.toFixed(0)} ms inkl. Simulation)`);
});
