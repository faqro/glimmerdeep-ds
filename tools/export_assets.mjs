import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import vm from 'node:vm';
import { execFileSync } from 'node:child_process';
import { stripTypeScriptTypes } from 'node:module';

const SRC_ROOT = 'C:/Users/faraa/OneDrive/Desktop/glimmerdeep/src';
const OUT_ROOT = 'C:/Users/faraa/OneDrive/Desktop/glimmerdeep-ds';
const GFX_DIR = path.join(OUT_ROOT, 'gfx');

fs.mkdirSync(GFX_DIR, { recursive: true });

// ---- Minimal RGBA Canvas + PNG Encoder (zero external dependencies) ----
function parseColor(c) {
  if (!c) return [0, 0, 0, 0];
  if (typeof c === 'number') {
    return [(c >> 16) & 255, (c >> 8) & 255, c & 255, 255];
  }
  c = c.trim();
  if (c.startsWith('#')) {
    const hex = c.slice(1);
    if (hex.length === 6) {
      const n = parseInt(hex, 16);
      return [(n >> 16) & 255, (n >> 8) & 255, n & 255, 255];
    }
    if (hex.length === 8) {
      const n = parseInt(hex, 16);
      return [(n >>> 24) & 255, (n >>> 16) & 255, (n >>> 8) & 255, n & 255];
    }
  }
  const m = c.match(/rgba?\(\s*([\d.]+)\s*,\s*([\d.]+)\s*,\s*([\d.]+)(?:\s*,\s*([\d.]+))?\s*\)/i);
  if (m) {
    return [
      Math.round(Number(m[1])),
      Math.round(Number(m[2])),
      Math.round(Number(m[3])),
      m[4] !== undefined ? Math.round(Number(m[4]) * 255) : 255,
    ];
  }
  return [255, 255, 255, 255];
}

class MockGradient {
  constructor(x0, y0, r0, x1, y1, r1) {
    this.x0 = x0; this.y0 = y0; this.r0 = r0;
    this.x1 = x1; this.y1 = y1; this.r1 = r1;
    this.stops = [];
  }
  addColorStop(offset, color) {
    this.stops.push({ offset, rgba: parseColor(color) });
    this.stops.sort((a, b) => a.offset - b.offset);
  }
  sample(x, y) {
    const dx = x - this.x1;
    const dy = y - this.y1;
    const d = Math.hypot(dx, dy);
    const t = Math.max(0, Math.min(1, (d - this.r0) / Math.max(1e-5, this.r1 - this.r0)));
    if (this.stops.length === 0) return [0, 0, 0, 0];
    if (t <= this.stops[0].offset) return this.stops[0].rgba;
    for (let i = 1; i < this.stops.length; i++) {
      if (t <= this.stops[i].offset) {
        const a = this.stops[i - 1];
        const b = this.stops[i];
        const f = (t - a.offset) / Math.max(1e-5, b.offset - a.offset);
        return [
          Math.round(a.rgba[0] + (b.rgba[0] - a.rgba[0]) * f),
          Math.round(a.rgba[1] + (b.rgba[1] - a.rgba[1]) * f),
          Math.round(a.rgba[2] + (b.rgba[2] - a.rgba[2]) * f),
          Math.round(a.rgba[3] + (b.rgba[3] - a.rgba[3]) * f),
        ];
      }
    }
    return this.stops[this.stops.length - 1].rgba;
  }
}

class MockCanvas {
  constructor(w, h) {
    this.width = w;
    this.height = h;
    this.data = new Uint8Array(w * h * 4);
    this.ctx = new MockCtx(this);
  }
  getContext() { return this.ctx; }
}

