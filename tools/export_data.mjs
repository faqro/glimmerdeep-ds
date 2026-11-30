import fs from 'node:fs';
import path from 'node:path';
import { stripTypeScriptTypes } from 'node:module';

const SRC_DATA = 'C:/Users/faraa/OneDrive/Desktop/glimmerdeep/src/data';
const OUT_DATA = 'C:/Users/faraa/OneDrive/Desktop/glimmerdeep-ds/source/data';
fs.mkdirSync(OUT_DATA, { recursive: true });

function loadTsData(file) {
  const src = fs.readFileSync(path.join(SRC_DATA, file), 'utf8');
  const stripped = stripTypeScriptTypes(src, { mode: 'transform' });
  const exported = [];
  const body = stripped
    .replace(/^import\s+[\s\S]*?from\s+['"][^'"]+['"];?\s*$/gm, '')
    .replace(/^export\s+(const|let|var|function)\s+([A-Za-z0-9_]+)/gm, (_, kw, name) => {
      exported.push(name);
      return `${kw} ${name}`;
    });
  const code = body + '\n' + exported.map((n) => `exports.${n} = ${n};`).join('\n');
  const mod = { exports: {} };
  new Function('exports', 'require', 'module', code)(mod.exports, () => ({}), mod);
  return mod.exports;
}

