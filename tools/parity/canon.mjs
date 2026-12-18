import fs from 'node:fs';

const DIR = { north: 0, south: 1, east: 2, west: 3 };
const b = (v) => (v ? 1 : 0);

export function canon(day, lvl, entry) {
  const L = [];
  const f = entry.floor;
  L.push(`FLOOR ${day} L${lvl} seed=${entry.seed} mod=${f.modifier}`);
  for (const r of f.rooms) {
    const c = r.connections || {};
    L.push(
      `ROOM ${r.gx},${r.gy} ${r.type} seed=${r.seed} tpl=${r.templateId} conn=${b(c.north)}${b(c.south)}${b(c.east)}${b(c.west)} sec=${b(c.secretNorth)}${b(c.secretSouth)}${b(c.secretEast)}${b(c.secretWest)} wh=${r.widthTiles ?? 11}x${r.heightTiles ?? 11} vis=${b(r.visited)} clr=${b(r.cleared)} lock=${b(r.doorsLocked)} revealed=${b(r.secretRevealed)} boss=${b(r.bossDefeated)} heal=${b(r.healingUsed)} evUsed=${b(r.eventUsed)} ev=${r.eventKind ?? '-'} pk=${r.puzzleKind ?? '-'} solved=${b(r.puzzleSolved)}`
    );
    if (r.type === 'merchant') L.push(`  MID ${r.merchantId ?? 0}`);
    for (const e of r.enemies || []) L.push(`  E ${e.defId} ${e.x},${e.y} hp=${e.hp}/${e.maxHp} alive=${b(e.alive)} elite=${b(e.isElite)}`);
    for (const l of r.loot || []) L.push(`  L ${l.kind} ${l.x},${l.y} item=${l.itemId ?? '-'} amt=${l.amount ?? 1} bonus=${l.bonusItemId ?? '-'} uses=${l.uses ?? 0} col=${b(l.collected)}`);
    for (const s of r.shopStock || []) L.push(`  S ${s.itemId} ${s.price} sold=${b(s.sold)}`);
    for (const o of r.puzzleObstacles || []) L.push(`  O ${o.tx},${o.ty}`);
    for (const p of r.puzzlePlates || []) L.push(`  PL ${p.tx},${p.ty} order=${p.order} act=${b(p.activated)}`);
    if (r.puzzleBeam) {
      const q = r.puzzleBeam;
      L.push(`  BEAM em=${q.emitterTx},${q.emitterTy} dir=${DIR[q.emitterDir]} tg=${q.targetTx},${q.targetTy}`);
      for (const m of q.mirrors) L.push(`  M ${m.tx},${m.ty} ${m.orientation === 'slash' ? 1 : 0}`);
    }
    if (r.puzzleBlock) {
      for (const k of r.puzzleBlock.blocks) L.push(`  BLK ${k.tx},${k.ty} init=${k.initialTx},${k.initialTy}`);
      for (const g of r.puzzleBlock.goals) L.push(`  G ${g.tx},${g.ty}`);
      L.push(`  RESET ${r.puzzleBlock.resetTx},${r.puzzleBlock.resetTy}`);
    }
    for (const t of r.puzzleLights || []) L.push(`  LT ${t.tx},${t.ty} g=${t.gx},${t.gy} lit=${b(t.lit)}`);
    if (r.puzzleSimon) {
      L.push(`  SIMON ${r.puzzleSimon.sequence.join(',')} prog=${r.puzzleSimon.progress}`);
      for (const u of r.puzzleSimon.runes) L.push(`  RUNE ${u.idx} ${u.tx},${u.ty}`);
    }
    for (const h of r.hallwayDoors || [])
      L.push(`  HD ${DIR[h.dir]} ${h.tx},${h.ty} -> ${h.targetGx},${h.targetGy} spawn=${h.spawnX},${h.spawnY} ret=${h.returnX},${h.returnY} gate=${b(h.isBossGate)}`);
    for (const p of r.pillars || []) L.push(`  PIL ${p.tx},${p.ty}`);
  }
  return L.join('\n');
}

if (process.argv[2]) {
  const ref = JSON.parse(fs.readFileSync(process.argv[2], 'utf8'));
  const lines = [];
  for (const day of Object.keys(ref)) ref[day].forEach((e, lvl) => lines.push(canon(day, lvl, e)));
  fs.writeFileSync(process.argv[3], lines.join('\n') + '\n');
}