class MockCtx {
  constructor(canvas) {
    this.canvas = canvas;
    this.fillStyle = '#000000';
    this.strokeStyle = '#000000';
    this.lineWidth = 1;
    this.imageSmoothingEnabled = false;
  }
  beginPath() { this.arcs = []; }
  closePath() {}
  moveTo() {}
  lineTo() {}
  arc(cx, cy, r) { (this.arcs ||= []).push([cx, cy, r]); }
  stroke() {}
  // Only full-circle arcs are used by PixelArtGenerator (obj_portal); hard-edged, pixel-centre coverage.
  fill() {
    const solid = parseColor(this.fillStyle);
    for (const [cx, cy, r] of this.arcs || []) {
      for (let py = Math.max(0, Math.floor(cy - r)); py < Math.min(this.canvas.height, Math.ceil(cy + r)); py++) {
        for (let px = Math.max(0, Math.floor(cx - r)); px < Math.min(this.canvas.width, Math.ceil(cx + r)); px++) {
          const dx = px + 0.5 - cx, dy = py + 0.5 - cy;
          if (dx * dx + dy * dy <= r * r) this.blend((py * this.canvas.width + px) * 4, solid);
        }
      }
    }
  }
  blend(idx, [r, g, b, a]) {
    const d = this.canvas.data;
    if (a === 255) { d[idx] = r; d[idx + 1] = g; d[idx + 2] = b; d[idx + 3] = 255; return; }
    if (a === 0) return;
    const sa = a / 255, da = d[idx + 3] / 255, outA = sa + da * (1 - sa);
    d[idx] = Math.round((r * sa + d[idx] * da * (1 - sa)) / outA);
    d[idx + 1] = Math.round((g * sa + d[idx + 1] * da * (1 - sa)) / outA);
    d[idx + 2] = Math.round((b * sa + d[idx + 2] * da * (1 - sa)) / outA);
    d[idx + 3] = Math.round(outA * 255);
  }
  clearRect(x, y, w, h) {
    for (let py = Math.max(0, y); py < Math.min(this.canvas.height, y + h); py++) {
      for (let px = Math.max(0, x); px < Math.min(this.canvas.width, x + w); px++) {
        const idx = (py * this.canvas.width + px) * 4;
        this.canvas.data[idx] = 0;
        this.canvas.data[idx + 1] = 0;
        this.canvas.data[idx + 2] = 0;
        this.canvas.data[idx + 3] = 0;
      }
    }
  }
  createRadialGradient(x0, y0, r0, x1, y1, r1) {
    return new MockGradient(x0, y0, r0, x1, y1, r1);
  }
  fillRect(x, y, w, h) {
    const x0 = Math.max(0, Math.floor(x));
    const y0 = Math.max(0, Math.floor(y));
    const x1 = Math.min(this.canvas.width, Math.floor(x + w));
    const y1 = Math.min(this.canvas.height, Math.floor(y + h));
    const isGrad = this.fillStyle instanceof MockGradient;
    const solid = isGrad ? null : parseColor(this.fillStyle);
    for (let py = y0; py < y1; py++) {
      for (let px = x0; px < x1; px++) {
        const [r, g, b, a] = isGrad ? this.fillStyle.sample(px + 0.5, py + 0.5) : solid;
        const idx = (py * this.canvas.width + px) * 4;
        if (a === 255) {
          this.canvas.data[idx] = r;
          this.canvas.data[idx + 1] = g;
          this.canvas.data[idx + 2] = b;
          this.canvas.data[idx + 3] = 255;
        } else if (a > 0) {
          const sa = a / 255;
          const da = this.canvas.data[idx + 3] / 255;
          const outA = sa + da * (1 - sa);
          if (outA > 0) {
            this.canvas.data[idx] = Math.round((r * sa + this.canvas.data[idx] * da * (1 - sa)) / outA);
            this.canvas.data[idx + 1] = Math.round((g * sa + this.canvas.data[idx + 1] * da * (1 - sa)) / outA);
            this.canvas.data[idx + 2] = Math.round((b * sa + this.canvas.data[idx + 2] * da * (1 - sa)) / outA);
            this.canvas.data[idx + 3] = Math.round(outA * 255);
          }
        }
      }
    }
  }
  drawImage(src, dx, dy) {
    if (!src || !src.data) return;
    const ox = Math.floor(dx);
    const oy = Math.floor(dy);
    for (let sy = 0; sy < src.height; sy++) {
      const py = oy + sy;
      if (py < 0 || py >= this.canvas.height) continue;
      for (let sx = 0; sx < src.width; sx++) {
        const px = ox + sx;
        if (px < 0 || px >= this.canvas.width) continue;
        const sidx = (sy * src.width + sx) * 4;
        const a = src.data[sidx + 3];
        if (a === 0) continue;
        const didx = (py * this.canvas.width + px) * 4;
        if (a === 255) {
          this.canvas.data[didx] = src.data[sidx];
          this.canvas.data[didx + 1] = src.data[sidx + 1];
          this.canvas.data[didx + 2] = src.data[sidx + 2];
          this.canvas.data[didx + 3] = 255;
        } else {
          const sa = a / 255;
          const da = this.canvas.data[didx + 3] / 255;
          const outA = sa + da * (1 - sa);
          this.canvas.data[didx] = Math.round((src.data[sidx] * sa + this.canvas.data[didx] * da * (1 - sa)) / outA);
          this.canvas.data[didx + 1] = Math.round((src.data[sidx + 1] * sa + this.canvas.data[didx + 1] * da * (1 - sa)) / outA);
          this.canvas.data[didx + 2] = Math.round((src.data[sidx + 2] * sa + this.canvas.data[didx + 2] * da * (1 - sa)) / outA);
          this.canvas.data[didx + 3] = Math.round(outA * 255);
        }
      }
    }
  }
}