const esc = (s) => String(s ?? '').replace(/\\/g, '\\\\').replace(/"/g, '\\"').replace(/\n/g, ' ');

function rgb24ToBgr15(hex) {
  const r = ((hex >> 16) & 0xff) >> 3;
  const g = ((hex >> 8) & 0xff) >> 3;
  const b = (hex & 0xff) >> 3;
  return (b << 10) | (g << 5) | r;
}

// 1. Biomes & Modifiers
{
  const { BIOMES, LEVEL_MODIFIERS } = loadTsData('biomes.ts');
  const lines = [
    '#pragma once',
    '#include <cstdint>',
    '#include <array>',
    '',
    'namespace Data {',
    '',
    'enum class LevelModifierId : uint8_t {',
    ...LEVEL_MODIFIERS.map((m, i) => `    ${m.id} = ${i},`),
    '    COUNT',
    '};',
    '',
    'struct LevelModifierDef {',
    '    LevelModifierId id;',
    '    const char* name;',
    '    const char* description;',
    '};',
    '',
    `inline constexpr std::array<LevelModifierDef, ${LEVEL_MODIFIERS.length}> LEVEL_MODIFIERS = {{`,
    ...LEVEL_MODIFIERS.map((m) => `    { LevelModifierId::${m.id}, "${esc(m.name)}", "${esc(m.description)}" },`),
    '}};',
    '',
    'enum class HazardKind : uint8_t { bramble, crystal_spike, spore_pool, acid_pool, cursed_tile, void_rift };',
    '',
    'struct BiomeDef {',
    '    const char* id;',
    '    int level;',
    '    const char* name;',
    '    const char* subtitle;',
    '    uint16_t floorDark15;',
    '    uint16_t floorLight15;',
    '    uint16_t wallDark15;',
    '    uint16_t wallTop15;',
    '    uint16_t accent15;',
    '    uint16_t ambientGlow15;',
    '    const char* enemyPool[8];',
    '    int enemyPoolCount;',
    '    const char* elitePool[4];',
    '    int elitePoolCount;',
    '    const char* bossId;',
    '    HazardKind hazardKind;',
    '    const char* loreSnippet;',
    '};',
    '',
    `inline constexpr std::array<BiomeDef, ${BIOMES.length}> BIOMES = {{`,
  ];
  for (const b of BIOMES) {
    const ep = [...b.enemyPool, ...Array(8 - b.enemyPool.length).fill(null)]
      .slice(0, 8)
      .map((x) => (x ? `"${x}"` : 'nullptr'))
      .join(', ');
    const elp = [...b.elitePool, ...Array(4 - b.elitePool.length).fill(null)]
      .slice(0, 4)
      .map((x) => (x ? `"${x}"` : 'nullptr'))
      .join(', ');
    lines.push(
      `    { "${b.id}", ${b.level}, "${esc(b.name)}", "${esc(b.subtitle)}", ` +
      `0x${rgb24ToBgr15(b.floorDark).toString(16)}, 0x${rgb24ToBgr15(b.floorLight).toString(16)}, ` +
      `0x${rgb24ToBgr15(b.wallDark).toString(16)}, 0x${rgb24ToBgr15(b.wallTop).toString(16)}, ` +
      `0x${rgb24ToBgr15(b.accent).toString(16)}, 0x${rgb24ToBgr15(b.ambientGlow).toString(16)}, ` +
      `{ ${ep} }, ${b.enemyPool.length}, { ${elp} }, ${b.elitePool.length}, ` +
      `"${b.bossId}", HazardKind::${b.hazardKind}, "${esc(b.loreSnippet)}" },`
    );
  }
  lines.push('}};', '', '} // namespace Data', '');
  fs.writeFileSync(path.join(OUT_DATA, 'biomes.hpp'), lines.join('\n'));
}

// 2. Weapons
{
  const { WEAPONS } = loadTsData('weapons.ts');
  const list = Object.values(WEAPONS);
  const styles = [...new Set(list.map((w) => w.style))];
  const lines = [
    '#pragma once',
    '#include <cstdint>',
    '#include <array>',
    '#include <string_view>',
    '',
    'namespace Data {',
    '',
    'enum class Rarity : uint8_t { common, uncommon, rare, super_rare, secret };',
    'enum class WeaponStyle : uint8_t {',
    ...styles.map((s) => `    ${s},`),
    '};',
    '',
    'struct WeaponDef {',
    '    const char* id;',
    '    const char* name;',
    '    Rarity rarity;',
    '    const char* description;',
    '    WeaponStyle style;',
    '    int damageQ4;',
    '    int maxUses;',
    '    int cooldownMs;',
    '    int range;',
    '    int staminaCost;',
    '    int projectileSpeed;',
    '    const char* iconKey;',
    '    uint16_t color15;',
    '    int price;',
    '    bool merchantOnly;',
    '};',
    '',
    `inline constexpr std::array<WeaponDef, ${list.length}> WEAPONS = {{`,
  ];
  for (const w of list) {
    lines.push(
      `    { "${w.id}", "${esc(w.name)}", Rarity::${w.rarity}, "${esc(w.description)}", WeaponStyle::${w.style}, ` +
      `${Math.max(1, Math.round(w.damage * 4))}, ${w.maxUses}, ${w.cooldownMs}, ${w.range}, ${w.staminaCost}, ${w.projectileSpeed ?? 0}, ` +
      `"${w.iconKey}", 0x${rgb24ToBgr15(w.color).toString(16)}, ${w.price ?? 0}, ${Boolean(w.merchantOnly)} },`
    );
  }
  lines.push(
    '}};',
    '',
    'inline const WeaponDef* findWeapon(std::string_view id) {',
    '    for (const auto& w : WEAPONS) if (id.data() == w.id) return &w; // callers normally pass the table\'s own pointer',
    '    for (const auto& w : WEAPONS) if (id == w.id) return &w;',
    '    return nullptr;',
    '}',
    '',
    '} // namespace Data',
    ''
  );
  fs.writeFileSync(path.join(OUT_DATA, 'weapons.hpp'), lines.join('\n'));
}

// 3. Consumables, Artifacts & Status Effects
{
  const { CONSUMABLES, ARTIFACTS, STATUS_EFFECTS } = loadTsData('items.ts');
  const cons = Object.values(CONSUMABLES);
  const arts = Object.values(ARTIFACTS);
  const statuses = Object.entries(STATUS_EFFECTS);
  const lines = [
    '#pragma once',
    '#include <cstdint>',
    '#include <array>',
    '#include <string_view>',
    '#include "weapons.hpp"',
    '',
    'namespace Data {',
    '',
    'enum class ArtifactTrigger : uint8_t { dodge, hit, level, room_clear, elite_kill };',
    'enum class StatusEffectId : uint8_t {',
    ...statuses.map(([k]) => `    ${k},`),
    '    COUNT',
    '};',
    '',
    'struct ConsumableDef {',
    '    const char* id;',
    '    const char* name;',
    '    Rarity rarity;',
    '    const char* description;',
    '    int maxUses;',
    '    const char* iconKey;',
    '    int price;',
    '    bool merchantOnly;',
    '};',
    '',
    'struct ArtifactDef {',
    '    const char* id;',
    '    const char* name;',
    '    Rarity rarity;',
    '    const char* description;',
    '    int maxUses;',
    '    ArtifactTrigger triggerType;',
    '    const char* iconKey;',
    '    int price;',
    '    bool merchantOnly;',
    '};',
    '',
    'struct StatusEffectMeta {',
    '    StatusEffectId id;',
    '    const char* name;',
    '    bool isPositive;',
    '    uint16_t color15;',
    '};',
    '',
    `inline constexpr std::array<ConsumableDef, ${cons.length}> CONSUMABLES = {{`,
    ...cons.map((c) =>
      `    { "${c.id}", "${esc(c.name)}", Rarity::${c.rarity}, "${esc(c.description)}", ${c.maxUses}, "${c.iconKey}", ${c.price}, ${Boolean(c.merchantOnly)} },`
    ),
    '}};',
    '',
    `inline constexpr std::array<ArtifactDef, ${arts.length}> ARTIFACTS = {{`,
    ...arts.map((a) =>
      `    { "${a.id}", "${esc(a.name)}", Rarity::${a.rarity}, "${esc(a.description)}", ${a.maxUses}, ArtifactTrigger::${a.triggerType}, "${a.iconKey}", ${a.price}, ${Boolean(a.merchantOnly)} },`
    ),
    '}};',
    '',
    `inline constexpr std::array<StatusEffectMeta, ${statuses.length}> STATUS_EFFECTS = {{`,
    ...statuses.map(([k, v]) =>
      `    { StatusEffectId::${k}, "${esc(v.label || k)}", ${Boolean(v.isPositive)}, 0x${rgb24ToBgr15(v.color ?? 0xffffff).toString(16)} },`
    ),
    '}};',
    '',
    'inline const ConsumableDef* findConsumable(std::string_view id) {',
    '    for (const auto& c : CONSUMABLES) if (id.data() == c.id) return &c;',
    '    for (const auto& c : CONSUMABLES) if (id == c.id) return &c;',
    '    return nullptr;',
    '}',
    'inline const ArtifactDef* findArtifact(std::string_view id) {',
    '    for (const auto& a : ARTIFACTS) if (id.data() == a.id) return &a;',
    '    for (const auto& a : ARTIFACTS) if (id == a.id) return &a;',
    '    return nullptr;',
    '}',
    '',
    '} // namespace Data',
    ''
  ];
  fs.writeFileSync(path.join(OUT_DATA, 'items.hpp'), lines.join('\n'));
}

// 4. Enemies & Bosses
{
  const { ENEMIES, BOSSES } = loadTsData('enemies.ts');
  const enemies = Object.values(ENEMIES);
  const bosses = Object.values(BOSSES);
  const lines = [
    '#pragma once',
    '#include <cstdint>',
    '#include <array>',
    '#include <string_view>',
    '',
    'namespace Data {',
    '',
    'enum class EnemyBehavior : uint8_t { chase, orbit, strafe, charge, ambush, zone, shielded };',
    '',
    'struct EnemyDef {',
    '    const char* id;',
    '    const char* name;',
    '    int hp;',
    '    int speed;',
    '    int damage;',
    '    EnemyBehavior behavior;',
    '    const char* spriteKey;',
    '    bool isElite;',
    '    int attackCooldownMs;',
    '    int shardDrop;',
    '    uint16_t projectileColor15;',
    '    bool hasProjectileColor;',
    '};',
    '',
    'struct BossDef {',
    '    const char* id;',
    '    const char* name;',
    '    const char* subtitle;',
    '    int hp;',
    '    int speed;',
    '    int damage;',
    '    const char* spriteKey;',
    '    uint16_t accent15;',
    '};',
    '',
    `inline constexpr std::array<EnemyDef, ${enemies.length}> ENEMIES = {{`,
    ...enemies.map((e) =>
      `    { "${e.id}", "${esc(e.name)}", ${e.hp}, ${Math.round(e.speed)}, ${e.damage}, EnemyBehavior::${e.behavior}, "${e.spriteKey}", ${Boolean(e.isElite)}, ${e.attackCooldownMs ?? 1500}, ${e.shardDrop}, 0x${rgb24ToBgr15(e.projectileColor ?? 0xffffff).toString(16)}, ${e.projectileColor !== undefined} },`
    ),
    '}};',
    '',
    `inline constexpr std::array<BossDef, ${bosses.length}> BOSSES = {{`,
    ...bosses.map((b) =>
      `    { "${b.id}", "${esc(b.name)}", "${esc(b.subtitle)}", ${b.hp}, ${Math.round(b.speed)}, ${b.damage}, "${b.spriteKey}", 0x${rgb24ToBgr15(b.accentColor).toString(16)} },`
    ),
    '}};',
    '',
    'inline const EnemyDef* findEnemy(std::string_view id) {',
    '    for (const auto& e : ENEMIES) if (id.data() == e.id) return &e;',
    '    for (const auto& e : ENEMIES) if (id == e.id) return &e;',
    '    return nullptr;',
    '}',
    'inline const BossDef* findBoss(std::string_view id) {',
    '    for (const auto& b : BOSSES) if (id.data() == b.id) return &b;',
    '    for (const auto& b : BOSSES) if (id == b.id) return &b;',
    '    return nullptr;',
    '}',
    '',
    '} // namespace Data',
    ''
  ];
  fs.writeFileSync(path.join(OUT_DATA, 'enemies.hpp'), lines.join('\n'));
}

// 5. Room Templates
{
  const { ROOM_TEMPLATES } = loadTsData('roomTemplates.ts');
  const lines = [
    '#pragma once',
    '#include <cstdint>',
    '#include <array>',
    '',
    'namespace Data {',
    '',
    'struct TilePos { int8_t tx; int8_t ty; };',
    'struct PropPos { int8_t tx; int8_t ty; bool isLantern; };',
    '',
    'struct RoomTemplate {',
    '    int id;',
    '    TilePos pillars[12]; int pillarCount;',
    '    TilePos hazards[24]; int hazardCount;',
    '    TilePos spikes[16]; int spikeCount;',
    '    TilePos crates[8]; int crateCount;',
    '    PropPos props[8]; int propCount;',
    '};',
    '',
    `inline constexpr std::array<RoomTemplate, ${ROOM_TEMPLATES.length}> ROOM_TEMPLATES = {{`,
  ];
  const pad = (arr, max, fmt, blank = '{0,0}') => {
    const out = [];
    for (let i = 0; i < max; i++) out.push(i < arr.length ? fmt(arr[i]) : blank);
    return `{ ${out.join(', ')} }, ${Math.min(arr.length, max)}`;
  };
  for (const t of ROOM_TEMPLATES) {
    lines.push(
      `    { ${t.id}, ` +
      pad(t.pillars, 12, (p) => `{${p.tx},${p.ty}}`) + ', ' +
      pad(t.hazards, 24, (p) => `{${p.tx},${p.ty}}`) + ', ' +
      pad(t.spikes, 16, (p) => `{${p.tx},${p.ty}}`) + ', ' +
      pad(t.crates, 8, (p) => `{${p.tx},${p.ty}}`) + ', ' +
      pad(t.props, 8, (p) => `{${p.tx},${p.ty},${p.kind === 'lantern'}}`, '{0,0,false}') + ' },'
    );
  }
  lines.push('}};', '', '} // namespace Data', '');
  fs.writeFileSync(path.join(OUT_DATA, 'room_templates.hpp'), lines.join('\n'));
}

console.log('Generated all C++ data headers in source/data/.');
