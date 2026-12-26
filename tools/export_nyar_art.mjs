// Bakes Nyarlathotep's procedural body (Phaser GameScene.updateNyarlathotepBoss steps 2-5: gaunt arms, torso, cloak, head, horns, shoulder
// eyes) and the small tentacle / arm blobs into 8bpp sprite data for the DS renderer. Writes source/gfx/nyar_art.hpp and
// nitrofs/gfx/nyar_body.bin (the body frames are only loaded into RAM on floor 7).
//
//   node tools/export_nyar_art.mjs [--preview out.png]
//
// The body is rendered at 4x supersampling over a 128x128 world-px area centred on the boss, then reduced to 64x64 (1 baked px = 2 world px;
// the renderer draws it at 2x) and split into four 32x32 quadrants (TL, TR, BL, BR). Six frames loop over 2400 ms (400 ms each).
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import { fileURLToPath } from 'node:url';

const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const OUT = path.join(ROOT, 'source', 'gfx', 'nyar_art.hpp');

const FRAMES = 6;
const WORLD = 128; // world px covered by the body area
const S = 4; // samples per world px
const REDUCE = 2 * S; // samples per baked px (1 baked px = 2 world px)
const ALPHA_CUT = 0.4;

// Palette entries 1..N (index 0 = transparent)
const PALETTE = [
  0x030206, // black
  0x3b0764, // dark violet halo
  0x4c1d95, // violet rim
  0x6b21a8, // claw violet
  0x7e22ce, // bright violet
  0xff8c1a, // orange
  0xff6b1a, // heart orange
  0xffe066, // gold
  0xe9d5ff, // lavender
  0x59250a, // dark orange (heart glow over black)
  0x1b0b33, // deep violet (halo over black)
  0x2a0f4a, // deep violet 2
];

const hex = (c) => [(c >> 16) & 255, (c >> 8) & 255, c & 255];

class Canvas {
  constructor(size) {
    this.size = size; // samples per side
    this.buf = new Float32Array(size * size * 4); // premultiplied RGBA
  }
  // test(x, y) -> boolean for sample centres in world units; bbox in world units
  fill(bbox, test, color, alpha) {
    const [r, g, b] = hex(color).map((v) => v / 255);
    const x0 = Math.max(0, Math.floor(bbox[0] * S)), x1 = Math.min(this.size - 1, Math.ceil(bbox[2] * S));
    const y0 = Math.max(0, Math.floor(bbox[1] * S)), y1 = Math.min(this.size - 1, Math.ceil(bbox[3] * S));
    for (let sy = y0; sy <= y1; sy++) {
      for (let sx = x0; sx <= x1; sx++) {
        if (!test((sx + 0.5) / S, (sy + 0.5) / S)) continue;
        const i = (sy * this.size + sx) * 4;
        const inv = 1 - alpha;
        this.buf[i] = r * alpha + this.buf[i] * inv;
        this.buf[i + 1] = g * alpha + this.buf[i + 1] * inv;
        this.buf[i + 2] = b * alpha + this.buf[i + 2] * inv;
        this.buf[i + 3] = alpha + this.buf[i + 3] * inv;
      }
    }
  }
  triangle(x1, y1, x2, y2, x3, y3, color, alpha) {
    const d = (x2 - x1) * (y3 - y1) - (x3 - x1) * (y2 - y1);
    const sgn = d < 0 ? -1 : 1;
    const edge = (ax, ay, bx, by, px, py) => sgn * ((bx - ax) * (py - ay) - (by - ay) * (px - ax)) >= 0;
    this.fill(
      [Math.min(x1, x2, x3), Math.min(y1, y2, y3), Math.max(x1, x2, x3), Math.max(y1, y2, y3)],
      (x, y) => edge(x1, y1, x2, y2, x, y) && edge(x2, y2, x3, y3, x, y) && edge(x3, y3, x1, y1, x, y),
      color,
      alpha
    );
  }
  ellipse(cx, cy, w, h, color, alpha) {
    const rx = w / 2, ry = h / 2;
    this.fill([cx - rx, cy - ry, cx + rx, cy + ry], (x, y) => ((x - cx) / rx) ** 2 + ((y - cy) / ry) ** 2 <= 1, color, alpha);
  }
  circle(cx, cy, r, color, alpha) {
    this.ellipse(cx, cy, r * 2, r * 2, color, alpha);
  }
  rect(x, y, w, h, color, alpha) {
    this.fill([x, y, x + w, y + h], (px, py) => px >= x && px < x + w && py >= y && py < y + h, color, alpha);
  }
  line(x1, y1, x2, y2, width, color, alpha) {
    const dx = x2 - x1, dy = y2 - y1;
    const len = Math.hypot(dx, dy);
    if (len < 1e-6) return;
    const ux = dx / len, uy = dy / len, hw = width / 2;
    this.fill(
      [Math.min(x1, x2) - hw, Math.min(y1, y2) - hw, Math.max(x1, x2) + hw, Math.max(y1, y2) + hw],
      (x, y) => {
        const t = (x - x1) * ux + (y - y1) * uy;
        const n = Math.abs(-(x - x1) * uy + (y - y1) * ux);
        return t >= 0 && t <= len && n <= hw;
      },
      color,
      alpha
    );
  }
  // Reduce `factor` samples per output pixel into palette indices (0 = transparent)
  quantize(outSize, factor) {
    const out = new Uint8Array(outSize * outSize);
    const pal = PALETTE.map(hex);
    for (let oy = 0; oy < outSize; oy++) {
      for (let ox = 0; ox < outSize; ox++) {
        let r = 0, g = 0, b = 0, a = 0;
        for (let j = 0; j < factor; j++) {
          for (let i = 0; i < factor; i++) {
            const k = ((oy * factor + j) * this.size + ox * factor + i) * 4;
            r += this.buf[k]; g += this.buf[k + 1]; b += this.buf[k + 2]; a += this.buf[k + 3];
          }
        }
        const n = factor * factor;
        a /= n;
        if (a < ALPHA_CUT) continue;
        r = (r / n / a) * 255; g = (g / n / a) * 255; b = (b / n / a) * 255;
        let best = 0, bestD = Infinity;
        for (let p = 0; p < pal.length; p++) {
          const d = (pal[p][0] - r) ** 2 + (pal[p][1] - g) ** 2 + (pal[p][2] - b) ** 2;
          if (d < bestD) { bestD = d; best = p; }
        }
        out[oy * outSize + ox] = best + 1;
      }
    }
    return out;
  }
}

