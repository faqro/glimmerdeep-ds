import fs from 'node:fs';
import path from 'node:path';
import { stripTypeScriptTypes } from 'node:module';

const SRC = 'C:/Users/faraa/OneDrive/Desktop/glimmerdeep/src';
const cache = new Map();

function load(rel) {
  const file = path.normalize(path.join(SRC, rel)).replace(/\\/g, '/');
  const key = file.endsWith('.ts') ? file : file + '.ts';
  if (cache.has(key)) return cache.get(key).exports;
  let code = stripTypeScriptTypes(fs.readFileSync(key, 'utf8'), { mode: 'transform' });
  const dir = path.dirname(key);
  const exportsList = [];
  code = code
    .replace(/^import\s+\{([\s\S]*?)\}\s+from\s+['"]([^'"]+)['"];?\s*$/gm, (_, names, from) => `const {${names}} = __req('${from}', ${JSON.stringify(dir)});`)
    .replace(/^import\s+[\s\S]*?from\s+['"][^'"]+['"];?\s*$/gm, '')
    .replace(/^export\s+(class|const|let|var|function|interface|type|enum)\s+([A-Za-z0-9_]+)/gm, (_, kw, name) => {
      if (kw === 'interface' || kw === 'type') return `${kw} ${name}`;
      exportsList.push(name);
      return `${kw} ${name}`;
    });
  code = code.replace(/import\.meta\.env/g, '({})');
  code += '\n' + exportsList.map((n) => `__exports.${n} = ${n};`).join('\n');
  const mod = { exports: {} };
  cache.set(key, mod);
  const req = (from, d) => {
    if (/JournalSystem|SteamSystem/.test(from)) return { JournalSystem: {}, steamSystem: {} };
    if (from.startsWith('.')) return load(path.relative(SRC, path.join(d, from)));
    return {};
  };
  new Function('__exports', '__req', 'Phaser', code)(mod.exports, req, {});
  return mod.exports;
}

const { DungeonGenerator } = load('systems/DungeonGenerator');
const { deriveSeed } = load('utils/SeededGenerator');

function norm(floor) {
  const rooms = [];
  for (let gy = 0; gy < 6; gy++) {
    for (let gx = 0; gx < 6; gx++) {
      const r = floor.rooms[gy]?.[gx];
      if (!r) continue;
      rooms.push(JSON.parse(JSON.stringify(r, (k, v) => (k === 'uid' || k === 'instanceId' ? undefined : v))));
    }
  }
  return { modifier: floor.modifier, seed: floor.seed, rooms };
}

const dates = process.argv.slice(2);
const out = {};
for (const dateStr of dates) {
  const [y, m, d] = dateStr.split('-').map(Number);
  const dateNum = y * 10000 + m * 100 + d;
  const perLevel = [];
  for (let lvl = 0; lvl < 7; lvl++) {
    const seed = deriveSeed(dateNum, lvl + 1, 0x9e3779b9);
    const floor = DungeonGenerator.generateFloor(lvl, seed, 1);
    perLevel.push({ seed, floor: norm(floor) });
  }
  out[dateStr] = perLevel;
}
fs.writeFileSync(process.env.OUT || 'ref.json', JSON.stringify(out));
console.log('wrote', Object.keys(out).length, 'days');