function crc32(buf) {
  let c = 0xffffffff;
  for (let i = 0; i < buf.length; i++) {
    c ^= buf[i];
    for (let k = 0; k < 8; k++) c = (c >>> 1) ^ (0xedb88320 & -(c & 1));
  }
  return (c ^ 0xffffffff) >>> 0;
}

function writeChunk(type, data) {
  const len = Buffer.alloc(4);
  len.writeUInt32BE(data.length, 0);
  const typeBuf = Buffer.from(type, 'ascii');
  const crcBuf = Buffer.alloc(4);
  crcBuf.writeUInt32BE(crc32(Buffer.concat([typeBuf, data])), 0);
  return Buffer.concat([len, typeBuf, data, crcBuf]);
}

function encodePNG(canvas) {
  const sig = Buffer.from([137, 80, 78, 71, 13, 10, 26, 10]);
  const ihdr = Buffer.alloc(13);
  ihdr.writeUInt32BE(canvas.width, 0);
  ihdr.writeUInt32BE(canvas.height, 4);
  ihdr[8] = 8; // bit depth
  ihdr[9] = 6; // RGBA
  ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;

  const stride = canvas.width * 4;
  const raw = Buffer.alloc((stride + 1) * canvas.height);
  for (let y = 0; y < canvas.height; y++) {
    raw[y * (stride + 1)] = 0; // filter None
    Buffer.from(canvas.data.buffer, y * stride, stride).copy(raw, y * (stride + 1) + 1);
  }
  const idat = zlib.deflateSync(raw);
  return Buffer.concat([sig, writeChunk('IHDR', ihdr), writeChunk('IDAT', idat), writeChunk('IEND', Buffer.alloc(0))]);
}

function stripTsModule(code) {
  // Strip import/export statements and simple TS annotations so we can evaluate in VM
  return code
    .replace(/^import\s+[\s\S]*?from\s+['"][^'"]+['"];?\s*$/gm, '')
    .replace(/^export\s+(class|const|function|type|interface|enum)\s+/gm, '$1 ')
    .replace(/:\s*Phaser\.[A-Za-z0-9_.<>|[\]]+/g, '')
    .replace(/:\s*Record<[^>]+>/g, '')
    .replace(/:\s*Array<[^>]+>/g, '')
    .replace(/:\s*(string|number|boolean|void|any|HTMLCanvasElement|CanvasRenderingContext2D|PlayerPalette|PetDef|DlcCharacterId)(\[\])?(\s*\|\s*(string|number|boolean|null|undefined))*/g, '')
    .replace(/\)\s*:\s*\{[^}]+\}/g, ')')
    .replace(/\s+as\s+[A-Za-z0-9_.<>|[\]]+/g, '')
    .replace(/!\./g, '.')
    .replace(/private\s+|public\s+|readonly\s+/g, '');
}

// ---- 1. Generate 8x8 PixelFont PNG (ASCII 32..127 -> 16x6 grid = 128x48) ----
function exportFont() {
  const fontSrc = fs.readFileSync(path.join(SRC_ROOT, 'assets/PixelFont.ts'), 'utf8');
  const m = fontSrc.match(/const GLYPHS[\s\S]*?=\s*(\{[\s\S]*?\n\});/);
  if (!m) throw new Error('Could not parse GLYPHS from PixelFont.ts');
  const glyphs = vm.runInNewContext(`(${m[1]})`);
  const canvas = new MockCanvas(128, 48);
  const ctx = canvas.ctx;
  ctx.fillStyle = '#ffffff';
  for (let code = 32; code < 128; code++) {
    const ch = String.fromCharCode(code);
    const upper = ch.toUpperCase();
    const rows = glyphs[ch] || glyphs[upper] || glyphs[' '];
    const gx = (code - 32) % 16;
    const gy = Math.floor((code - 32) / 16);
    if (rows) {
      for (let y = 0; y < rows.length && y < 7; y++) {
        for (let x = 0; x < rows[y].length && x < 5; x++) {
          if (rows[y][x] === '#') {
            ctx.fillRect(gx * 8 + x, gy * 8 + y, 1, 1);
          }
        }
      }
    }
  }
  fs.writeFileSync(path.join(GFX_DIR, 'font.png'), encodePNG(canvas));
  fs.writeFileSync(path.join(GFX_DIR, 'font.grit'), '-gt -gB4 -gT000000 -p\n');
  console.log('Exported font.png');
}