const BLACK = 0x030206;

// ---- Body (arms, torso, cloak, head) for animation frame k ----
function drawBody(c, k) {
  const phi = (Math.PI * 2 * k) / FRAMES;
  const bx = WORLD / 2, by = WORLD / 2;
  const shoulderY = by - 12;
  // 2. Gaunt arms (2 pairs)
  for (const side of [-1, 1]) {
    for (let armIdx = 0; armIdx < 2; armIdx++) {
      const shX = bx + side * (16 + armIdx * 4);
      const shY = shoulderY + armIdx * 9;
      const sway = Math.sin(phi + armIdx * 1.4 + side) * 6;
      const elbowX = shX + side * (16 + armIdx * 4);
      const elbowY = shY - 4 + sway * 0.5;
      const handX = elbowX + side * (13 + armIdx * 3);
      const handY = elbowY + 12 + sway;
      c.line(shX, shY, elbowX, elbowY, 6.5, 0x3b0764, 0.55);
      c.line(elbowX, elbowY, handX, handY, 6.5, 0x3b0764, 0.55);
      c.line(shX, shY, elbowX, elbowY, 4, BLACK, 0.98);
      c.line(elbowX, elbowY, handX, handY, 4, BLACK, 0.98);
      for (let cl = -1; cl <= 1; cl++) {
        c.line(handX, handY, handX + side * 6 + cl * 2, handY + 7 + Math.abs(cl) * 2, 2, 0x6b21a8, 0.85);
      }
    }
  }
  // 3. Torso tapering into shredded cloak tendrils
  c.triangle(bx - 27, shoulderY - 3, bx + 27, shoulderY - 3, bx, by + 30, 0x4c1d95, 0.55);
  c.ellipse(bx, shoulderY, 52, 20, 0x4c1d95, 0.55);
  c.triangle(bx - 24, shoulderY - 2, bx + 24, shoulderY - 2, bx, by + 27, BLACK, 0.99);
  c.ellipse(bx, shoulderY, 46, 17, BLACK, 0.99);
  for (let kk = -3; kk <= 3; kk++) {
    const tx = bx + kk * 5;
    const sway = Math.sin(phi * 2 + kk) * 4;
    c.triangle(tx - 3, by + 12, tx + 3, by + 12, tx + sway, by + 32 + (kk % 2) * 5, BLACK, 0.95);
  }
  // 4. Head with jagged horns (slit eyes are drawn by the game so they can flicker)
  const [headDX, headDY] = headOffset(k);
  const hx = bx + headDX, hy = by - 28 + headDY;
  c.line(hx - 6, hy - 7, hx - 15, hy - 23, 4, 0x4c1d95, 0.85);
  c.line(hx + 6, hy - 7, hx + 15, hy - 23, 4, 0x4c1d95, 0.85);
  c.line(hx - 3, hy - 9, hx - 6, hy - 20, 4, 0x4c1d95, 0.85);
  c.line(hx + 3, hy - 9, hx + 6, hy - 20, 4, 0x4c1d95, 0.85);
  c.line(hx - 6, hy - 7, hx - 15, hy - 23, 2, BLACK, 1);
  c.line(hx + 6, hy - 7, hx + 15, hy - 23, 2, BLACK, 1);
  c.triangle(hx - 10, hy - 6, hx + 10, hy - 6, hx, hy + 14, 0x4c1d95, 0.65);
  c.ellipse(hx, hy - 4, 20, 16, 0x4c1d95, 0.65);
  c.triangle(hx - 8, hy - 5, hx + 8, hy - 5, hx, hy + 12, BLACK, 1);
  c.ellipse(hx, hy - 4, 16, 13, BLACK, 1);
  // 5. Pinprick slit eyes opening/closing over the shoulders
  for (let i = 0; i < 16; i++) {
    const ea = (Math.PI * 2 * i) / 16 + 0.15;
    const ex = bx + Math.cos(ea) * (10 + (i % 3) * 4);
    const ey = shoulderY + 4 + Math.sin(ea) * (6 + (i % 2) * 5);
    if (Math.sin(phi * 2 + i * 2.1) > -0.45) c.rect(ex - 1.5, ey - 0.3, 3, 1.6, i % 3 === 0 ? 0xff8c1a : 0xe9d5ff, 0.9);
  }
  // Searing heart in the chest (pulse glow is drawn by the game)
  c.circle(bx, by - 2, 5.5, 0xff8c1a, 0.95);
  c.circle(bx, by - 2, 2.5, 0xffe066, 0.95);
}

