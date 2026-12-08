// Pre-renders SoundSystem.ts WebAudio oscillator tones (tone(freq, endFreq, duration, type, gain)) to
// 16-bit mono WAVs in ../audio. Samples are normalised; playback volume (gain*2*sfxVolume) is applied at runtime.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const outDir = path.join(path.dirname(fileURLToPath(import.meta.url)), '..', 'audio');
const RATE = 22050;
const OVERSAMPLE = 4;

const frac = (v) => v - Math.floor(v);
const WAVE = {
  sine: (p) => Math.sin(2 * Math.PI * p),
  triangle: (p) => { const q = frac(p); return q < 0.25 ? 4 * q : q < 0.75 ? 2 - 4 * q : 4 * q - 4; },
  square: (p) => (frac(p) < 0.5 ? 1 : -1),
  sawtooth: (p) => 2 * frac(p + 0.5) - 1,
};

// [file, [ [startSec, freq, endFreq, duration, type, gain], ... ]]
const TONES = [
  ['tone_swing', [[0, 360, 140, 0.09, 'triangle', 0.07]]],
  ['tone_shoot', [[0, 580, 260, 0.1, 'square', 0.045]]],
  ['tone_enemyshoot', [[0, 420, 170, 0.075, 'square', 0.038]]],
  ['tone_hit', [[0, 180, 70, 0.11, 'sawtooth', 0.07]]],
  ['tone_playerhurt', [[0, 140, 55, 0.18, 'sawtooth', 0.1]]],
  ['tone_dodge', [[0, 300, 520, 0.12, 'sine', 0.06]]],
  ['tone_pickup', [[0, 523, 784, 0.11, 'sine', 0.07]]],
  ['tone_break', [[0, 240, 80, 0.22, 'square', 0.08]]],
  ['tone_unlock', [[0, 440, 660, 0.12, 'triangle', 0.07], [0.09, 660, 880, 0.16, 'triangle', 0.07]]],
  ['tone_heal', [[0, 440, 587, 0.14, 'sine', 0.07], [0.1, 587, 880, 0.18, 'sine', 0.07]]],
  ['tone_enemyspawn', [[0, 80, 240, 0.36, 'sine', 0.09], [0, 160, 420, 0.3, 'triangle', 0.035], [0.11, 720, 190, 0.26, 'triangle', 0.035]]],
];

// Layers with different gains are mixed at their relative level; the loudest layer's gain is the runtime volume.
function renderTone(buf, [start, f0, f1, dur, type, gainVal], peakGain) {
  const g0 = gainVal * 2;
  const rel = gainVal / peakGain;
  const ratio = f1 / f0;
  const lnR = Math.log(ratio);
  const wave = WAVE[type];
  const n = Math.floor(dur * RATE);
  const off = Math.floor(start * RATE);
  for (let i = 0; i < n; i++) {
    let acc = 0;
    for (let k = 0; k < OVERSAMPLE; k++) {
      const t = (i + k / OVERSAMPLE) / RATE;
      const phase = (f0 * dur / lnR) * (Math.pow(ratio, t / dur) - 1);
      const env = Math.pow(0.001 / g0, t / dur);
      acc += wave(phase) * env * rel;
    }
    buf[off + i] += acc / OVERSAMPLE;
  }
}

function writeWav(name, samples) {
  const data = Buffer.alloc(samples.length * 2);
  for (let i = 0; i < samples.length; i++) {
    const v = Math.max(-1, Math.min(1, samples[i])) * 0.98;
    data.writeInt16LE(Math.round(v * 32767), i * 2);
  }
  const hdr = Buffer.alloc(44);
  hdr.write('RIFF', 0);
  hdr.writeUInt32LE(36 + data.length, 4);
  hdr.write('WAVEfmt ', 8);
  hdr.writeUInt32LE(16, 16);
  hdr.writeUInt16LE(1, 20);
  hdr.writeUInt16LE(1, 22);
  hdr.writeUInt32LE(RATE, 24);
  hdr.writeUInt32LE(RATE * 2, 28);
  hdr.writeUInt16LE(2, 32);
  hdr.writeUInt16LE(16, 34);
  hdr.write('data', 36);
  hdr.writeUInt32LE(data.length, 40);
  fs.writeFileSync(path.join(outDir, `${name}.wav`), Buffer.concat([hdr, data]));
}

fs.mkdirSync(outDir, { recursive: true });
for (const [name, layers] of TONES) {
  const total = Math.max(...layers.map(([s, , , d]) => s + d));
  const buf = new Float64Array(Math.ceil(total * RATE) + 1);
  const peakGain = Math.max(...layers.map((l) => l[5]));
  for (const layer of layers) renderTone(buf, layer, peakGain);
  writeWav(name, buf);
}
console.log(`wrote ${TONES.length} tone samples to ${outDir}`);