// ---- 2. Export Splash Screen (256x192) with Phaser-style outlined "GLIMMERDEEP" title ----
function exportSplash() {
  const srcSplash = path.join(SRC_ROOT, 'assets/splash.png');
  const dstSplash = path.join(GFX_DIR, 'splash.png');
  const rawRgba = execFileSync('ffmpeg', [
    '-y', '-loglevel', 'error', '-i', srcSplash,
    '-vf', 'scale=256:192:flags=neighbor',
    '-f', 'rawvideo', '-pix_fmt', 'rgba', '-',
  ]);

  const canvas = new MockCanvas(256, 192);
  canvas.data.set(rawRgba.subarray(0, 256 * 192 * 4));

  const fontSrc = fs.readFileSync(path.join(SRC_ROOT, 'assets/PixelFont.ts'), 'utf8');
  const m = fontSrc.match(/const GLYPHS[\s\S]*?=\s*(\{[\s\S]*?\n\});/);
  const glyphs = vm.runInNewContext(`(${m[1]})`);

  const title = 'GLIMMERDEEP';
  const scale = 3; // 6*3 = 18px cell -> 11*18 = 198px wide, 21px tall
  const startX = Math.floor((256 - title.length * 6 * scale) / 2);
  const startY = 16;

  // Black outline pass (8-direction + 2px)
  canvas.ctx.fillStyle = '#000000';
  for (let i = 0; i < title.length; i++) {
    const rows = glyphs[title[i]];
    if (!rows) continue;
    const cx = startX + i * 6 * scale;
    for (let y = 0; y < rows.length; y++) {
      for (let x = 0; x < rows[y].length; x++) {
        if (rows[y][x] !== '#') continue;
        for (let oy = -2; oy <= 2; oy++) {
          for (let ox = -2; ox <= 2; ox++) {
            canvas.ctx.fillRect(cx + x * scale + ox, startY + y * scale + oy, scale, scale);
          }
        }
      }
    }
  }

  // White fill pass
  canvas.ctx.fillStyle = '#ffffff';
  for (let i = 0; i < title.length; i++) {
    const rows = glyphs[title[i]];
    if (!rows) continue;
    const cx = startX + i * 6 * scale;
    for (let y = 0; y < rows.length; y++) {
      for (let x = 0; x < rows[y].length; x++) {
        if (rows[y][x] === '#') {
          canvas.ctx.fillRect(cx + x * scale, startY + y * scale, scale, scale);
        }
      }
    }
  }

  fs.writeFileSync(dstSplash, encodePNG(canvas));
  fs.writeFileSync(path.join(GFX_DIR, 'splash.grit'), '-gt -gB8 -mRtf -mLs -p\n');
  console.log('Exported splash.png (256x192) with GLIMMERDEEP title');
}