function headOffset(k) {
  const phi = (Math.PI * 2 * k) / FRAMES;
  return [Math.sin(phi) * 1.5, Math.cos(phi) * 1.2];
}

// ---- tile packing (8bpp, 1D mapping: tiles row-major, 64 bytes each) ----
function packTiles(pix, size) {
  const out = new Uint8Array(size * size);
  const tiles = size / 8;
  for (let ty = 0; ty < tiles; ty++) {
    for (let tx = 0; tx < tiles; tx++) {
      for (let py = 0; py < 8; py++) {
        for (let px = 0; px < 8; px++) {
          out[(ty * tiles + tx) * 64 + py * 8 + px] = pix[(ty * 8 + py) * size + tx * 8 + px];
        }
      }
    }
  }
  return out;
}

function quadrant(pix64, qx, qy) {
  const q = new Uint8Array(32 * 32);
  for (let y = 0; y < 32; y++) for (let x = 0; x < 32; x++) q[y * 32 + x] = pix64[(qy * 32 + y) * 64 + qx * 32 + x];
  return packTiles(q, 32);
}

// ---- blobs: A violet-dark halo (tentacles), B bright violet halo (arm / torn chunks), C arm tip, D plain shadow ----
function makeBlob(kind) {
  const c = new Canvas(16 * S);
  const cx = 8, cy = 8;
  if (kind === 'A') { c.circle(cx, cy, 8, 0x3b0764, 1); c.circle(cx, cy, 6, BLACK, 1); }
  if (kind === 'B') { c.circle(cx, cy, 8, 0x7e22ce, 1); c.circle(cx, cy, 6, BLACK, 1); }
  if (kind === 'C') { c.circle(cx, cy, 8, 0xff8c1a, 1); c.circle(cx, cy, 4.3, BLACK, 1); }
  if (kind === 'D') { c.circle(cx, cy, 8, BLACK, 1); }
  return packTiles(c.quantize(16, S), 16);
}

function rgb15(c) {
  const [r, g, b] = hex(c);
  return (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10);
}

const frames = [];
const previewFrames = [];
for (let k = 0; k < FRAMES; k++) {
  const c = new Canvas(WORLD * S);
  drawBody(c, k);
  const pix = c.quantize(64, REDUCE);
  previewFrames.push(pix);
  frames.push([quadrant(pix, 0, 0), quadrant(pix, 1, 0), quadrant(pix, 0, 1), quadrant(pix, 1, 1)]);
}
const blobs = ['A', 'B', 'C', 'D'].map(makeBlob);

const bytes = (arr, indent = '    ') => {
  const lines = [];
  for (let i = 0; i < arr.length; i += 32) lines.push(indent + Array.from(arr.subarray(i, i + 32)).join(',') + ',');
  return lines.join('\n');
};
const flat = (list) => {
  const total = list.reduce((n, a) => n + a.length, 0);
  const out = new Uint8Array(total);
  let o = 0;
  for (const a of list) { out.set(a, o); o += a.length; }
  return out;
};