// ---- 3. Run PixelArtGenerator and pack into DS atlases ----
async function exportSprites() {
  const transpile = (filePath) => {
    const src = fs.readFileSync(filePath, 'utf8');
    const stripped = stripTypeScriptTypes(src, { mode: 'transform' });
    const exported = [];
    const body = stripped
      .replace(/^import\s+[\s\S]*?from\s+['"][^'"]+['"];?\s*$/gm, '')
      .replace(/^export\s+(class|const|let|var|function)\s+([A-Za-z0-9_]+)/gm, (_, kw, name) => {
        exported.push(name);
        return `${kw} ${name}`;
      });
    return body + '\n' + exported.map((n) => `exports.${n} = ${n};`).join('\n');
  };
  const evalCjs = (code, req) => {
    const mod = { exports: {} };
    const Phaser = { Textures: { FilterMode: { NEAREST: 0 } } };
    new Function('exports', 'require', 'module', 'Phaser', code)(mod.exports, req, mod, Phaser);
    return mod.exports;
  };
  const palettesMod = evalCjs(transpile(path.join(SRC_ROOT, 'data/palettes.ts')), () => ({}));
  const jsCode = transpile(path.join(SRC_ROOT, 'assets/PixelArtGenerator.ts'));

  const textures = new Map();
  const mockScene = {
    textures: {
      exists: (k) => textures.has(k),
      remove: (k) => textures.delete(k),
      createCanvas: (k, w, h) => {
        const c = new MockCanvas(w, h);
        const tex = {
          getSourceImage: () => c,
          setFilter: () => {},
          refresh: () => {},
          add: () => {},
        };
        textures.set(k, c);
        return tex;
      },
    },
  };

  const exportsObj = {};
  const requireMock = (id) => {
    if (id === 'phaser') return { Textures: { FilterMode: { NEAREST: 0 } } };
    if (id.includes('palettes')) return palettesMod;
    if (id.includes('pets')) return { ALL_PETS: [] };
    return {};
  };

  const Phaser = { Textures: { FilterMode: { NEAREST: 0 } } };
  const fn = new Function('exports', 'require', 'module', 'Phaser', 'PLAYER_PALETTES', 'DLC_CHARACTERS', 'ALL_PETS', jsCode);
  const mod = { exports: exportsObj };
  fn(exportsObj, requireMock, mod, Phaser, palettesMod.PLAYER_PALETTES || [], palettesMod.DLC_CHARACTERS || [], []);
  const PixelArtGenerator = mod.exports.PixelArtGenerator;
  globalThis.isKaiOsBuild = () => false; // PixelArtGenerator.generateAll() calls this build-flag helper (imported from a module the mock loader skips)
  const gen = new PixelArtGenerator(mockScene);
  gen.generateAll();

  // DS-only quarter-heart HUD sprites for Easy difficulty (Phaser has only full/half/empty): top-left quadrant, and left half + top-right quadrant.
  {
    const quarterRows = {
      ui_heart_q1: [
        '.oo...oo.',
        'oHHo.oEEo',
        'oHHHoEEEo',
        'oEEEEEEEo',
        '.oEEEEEo.',
        '..oEEEo..',
        '...oEo...',
        '....o....',
      ],
      ui_heart_q3: [
        '.oo...oo.',
        'oHHo.oHHo',
        'oHHHoHHHo',
        'oHHHHHHHo',
        '.oHHHEEo.',
        '..oHHEo..',
        '...oHo...',
        '....o....',
      ],
    };
    const pal = { o: '#100d24', H: '#ff5d8f', E: '#2b2447' };
    for (const [key, rows] of Object.entries(quarterRows)) {
      const c = new MockCanvas(9, 8);
      rows.forEach((row, y) => {
        for (let x = 0; x < row.length; x++) {
          if (row[x] === '.') continue;
          c.ctx.fillStyle = pal[row[x]];
          c.ctx.fillRect(x, y, 1, 1);
        }
      });
      c.ctx.fillStyle = '#ffc2d4';
      c.ctx.fillRect(2, 2, 1, 1);
      textures.set(key, c);
    }
  }
  console.log(`Generated ${textures.size} procedural textures from PixelArtGenerator.`);
  if (process.env.GD_LIST) {
    for (const [k, c] of textures) console.log(`  ${k} ${c.width}x${c.height}`);
  }

  // Level 7 boss-room marble pillars are drawn with Phaser Graphics in GameScene.drawPillarVisual (not a texture);
  // port that drawing to a 32x32 sprite. The 0.55-alpha ground shadow becomes a checker dither.
  for (const used of [false, true]) {
    const c = new MockCanvas(32, 32);
    const r = (x, y, w, h, col) => { c.ctx.fillStyle = col; c.ctx.fillRect(x, y, w, h); };
    for (let y = 4; y < 32; y++) for (let x = 3; x < 32; x++) if (((x + y) & 1) === 0) r(x, y, 1, 1, '#07050d');
    if (!used) {
      r(2, 24, 28, 7, '#94a3b8'); r(4, 22, 24, 3, '#cbd5e1'); r(6, 8, 20, 15, '#dbeafe');
      r(9, 9, 2, 13, '#94a3b8'); r(15, 9, 2, 13, '#94a3b8'); r(21, 9, 2, 13, '#94a3b8');
      r(2, 2, 28, 6, '#f8fafc'); r(3, 6, 4, 3, '#64748b'); r(25, 6, 4, 3, '#64748b');
      r(14, 13, 4, 6, '#66ffd9'); r(15, 14, 2, 4, '#ffe066');
    } else {
      r(2, 24, 28, 7, '#64748b'); r(4, 22, 24, 3, '#94a3b8');
      r(6, 14, 19, 9, '#94a3b8'); r(7, 11, 7, 4, '#94a3b8'); r(18, 12, 6, 3, '#94a3b8');
      r(10, 15, 2, 7, '#1e293b'); r(16, 14, 2, 8, '#1e293b'); r(12, 18, 4, 1, '#1e293b');
      r(1, 28, 4, 3, '#cbd5e1'); r(26, 27, 5, 4, '#cbd5e1'); r(13, 29, 4, 2, '#cbd5e1'); r(4, 19, 3, 3, '#64748b');
    }
    textures.set(used ? 'prop_pillar_broken' : 'prop_pillar', c);
  }

  // Packs entries into a 16x16-cell atlas. Each entry occupies 1 cell (16x16), 2 cells (tall 16x32: top, bottom)
  // or 4 cells (big 32x32: TL, TR, BL, BR). Sources are centred in their box so Phaser's 0.5 origin is preserved.
  function packAtlas(name, cols, entries, gritFlags) {
    const cellsOf = (e) => (e.box === 'tall' ? 2 : e.box === 'big' ? 4 : 1);
    const total = entries.reduce((n, e) => n + cellsOf(e), 0);
    const rows = Math.max(1, Math.ceil(total / cols));
    const atlas = new MockCanvas(cols * 16, rows * 16);
    let next = 0;
    for (const entry of entries) {
      const bw = entry.box === 'big' ? 32 : 16;
      const bh = entry.box === 'big' || entry.box === 'tall' ? 32 : 16;
      const src = entry.canvas || textures.get(entry.key);
      entry.cell = next;
      const boxData = new Uint8Array(bw * bh * 4);
      if (src) {
        const sx = entry.sx || 0;
        const sy = entry.sy || 0;
        const sw = entry.sw || src.width;
        const sh = entry.sh || src.height;
        if (sw > bw || sh > bh) throw new Error(`${entry.key} ${sw}x${sh} exceeds ${bw}x${bh} box`);
        const ox = Math.floor((bw - sw) / 2);
        const oy = Math.floor((bh - sh) / 2);
        for (let y = 0; y < sh; y++) {
          for (let x = 0; x < sw; x++) {
            const sidx = ((sy + y) * src.width + (sx + x)) * 4;
            if (src.data[sidx + 3] === 0) continue;
            const didx = ((oy + y) * bw + (ox + x)) * 4;
            for (let c = 0; c < 4; c++) boxData[didx + c] = src.data[sidx + c];
          }
        }
      }
      // cell order: row-major over 16x16 quadrants of the box
      const qCols = bw / 16, qRows = bh / 16;
      for (let q = 0; q < qCols * qRows; q++) {
        const cx = ((next + q) % cols) * 16;
        const cy = Math.floor((next + q) / cols) * 16;
        const qx = (q % qCols) * 16, qy = Math.floor(q / qCols) * 16;
        for (let y = 0; y < 16; y++) {
          for (let x = 0; x < 16; x++) {
            const sidx = ((qy + y) * bw + (qx + x)) * 4;
            const didx = ((cy + y) * atlas.width + (cx + x)) * 4;
            for (let c = 0; c < 4; c++) atlas.data[didx + c] = boxData[sidx + c];
          }
        }
      }
      next += cellsOf(entry);
    }
    fs.writeFileSync(path.join(GFX_DIR, `${name}.png`), encodePNG(atlas));
    fs.writeFileSync(path.join(GFX_DIR, `${name}.grit`), gritFlags + '\n');
    const uniq = new Set();
    for (let i = 0; i < atlas.data.length; i += 4) {
      if (atlas.data[i + 3]) uniq.add((atlas.data[i] << 16) | (atlas.data[i + 1] << 8) | atlas.data[i + 2] | (atlas.data[i + 3] << 24));
    }
    console.log(`Packed ${name}.png (${atlas.width}x${atlas.height}, ${total} cells, ${uniq.size} unique colours)`);
    if (uniq.size > 255) throw new Error(`${name}: ${uniq.size} colours exceed the 255-colour sprite palette`);
    return total;
  }

  // Dithered 32x32 version of glow_soft (64x64 radial alpha) for hardware-blended OAM glows.
  function makeGlow32() {
    const src = textures.get('glow_soft');
    const out = new MockCanvas(32, 32);
    const bayer = [0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5];
    for (let y = 0; y < 32; y++) {
      for (let x = 0; x < 32; x++) {
        let a = 0;
        for (let dy = 0; dy < 2; dy++) for (let dx = 0; dx < 2; dx++) a += src.data[((y * 2 + dy) * 64 + x * 2 + dx) * 4 + 3];
        a /= 4 * 255;
        if (a * 16 > bayer[(y & 3) * 4 + (x & 3)] + 0.5) {
          const i = (y * 32 + x) * 4;
          out.data[i] = out.data[i + 1] = out.data[i + 2] = out.data[i + 3] = 255;
        }
      }
    }
    return out;
  }

  // Pack sprites into ONE shared-palette atlas (sprites_all.png)
  const all16Entries = [];
  const keysWith = (pred) => [...textures.keys()].filter(pred).sort();

  // Player frames: 6 frames of 16x24, each a 16x32 tall box (2 cells) so one OAM entry / one affine matrix draws it
  const playerBase = 0;
  for (let f = 0; f < 6; f++) {
    all16Entries.push({ key: 'player_lavender', id: `PLAYER_${f}`, sx: f * 16, sy: 0, sw: 16, sh: 24, box: 'tall' });
  }

  // Enemies (all enemy_* + ally_skeleton, 2 frames each -> 16x16 cells)
  const enemyKeys = keysWith((k) => k.startsWith('enemy_') || k === 'ally_skeleton');
  const enemyBase = 12;
  for (const k of enemyKeys) {
    all16Entries.push({ key: k, id: `${k}_0`, sx: 0, sy: 0, sw: 16, sh: 16 });
    all16Entries.push({ key: k, id: `${k}_1`, sx: 16, sy: 0, sw: 16, sh: 16 });
  }

  // Items (all item_* + icon_* + fx_* -> 16x16)
  const itemKeys = keysWith((k) => k.startsWith('item_') || k.startsWith('icon_') || k.startsWith('fx_'));
  const itemBase = enemyBase + enemyKeys.length * 2;
  for (const k of itemKeys) {
    all16Entries.push({ key: k, id: k });
  }

  // Projectiles & particles (16x16)
  const projKeys = keysWith((k) => k.startsWith('proj_') || k.startsWith('particle_'));
  const projBase = itemBase + itemKeys.length;
  for (const k of projKeys) {
    all16Entries.push({ key: k, id: k });
  }

  // Environment objects & hazards (16x16)
  const tallKeys = ['obj_altar', 'obj_merchant', 'obj_shrine', 'obj_anvil'];
  const bigKeys = ['glow_soft', 'obj_portal', 'prop_pillar', 'prop_pillar_broken'];
  const envKeys = keysWith((k) =>
    (k.startsWith('obj_') || k.startsWith('tile_') || k.startsWith('prop_')) && !tallKeys.includes(k) && !bigKeys.includes(k)
  );
  const envBase = projBase + projKeys.length;
  for (const k of envKeys) {
    all16Entries.push({ key: k, id: k });
  }

  // Tall 16x32 objects (2 cells each)
  const tallBase = envBase + envKeys.length;
  for (const k of tallKeys) {
    all16Entries.push({ key: k, id: k, box: 'tall' });
  }

  // Big 32x32 objects (4 cells each: TL, TR, BL, BR; recomposed into 32x32 OAM tile order at init)
  const bigBase = tallBase + tallKeys.length * 2;
  for (const k of bigKeys) {
    all16Entries.push({ key: k, id: k, box: 'big', canvas: k === 'glow_soft' ? makeGlow32() : undefined });
  }

  // UI HUD elements (16x16)
  const uiKeys = ['ui_heart_full', 'ui_heart_half', 'ui_heart_empty', 'ui_shield', 'ui_stam_full', 'ui_stam_empty', 'ui_heart_q1', 'ui_heart_q3'];
  const hudBase = bigBase + bigKeys.length * 4;
  for (const k of uiKeys) {
    all16Entries.push({ key: k, id: k });
  }

  const totalCells = packAtlas('sprites_all', 16, all16Entries, '-gt -gB8 -gT000000 -Mw2 -Mh2 -p');
  if (totalCells > 240) throw new Error(`sprites_all uses ${totalCells} cells (>240): would collide with the boss VRAM region`);
  if (hudBase + uiKeys.length !== totalCells) throw new Error('atlas cell accounting mismatch');

  // Bosses atlas (all boss_*, 2 frames each -> packed vertically 1xN into 32x32 cells so -gb -gB16 is contiguous)
  const bossKeys = [...textures.keys()].filter((k) => k.startsWith('boss_')).sort();
  const bossAtlas = new MockCanvas(32, bossKeys.length * 2 * 32);
  bossKeys.forEach((k, bi) => {
    const src = textures.get(k);
    for (let f = 0; f < 2; f++) {
      for (let y = 0; y < 32; y++) {
        for (let x = 0; x < 32; x++) {
          const sidx = (y * src.width + f * 32 + x) * 4;
          const didx = (((bi * 2 + f) * 32 + y) * 32 + x) * 4;
          for (let c = 0; c < 4; c++) bossAtlas.data[didx + c] = src.data[sidx + c];
        }
      }
    }
  });
  fs.writeFileSync(path.join(GFX_DIR, 'sprites_bosses.png'), encodePNG(bossAtlas));
  fs.writeFileSync(path.join(GFX_DIR, 'sprites_bosses.grit'), '-gb -gB16 -gT000000\n');
  console.log(`Packed sprites_bosses.png (32x${bossAtlas.height}, ${bossKeys.length * 2} frames)`);

  // Generate C++ header with sprite indices
  const lines = [
    '#pragma once',
    '#include <string_view>',
    '#include <cstdint>',
    '',
    'namespace Assets {',
    '',
    `inline constexpr int PLAYER_BASE = ${playerBase}; // 6 frames x 2 cells (16x32 tall OAM): idle0, idle1, walk0, walk1, dodge, downed`,
    `inline constexpr int ENEMY_BASE = ${enemyBase};`,
    `inline constexpr int ITEM_BASE = ${itemBase};`,
    `inline constexpr int PROJ_BASE = ${projBase};`,
    `inline constexpr int ENV_BASE = ${envBase};`,
    `inline constexpr int TALL_BASE = ${tallBase}; // 16x32 env objects (2 cells each)`,
    `inline constexpr int BIG_BASE = ${bigBase};   // 32x32 env objects (4 cells each, TL TR BL BR)`,
    `inline constexpr int HUD_BASE = ${hudBase};`,
    `inline constexpr int ATLAS_CELLS = ${totalCells};`,
    `inline constexpr int ENEMY_COUNT = ${enemyKeys.length};`,
    `inline constexpr int BOSS_COUNT = ${bossKeys.length};`,
    `inline constexpr int ITEM_ICON_COUNT = ${itemKeys.length};`,
    `inline constexpr int PROJ_COUNT = ${projKeys.length};`,
    `inline constexpr int ENV_COUNT = ${envKeys.length};`,
    `inline constexpr int TALL_COUNT = ${tallKeys.length};`,
    `inline constexpr int BIG_COUNT = ${bigKeys.length};`,
    '',
    'inline int findEnemySpriteScan(std::string_view key) {',
    ...enemyKeys.map((k, idx) => `    if (key == "${k}") return ${enemyBase + idx * 2};`),
    `    return ${enemyBase};`,
    '}',
    '',
    'inline int findBossSpriteScan(std::string_view key) {',
    ...bossKeys.map((k, idx) => `    if (key == "${k}") return ${idx * 2};`),
    '    return 0;',
    '}',
    '',
    'inline int findItemIconScan(std::string_view key) {',
    ...itemKeys.map((k, idx) => `    if (key == "${k}") return ${itemBase + idx};`),
    `    return ${itemBase + itemKeys.indexOf('item_shard')}; // Phaser falls back to item_shard for unknown item textures`,
    '}',
    '',
    'inline int findProjSpriteScan(std::string_view key) {',
    ...projKeys.map((k, idx) => `    if (key == "${k}") return ${projBase + idx};`),
    `    return ${projBase};`,
    '}',
    '',
    'inline int findEnvSpriteScan(std::string_view key) {',
    ...envKeys.map((k, idx) => `    if (key == "${k}") return ${envBase + idx};`),
    ...tallKeys.map((k, idx) => `    if (key == "${k}") return ${tallBase + idx * 2};`),
    ...bigKeys.filter((k) => k !== 'glow_soft').map((k) => `    if (key == "${k}") return ${bigBase + bigKeys.indexOf(k) * 4};`),
    `    return ${envBase};`,
    '}',
    '',
    '// 32x32 dithered radial glow (use with blended OAM + tint)',
    `inline constexpr int GLOW_SOFT = ${bigBase + bigKeys.indexOf('glow_soft') * 4};`,
    '',
    'inline int findHudSprite(std::string_view key) {',
    ...uiKeys.map((k, idx) => `    if (key == "${k}") return ${idx};`),
    '    return 0;',
    '}',
    '',
    '// The scans above are string-compare chains; callers pass string literals or static table strings, so each result is',
    '// memoised by string address (direct-mapped, 64 slots per lookup kind).',
    'namespace detail {',
    'struct Memo { const char* p; int16_t len; int16_t v; };',
    'template <int Tag, int (*Scan)(std::string_view)>',
    'inline int memoFind(std::string_view key) {',
    '    static Memo memo[64];',
    '    Memo& m = memo[(reinterpret_cast<uintptr_t>(key.data()) >> 2) & 63];',
    '    if (m.p == key.data() && m.p && m.len == (int16_t)key.size()) return m.v;',
    '    const int v = Scan(key);',
    '    m = { key.data(), (int16_t)key.size(), (int16_t)v };',
    '    return v;',
    '}',
    '} // namespace detail',
    '',
    'inline int findEnemySprite(std::string_view key) { return detail::memoFind<0, findEnemySpriteScan>(key); }',
    'inline int findBossSprite(std::string_view key) { return detail::memoFind<1, findBossSpriteScan>(key); }',
    'inline int findItemIcon(std::string_view key) { return detail::memoFind<2, findItemIconScan>(key); }',
    'inline int findProjSprite(std::string_view key) { return detail::memoFind<3, findProjSpriteScan>(key); }',
    'inline int findEnvSprite(std::string_view key) { return detail::memoFind<4, findEnvSpriteScan>(key); }',
    '',
    '} // namespace Assets',
    '',
  ];
  fs.writeFileSync(path.join(OUT_ROOT, 'source/gfx/asset_ids.hpp'), lines.join('\n'));
  console.log('Generated source/gfx/asset_ids.hpp');
}

exportFont();
exportSplash();
await exportSprites();