const head = Array.from({ length: FRAMES }, (_, k) => headOffset(k).map(Math.round));
const header = `// Generated by tools/export_nyar_art.mjs - do not edit.
// Nyarlathotep's baked body frames and tentacle/arm blobs (8bpp, palette indices 1..PAL_COUNT; 0 = transparent).
#pragma once
#include <cstdint>

namespace Gfx::NyarArt {

inline constexpr int FRAMES = ${FRAMES};
inline constexpr int FRAME_MS = ${Math.round(2400 / FRAMES)};
inline constexpr int PAL_BASE = 64; // first entry of the colours in sprite ext palette row 2 (pixel value v uses entry PAL_BASE + v - 1)
inline constexpr int PAL_COUNT = ${PALETTE.length};
// BGR555 colours for palette indices 1..PAL_COUNT
inline constexpr uint16_t PAL[PAL_COUNT] = { ${PALETTE.map(rgb15).join(', ')} };
// Head offset (world px, relative to the boss centre) per frame, for the eyes the game draws on top
inline constexpr int8_t HEAD_DX[FRAMES] = { ${head.map((h) => h[0]).join(', ')} };
inline constexpr int8_t HEAD_DY[FRAMES] = { ${head.map((h) => h[1]).join(', ')} };

// nitro:/gfx/nyar_body.bin: FRAMES x 4 quadrants (TL, TR, BL, BR) x 32x32 px, 1024 bytes each
inline constexpr int BODY_SIZE = FRAMES * 4 * 1024;

// 4 blobs x 16x16 px, 256 bytes each: A, B, C, D
inline constexpr uint8_t BLOB[4 * 256] = {
${bytes(flat(blobs))}
};

} // namespace Gfx::NyarArt
`;
fs.writeFileSync(OUT, header);
const bodyOut = path.join(ROOT, 'nitrofs', 'gfx', 'nyar_body.bin');
fs.mkdirSync(path.dirname(bodyOut), { recursive: true });
fs.writeFileSync(bodyOut, flat(frames.flat()));
console.log(`Wrote ${path.relative(ROOT, OUT)} (${frames.length} frames, ${PALETTE.length} colours)`);

// ---- optional preview PNG ----
const pi = process.argv.indexOf('--preview');
if (pi >= 0) {
  const scale = 3;
  const w = FRAMES * 64 * scale + (4 + 1) * 8, h = 64 * scale + 16;
  const data = Buffer.alloc(w * h * 4);
  for (let i = 0; i < w * h; i++) { data[i * 4] = 0x40; data[i * 4 + 1] = 0x38; data[i * 4 + 2] = 0x50; data[i * 4 + 3] = 255; }
  const put = (x, y, idx) => {
    if (!idx) return;
    const [r, g, b] = hex(PALETTE[idx - 1]);
    const i = (y * w + x) * 4;
    data[i] = r; data[i + 1] = g; data[i + 2] = b;
  };
  previewFrames.forEach((pix, k) => {
    for (let y = 0; y < 64; y++) for (let x = 0; x < 64; x++) for (let j = 0; j < scale; j++) for (let i = 0; i < scale; i++) put(k * 64 * scale + x * scale + i, 8 + y * scale + j, pix[y * 64 + x]);
  });
  const outPath = process.argv[pi + 1];
  const raw = Buffer.alloc((w * 4 + 1) * h);
  for (let y = 0; y < h; y++) data.copy(raw, y * (w * 4 + 1) + 1, y * w * 4, (y + 1) * w * 4);
  const crcT = (buf) => { let c = 0xffffffff; for (const v of buf) { c ^= v; for (let k = 0; k < 8; k++) c = (c >>> 1) ^ (0xedb88320 & -(c & 1)); } return (c ^ 0xffffffff) >>> 0; };
  const chunk = (t, d) => { const l = Buffer.alloc(4); l.writeUInt32BE(d.length); const tb = Buffer.from(t); const cb = Buffer.alloc(4); cb.writeUInt32BE(crcT(Buffer.concat([tb, d]))); return Buffer.concat([l, tb, d, cb]); };
  const ihdr = Buffer.alloc(13); ihdr.writeUInt32BE(w, 0); ihdr.writeUInt32BE(h, 4); ihdr[8] = 8; ihdr[9] = 6;
  fs.writeFileSync(outPath, Buffer.concat([Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]), chunk('IHDR', ihdr), chunk('IDAT', zlib.deflateSync(raw)), chunk('IEND', Buffer.alloc(0))]));
  console.log('Preview written to ' + outPath);
}
