// Consumables, artifacts, star bombs, status effects, floor-item pickup/drop rules.
// Included from game_scene.cpp (shares its statics); mirrors GameScene.ts useConsumable/triggerStarBomb/killEnemy loot/etc.

// ---------------------------------------------------------------------------------------------
// Local state
// ---------------------------------------------------------------------------------------------
struct StarBombFx {
    bool active = false;
    int16_t x = 0;
    int16_t y = 0;
    int16_t ageMs = 0;
    uint32_t seed = 0;
};
static constexpr int MAX_BOMB_FX = 3;
static StarBombFx s_bombFx[MAX_BOMB_FX];
static int s_chaosBoltMs = 0;
static int s_chaosBoltX = 0, s_chaosBoltY = 0;
static uint32_t s_itemRng = 0x2545F491u;
static int s_decoyAgeMs[MAX_DECOYS];

enum ItemTint : uint8_t { TINT_PINK, TINT_TEAL, TINT_GOLD, TINT_CYAN, TINT_VIOLET, TINT_ORANGE, TINT_WHITE };

static int itemRand(int n) {
    s_itemRng ^= (s_frame * 2654435761u) + s_player.runElapsedMs + 0x9E3779B9u;
    if (s_itemRng == 0) s_itemRng = 0x2545F491u;
    s_itemRng ^= s_itemRng << 13;
    s_itemRng ^= s_itemRng >> 17;
    s_itemRng ^= s_itemRng << 5;
    return (int)((s_itemRng >> 8) % (uint32_t)n);
}

// Scales an old Crystal Shard amount to 1/3 of its value. The whole part is always given and the
// remainder becomes a chance for one more shard, so the average equals oldAmount / 3.
static int scaleShardAmount(int oldAmount) {
    if (oldAmount <= 0) return 0;
    int whole = oldAmount / SHARD_YIELD_DIVISOR;
    int rem = oldAmount % SHARD_YIELD_DIVISOR;
    return whole + (rem > 0 && itemRand(SHARD_YIELD_DIVISOR) < rem ? 1 : 0);
}

static SeededRandom itemSeededRng() {
    itemRand(2);
    return SeededRandom(s_itemRng);
}

// Closest sprite palette slot for a Phaser tint colour (slot 3 gold/orange, 4 violet/blue, 5 green, 6 magenta, 1 white).
static uint8_t tintPal(ItemTint t) {
    switch (t) {
        case TINT_PINK: return 6;
        case TINT_TEAL: return 5;
        case TINT_GOLD:
        case TINT_ORANGE: return 3;
        case TINT_VIOLET:
        case TINT_CYAN: return 4;
        case TINT_WHITE: return 1;
    }
    return 0;
}

// Phaser spawnParticles(x, y, color, count) with its exact 0xRRGGBB colour.
static void itemBurst(int x, int y, uint32_t color, int count) {
    spawnBurst(x, y, color, count);
}

// Phaser synth sfx (heal/unlock/break) have no DS wav; closest existing samples.
static void sfxHeal() { g_audio.playSfx(SfxId::heal); }
static void sfxPickup() { g_audio.playSfx(SfxId::pickup); }
static void sfxUnlock() { g_audio.playSfx(SfxId::unlock); }
static void sfxBreak() { g_audio.playSfx(SfxId::break_item); }
static void sfxShoot() { g_audio.playSfx(SfxId::shoot); }

static void healPlayer(int amount) {
    healHp(amount);
}

static int wrapBrad(int a) {
    a &= (BRAD_FULL - 1);
    return a > BRAD_HALF ? a - BRAD_FULL : a;
}

// GameScene.isPointInSolidWall: border margin of 22px, walls/crates block within 13px of their centre.
static bool itemPointSolid(const RoomData& r, int x, int y) {
    int roomW = r.widthTiles * TILE_SIZE, roomH = r.heightTiles * TILE_SIZE;
    int maxX = std::max(154, roomW - 22), maxY = std::max(154, roomH - 22);
    if (x < 22 || x > maxX || y < 22 || y > maxY) return true;
    for (int ty = (y - 13) / TILE_SIZE; ty <= (y + 13) / TILE_SIZE; ty++) {
        for (int tx = (x - 13) / TILE_SIZE; tx <= (x + 13) / TILE_SIZE; tx++) {
            int cx = tx * TILE_SIZE + 8, cy = ty * TILE_SIZE + 8;
            if (std::abs(x - cx) < 13 && std::abs(y - cy) < 13 && isTileSolid(r, tx, ty)) return true;
        }
    }
    return false;
}

// The room's outer boundary for Blink Scroll: the 22px edge margin and the ring of border wall tiles (not interior walls, blocks or crates).
static bool itemPointInExteriorWall(const RoomData& r, int x, int y) {
    int roomW = r.widthTiles * TILE_SIZE, roomH = r.heightTiles * TILE_SIZE;
    int maxX = std::max(154, roomW - 22), maxY = std::max(154, roomH - 22);
    if (x < 22 || x > maxX || y < 22 || y > maxY) return true;
    for (int ty = (y - 13) / TILE_SIZE; ty <= (y + 13) / TILE_SIZE; ty++) {
        for (int tx = (x - 13) / TILE_SIZE; tx <= (x + 13) / TILE_SIZE; tx++) {
            if (tx != 0 && ty != 0 && tx != r.widthTiles - 1 && ty != r.heightTiles - 1) continue;
            int cx = tx * TILE_SIZE + 8, cy = ty * TILE_SIZE + 8;
            if (std::abs(x - cx) < 13 && std::abs(y - cy) < 13 && isTileSolid(r, tx, ty)) return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------------------------
// Loot spawning / crates
// ---------------------------------------------------------------------------------------------
static LootSpawn* addLoot(RoomData& r, LootKind kind, int x, int y, const char* itemId = nullptr, int amount = 1, int uses = 0) {
    int roomW = r.widthTiles * TILE_SIZE, roomH = r.heightTiles * TILE_SIZE;
    int cx = clampInt(x, 24, std::max(24, roomW - 24));
    int cy = clampInt(y, 24, std::max(24, roomH - 24));
    int slot = -1;
    for (int i = 0; i < r.lootCount; i++) {
        if (r.loot[i].collected && r.loot[i].kind != LootKind::chest) { slot = i; break; }
    }
    if (slot < 0) {
        if (r.lootCount >= MAX_ROOM_LOOT) return nullptr;
        slot = r.lootCount++;
    }
    LootSpawn& l = r.loot[slot];
    l.kind = kind;
    l.x = (int16_t)cx;
    l.y = (int16_t)cy;
    l.itemId = itemId;
    l.iconIdx = -1;
    l.amount = (int16_t)amount;
    l.collected = false;
    l.bonusItemId = nullptr;
    l.uses = (int16_t)uses;
    netTagLoot(r, slot);
    return &l;
}

static void spawnPersistentFloorItem(const char* itemId, int x, int y, int uses) {
    addLoot(curRoom(), LootKind::item, x, y, itemId, 1, uses);
}

// Unbroken crate positions of the current room (template crates, tutorial step 4, test room row).
static int collectCrates(RoomData& r, int outIdx[], int outX[], int outY[]) {
    int n = 0;
    forEachRoomCrate(r, [&](int i, int tx, int ty) {
        if (r.brokenCratesMask & (1u << i)) return false;
        outIdx[n] = i; outX[n] = tx * TILE_SIZE + 8; outY[n] = ty * TILE_SIZE + 8; n++;
        return false;
    });
    return n;
}

// GameScene.smashCrate loot rule: Moth Crown => 25% heart, otherwise 40% (1/3 outside tutorial) for 1 shard.
static void spawnCrateLoot(RoomData& r, int cx, int cy) {
    bool mothCrown = hasArtifact(s_player, "moth_crown") >= 0;
    // The tutorial teaches crate smashing for shards, so it keeps the old 40% drop chance.
    bool dropShard = r.isTutorial ? (itemRand(100) < 40) : (itemRand(100 * SHARD_YIELD_DIVISOR) < 40);
    if (mothCrown && itemRand(100) < 25) {
        addLoot(r, LootKind::heart, cx, cy);
    } else if (dropShard) {
        addLoot(r, LootKind::shard, cx, cy, nullptr, 1);
    }
}

static void smashCrateAt(RoomData& r, int idx, int cx, int cy) {
    r.brokenCratesMask |= (1u << idx);
    netOnCrateBroken(r, cx, cy);
    itemBurst(cx, cy, 0xb08968, 5);
    spawnCrateLoot(r, cx, cy);
}

// ---------------------------------------------------------------------------------------------
// Enemy helpers
// ---------------------------------------------------------------------------------------------
static void placeEnemy(EnemySpawn& e, int x, int y) {
    e.x = (int16_t)x; e.y = (int16_t)y;
    e.xFx = toFx(x); e.yFx = toFx(y);
}

// ---------------------------------------------------------------------------------------------
// Secret walls / star bomb
// ---------------------------------------------------------------------------------------------
static bool isNearClosedSecretWall(int x, int y) {
    const RoomData& r = curRoom();
    if (r.secretRevealed || r.anvilWall) return false;
    return (r.secretN && y < 44) || (r.secretS && y > 132) || (r.secretW && x < 44) || (r.secretE && x > 132);
}

static bool tryOpenAdjacentSecretWall(int x, int y) {
    if (!isNearClosedSecretWall(x, y)) return false;
    RoomData& r = curRoom();
    r.secretRevealed = true;
    netOnSecret(r, "wall");
    sfxUnlock();
    itemBurst(x, y, 0xffe066, 12);
    showToast("Secret passage opened!", Gfx::COL_YELLOW);
    buildRoomTilemap();
    return true;
}

static bool useWanderingEyeWallBreak(int slotIdx) {
    auto& it = s_player.inventory[slotIdx];
    if (it.empty() || std::string_view(it.id) != "wandering_eye") return false;
    if (!tryOpenAdjacentSecretWall(toInt(s_player.xFx), toInt(s_player.yFx))) {
        showToast("Stand near a cracked secret wall!", Gfx::COL_YELLOW);
        return false;
    }
    if (consumeUse(s_player, slotIdx, 1)) {
        sfxBreak();
        showToast("Wandering Eye shattered!", Gfx::COL_YELLOW);
    }
    redrawSubScreen();
    return true;
}

// Shared blast for the Star Bomb and the Decoy Plush. A Decoy Plush blast passes opensSecretWalls = false,
// so it damages enemies and crates but never opens a cracked secret wall.
static void triggerStarBomb(int x, int y, bool opensSecretWalls, bool visualOnly) {
    RoomData& r = curRoom();
    g_audio.playSfx(SfxId::explosion);
    triggerShake(180, 4);

    int slot = 0;
    for (int i = 0; i < MAX_BOMB_FX; i++) {
        if (!s_bombFx[i].active) { slot = i; break; }
        if (s_bombFx[i].ageMs > s_bombFx[slot].ageMs) slot = i;
    }
    s_bombFx[slot].active = true;
    s_bombFx[slot].x = (int16_t)x;
    s_bombFx[slot].y = (int16_t)y;
    s_bombFx[slot].ageMs = 0;
    s_bombFx[slot].seed = s_frame * 2654435761u + (uint32_t)(x * 31 + y * 17);

    // A teammate's bomb only shows here; their own game applies the damage and breaks the walls
    if (visualOnly) return;

    for (int i = 0; i < r.enemyCount; i++) {
        if (r.enemies[i].alive && iDistSq(r.enemies[i].x - x, r.enemies[i].y - y) <= 68 * 68) {
            damageEnemy(r, r.enemies[i], 10 * 4);
        }
    }

    int cIdx[16], cX[16], cY[16];
    int nCrates = collectCrates(r, cIdx, cX, cY);
    for (int i = 0; i < nCrates; i++) {
        if (iDistSq(cX[i] - x, cY[i] - y) <= 68 * 68) smashCrateAt(r, cIdx[i], cX[i], cY[i]);
    }
    if (nCrates > 0) buildRoomTilemap();

    bool opened = opensSecretWalls ? tryOpenAdjacentSecretWall(x, y) : false;
    if (opensSecretWalls && !opened && r.isTutorial && r.tutorialStep == 7 && !r.secretRevealed) {
        bool hasBomb = false;
        for (int i = 0; i < MAX_INV_SLOTS; i++) {
            if (!s_player.inventory[i].empty() && std::string_view(s_player.inventory[i].id) == "star_bomb") hasBomb = true;
        }
        if (!hasBomb) {
            InventoryItem freeBomb = createItemInstance("star_bomb");
            if (!freeBomb.empty()) {
                g_save.discoverItem("star_bomb");
                addItemToSlots(s_player, freeBomb);
                showToast("Missed wall! Free Star Bomb given.", Gfx::COL_YELLOW);
                redrawSubScreen();
            }
        }
    }
}

// ---------------------------------------------------------------------------------------------
// Inventory floor rules
// ---------------------------------------------------------------------------------------------
// Phaser item pickup: swap rule from addItemToSlots; the replaced item drops at the player's feet.
static void pickupFloorItem(LootSpawn& l) {
    InventoryItem it = createItemInstance(l.itemId);
    if (it.empty()) return;
    if (l.uses > 0) it.uses = (int16_t)std::max(1, std::min((int)it.maxUses, (int)l.uses));
    g_save.discoverItem(l.itemId);
    SlotAddResult res = addItemToSlots(s_player, it);
    l.collected = true;
    netOnLootPickup(curRoom(), l);
    sfxPickup();
    char msg[96];
    std::snprintf(msg, sizeof(msg), "Picked up %s", it.name ? it.name : l.itemId);
    showToast(msg, Gfx::COL_YELLOW);
    if (res.replaced) {
        spawnPersistentFloorItem(res.item.id, toInt(s_player.xFx), toInt(s_player.yFx) + 10, res.item.uses);
    }
    redrawSubScreen();
}

static void openChest(RoomData& r, LootSpawn& l) {
    l.collected = true;
    netOnLootPickup(r, l);
    sfxUnlock();
    SeededRandom rng = itemSeededRng();
    const char* itemId = l.itemId ? l.itemId : rollRandomItemId(rng, true);
    int cx = l.x, cy = l.y;
    const char* bonus = l.bonusItemId;
    addLoot(r, LootKind::item, cx, cy + 14, itemId, 1, 0);
    if (bonus) addLoot(r, LootKind::item, cx + 14, cy + 10, bonus, 1, 0);
    int extra = scaleShardAmount((s_floor.modifier == Data::LevelModifierId::starfall) ? 6 : 3);
    addLoot(r, LootKind::shard, cx - 14, cy + 8, nullptr, extra);
}

// ---------------------------------------------------------------------------------------------
// Consumables
// ---------------------------------------------------------------------------------------------
static void useConsumable(int slotIdx) {
    InventoryItem& item = s_player.inventory[slotIdx];
    if (item.empty() || item.category != ItemCategory::consumable) return;
    RoomData& r = curRoom();
    std::string_view cid(item.id);
    int px = toInt(s_player.xFx), py = toInt(s_player.yFx);
    int roomW = r.widthTiles * TILE_SIZE, roomH = r.heightTiles * TILE_SIZE;
    bool lunar = (s_floor.modifier == Data::LevelModifierId::lunar_bloom);
    int16_t orbSpr = (int16_t)(Assets::findProjSprite("proj_orb") - Assets::PROJ_BASE);
    char msg[64];

    // Effects the other players see, sent as an `attack` event with the item id (the ones with positions send them below)
    static constexpr const char* kSharedFx[] = { "heartdew_potion", "fairy_dust", "moonmilk", "starlight_brew", "starlight_flask", "everheart_elixir",
                                                  "titan_shroom", "lucky_backpack", "gravity_jar", "chrono_hourglass", "decoy_plush", "pocket_watch",
                                                  "firebreathing" };
    for (const char* id : kSharedFx) {
        if (cid == id) netBroadcastItemFx(item.id);
    }

    if (cid == "heartdew_potion") {
        int heal = lunar ? 6 : 4;
        healPlayer(heal);
        sfxHeal();
        itemBurst(px, py, 0xff5d8f, 8);
        std::snprintf(msg, sizeof(msg), "+%d HP!", heal);
        showToast(msg, Gfx::COL_ROSE);
    } else if (cid == "syringe" && netAllyInRoom()) {
        // With a teammate in the room the syringe is thrown and heals whoever it hits (Phaser healsAlly shot)
        const int16_t spr = (int16_t)(Assets::findItemIcon("item_syringe") - Assets::PROJ_BASE);
        sfxShoot();
        s_consumableShot = true;
        spawnPlayerProj(s_player.aimAngle, 240, 0, 1400, 0, false, false, false, spr);
        s_consumableShot = false;
        for (auto& pr : s_projs) {
            if (pr.active && !pr.visualOnly && pr.projSpriteIdx == spr) pr.healAmount = (int8_t)(lunar ? 5 : 3);
        }
        netBroadcastItemFx("syringe_shot");
    } else if (cid == "syringe") {
        int heal = lunar ? 5 : 3;
        healPlayer(heal);
        sfxHeal();
        itemBurst(px, py, 0x66ffd9, 8);
        std::snprintf(msg, sizeof(msg), "+%d HP!", heal);
        showToast(msg, Gfx::COL_MINT);
    } else if (cid == "fairy_dust") {
        s_player.stamina = (int16_t)std::min((int)s_player.maxStamina, s_player.stamina + 200);
        addStatus(s_player, StatusId::moonblessed, 10000);
        sfxHeal();
        showToast("Moonblessed & +2 Stamina!", Gfx::COL_MINT);
    } else if (cid == "moonmilk") {
        s_player.shield = (int16_t)std::min(6, s_player.shield + 3);
        sfxPickup();
        showToast("+3 Moon Shield!", Gfx::COL_SKY);
    } else if (cid == "starlight_brew") {
        addStatus(s_player, StatusId::starward, 15000);
        sfxHeal();
        itemBurst(px, py, 0x6ef3ff, 10);
        showToast("Starward: Deflecting bolts (15s)!", Gfx::COL_SKY);
    } else if (cid == "firebreathing") {
        addStatus(s_player, StatusId::fireproof, 300000);
        s_player.statuses[(int)Data::StatusEffectId::burning].remainingMs = 0;
        s_player.statuses[(int)Data::StatusEffectId::acid_burning].remainingMs = 0;
        sfxHeal();
        itemBurst(px, py, 0xff7a1a, 12);
        showToast("Fireproof: immune to lava & acid (5m)!", Gfx::COL_ORANGE);
    } else if (cid == "starlight_flask") {
        setFullHp();
        addStatus(s_player, StatusId::starward, 15000);
        sfxHeal();
        itemBurst(px, py, 0xffe066, 14);
        showToast("Full Heal + 15s Starward!", Gfx::COL_YELLOW);
    } else if (cid == "everheart_elixir") {
        if (!hasStatus(s_player, StatusId::vitality)) {
            s_player.maxHp += 4;
            s_player.hp += 4;
        }
        addStatus(s_player, StatusId::vitality, 120000);
        sfxHeal();
        itemBurst(px, py, 0xff75c3, 12);
        showToast("+2 Max Hearts for 2m!", Gfx::COL_PINK);
    } else if (cid == "star_bomb") {
        g_audio.playSfx(SfxId::swing);
        s_consumableShot = true;
        spawnPlayerProj(s_player.aimAngle, 220, 0, 520, 0, false, false, false, orbSpr, true);
        s_consumableShot = false;
    } else if (cid == "pocket_fireworks") {
        sfxShoot();
        s_consumableShot = true;
        for (int k = 0; k < 16; k++) {
            spawnPlayerProj((int16_t)((k * BRAD_FULL) / 16), 210, 2 * 4, 1600, 1, false, false, false, orbSpr, false, false, false, false, false, false, false, false, false, false, -1, tintPal(TINT_PINK));
        }
        s_consumableShot = false;
    } else if (cid == "revive_totem") {
        if (netReviveAlly("revive_totem", 0, false)) {
            showToast("Revived your teammate!", Gfx::COL_YELLOW);
        } else {
            healPlayer(4);
            sfxHeal();
        }
    } else if (cid == "necromancy_altar") {
        if (netReviveAlly("necromancy_altar", 0, true)) {
            showToast("Necromancy Altar revived all allies!", Gfx::COL_VIOLET);
        } else {
            healPlayer(6);
            sfxHeal();
        }
    } else if (cid == "lucky_backpack") {
        auto isBladeStyle = [](Data::WeaponStyle st) {
            return st == Data::WeaponStyle::melee_arc || st == Data::WeaponStyle::heavy_sword ||
                   st == Data::WeaponStyle::echo_blade || st == Data::WeaponStyle::frost_blade ||
                   st == Data::WeaponStyle::venom_blade;
        };
        auto lowRarity = [](Data::Rarity rr) { return rr == Data::Rarity::common || rr == Data::Rarity::uncommon; };
        bool hasBlade = false;
        for (int i = 0; i < MAX_INV_SLOTS; i++) {
            const auto& isl = s_player.inventory[i];
            if (isl.empty() || isl.category != ItemCategory::weapon) continue;
            const auto* iw = Data::findWeapon(isl.id);
            if (iw && isBladeStyle(iw->style)) { hasBlade = true; break; }
        }
        const RoomData& curR = curRoom();
        const bool hasClosedCrackedWall = !curR.secretRevealed && !curR.anvilWall &&
                                          (curR.secretN || curR.secretS || curR.secretE || curR.secretW);
        const char* grantedId = "heartdew_potion";
        if (hasClosedCrackedWall) {
            grantedId = "star_bomb";
        } else if (netAnyAllyDown()) {
            grantedId = "revive_totem";
        } else if (s_player.hp <= 4) {
            grantedId = "heartdew_potion";
        } else if (!hasBlade) {
            const char* blades[40];
            int nb = 0;
            for (const auto& w : Data::WEAPONS) {
                if (lowRarity(w.rarity) && isBladeStyle(w.style) && nb < 40) blades[nb++] = w.id;
            }
            grantedId = nb > 0 ? blades[itemRand(nb)] : "moonblade";
        } else {
            const char* pool[128];
            int np = 0;
            for (const auto& w : Data::WEAPONS) if (lowRarity(w.rarity) && !w.merchantOnly && np < 128) pool[np++] = w.id;
            for (const auto& c : Data::CONSUMABLES) if (lowRarity(c.rarity) && !c.merchantOnly && np < 128) pool[np++] = c.id;
            for (const auto& a : Data::ARTIFACTS) if (lowRarity(a.rarity) && !a.merchantOnly && np < 128) pool[np++] = a.id;
            grantedId = np > 0 ? pool[itemRand(np)] : "heartdew_potion";
        }
        consumeUse(s_player, slotIdx, 1);
        InventoryItem granted = createItemInstance(grantedId);
        if (!granted.empty()) {
            g_save.discoverItem(grantedId);
            SlotAddResult res = addItemToSlots(s_player, granted);
            if (res.replaced) spawnPersistentFloorItem(res.item.id, px, py + 10, res.item.uses);
            sfxUnlock();
            itemBurst(px, py, 0xffe066, 12);
            std::snprintf(msg, sizeof(msg), "Lucky Backpack: %s!", granted.name);
            showToast(msg, Gfx::COL_YELLOW);
        }
        redrawSubScreen();
        return;
    } else if (cid == "blink_scroll") {
        int destX = px, destY = py;
        fx32 ac = fxCos(s_player.aimAngle), as = fxSin(s_player.aimAngle);
        for (int dist = 4; dist <= 68; dist += 4) {
            int cx = px + toInt(ac * dist), cy = py + toInt(as * dist);
            if (itemPointInExteriorWall(r, cx, cy)) break;
            if (itemPointSolid(r, cx, cy)) continue; // passes through interior walls, blocks and crates, lands only on open floor
            destX = cx; destY = cy;
        }
        netBroadcastItemFx("blink_scroll", px, py, destX, destY);
        itemBurst(px, py, 0xc084fc, 10);
        s_player.xFx = toFx(destX);
        s_player.yFx = toFx(destY);
        s_player.invulnMs = (int16_t)std::max((int)s_player.invulnMs, 350);
        itemBurst(destX, destY, 0x6ef3ff, 12);
        sfxPickup();
        showToast("Blink!", Gfx::COL_VIOLET);
    } else if (cid == "grappling_hook") {
        int aim = s_player.aimAngle;
        int bestIdx = -1;
        int bestScore = 0x7FFFFFFF;
        int bestDist = 0;
        for (int i = 0; i < r.enemyCount; i++) {
            if (!r.enemies[i].alive) continue;
            int dx = r.enemies[i].x - px, dy = r.enemies[i].y - py;
            int dSq = iDistSq(dx, dy);
            if (dSq > 140 * 140 || dSq < 14 * 14) continue;
            int d = iSqrt32(dSq);
            int diff = std::abs(wrapBrad(fxAtan2(dy, dx) - aim));
            if (diff < 3650) { // < 0.7 rad
                int score = d + (diff * 40) / 5215;
                if (score < bestScore) { bestScore = score; bestIdx = i; bestDist = d; }
            }
        }
        // An enemy right next to the player is not a grapple target: the hook flies on to the first wall and hits everything in its path
        if (bestIdx >= 0 && bestDist < 40) bestIdx = -1;
        int16_t targetAng = aim;
        int maxPull = iSqrt32(roomW * roomW + roomH * roomH);
        if (maxPull < 160) maxPull = 160;
        if (bestIdx >= 0) {
            int dx = r.enemies[bestIdx].x - px, dy = r.enemies[bestIdx].y - py;
            targetAng = fxAtan2(dy, dx);
            maxPull = std::max(12, iSqrt32(iDistSq(dx, dy)) - 10);
        }
        int destX = px, destY = py, hookX = px, hookY = py;
        bool wallHit = false;
        int stepSize = (bestIdx >= 0) ? 8 : 4;
        int clampMaxX = std::max(156, roomW - 20);
        int clampMaxY = std::max(156, roomH - 20);
        fx32 tc = fxCos(targetAng), ts = fxSin(targetAng);
        for (int step = (bestIdx >= 0) ? 12 : 4; step <= maxPull; step += stepSize) {
            int cx = clampInt(px + toInt(tc * step), 20, clampMaxX);
            int cy = clampInt(py + toInt(ts * step), 20, clampMaxY);
            if (itemPointSolid(r, cx, cy)) {
                wallHit = true;
                hookX = cx; hookY = cy;
                break;
            }
            destX = cx; destY = cy;
            hookX = cx; hookY = cy;
        }
        netBroadcastItemFx("grappling_hook", px, py, hookX, hookY, (bestIdx < 0 && wallHit) ? 1 : 0);
        s_grappleLineMs = 140;
        s_grappleX1 = px; s_grappleY1 = py;
        s_grappleX2 = hookX; s_grappleY2 = hookY;
        if (bestIdx < 0 && wallHit) itemBurst(hookX, hookY, 0xcbd5e1, 6);
        if (bestIdx >= 0 || wallHit) g_audio.playSfx(SfxId::grapple_hit);
        s_player.invulnMs = (int16_t)std::max((int)s_player.invulnMs, 400);
        s_grappleDurMs = std::max(30, iSqrt32(iDistSq(destX - px, destY - py)));
        s_grapplePullMs = s_grappleDurMs;
        s_grapplePathHit = 0;
        s_grappleStartX = px; s_grappleStartY = py;
        s_grappleDestX = destX; s_grappleDestY = destY;
        s_grappleTargetIdx = bestIdx;
        s_grappleWallHit = wallHit;
        s_grappleAng = targetAng;
        showToast(bestIdx >= 0 ? "Grapple Slam!" : wallHit ? "Grappled to Wall!" : "Grappled!", Gfx::COL_WHITE);
    } else if (cid == "gravity_jar") {
        itemBurst(px, py, 0x7c3aed, 16);
        sfxUnlock();
        triggerShake(100, 3);
        for (int i = 0; i < r.enemyCount; i++) {
            EnemySpawn& e = r.enemies[i];
            if (!e.alive || e.isBoss) continue;
            int dx = px - e.x, dy = py - e.y;
            int16_t a = fxAtan2(dy, dx);
            int d = iSqrt32(iDistSq(dx, dy));
            int pull = std::max(0, std::min(54, d - 18));
            int nx = clampInt(e.x + toInt(fxCos(a) * pull), 22, std::max(22, roomW - 22));
            int ny = clampInt(e.y + toInt(fxSin(a) * pull), 22, std::max(22, roomH - 22));
            const bool pulled = !itemPointSolid(r, nx, ny);
            if (pulled) placeEnemy(e, nx, ny);
            if (e.slowMs < 3500) e.slowMs = 3500;
            netEnemyMove(r, e, pulled ? nx : -1, pulled ? ny : -1);
        }
        showToast("Gravity Jar pulled foes in!", Gfx::COL_VIOLET);
    } else if (cid == "chaos_dice") {
        s_chaosDiceMs = 420;
        s_chaosDiceX = px;
        s_chaosDiceY = py;
        int roll = itemRand(4);
        if (roll != 3) netBroadcastItemFx("chaos_dice", px, py, -1, -1, roll);
        if (roll == 0) {
            int converted = 0;
            for (auto& pr : s_projs) {
                if (pr.active && !pr.fromPlayer) {
                    itemBurst(toInt(pr.xFx), toInt(pr.yFx), 0x66ffd9, 5);
                    pr.active = false;
                    converted++;
                }
            }
            if (converted > 0) healPlayer(1);
            s_chaosRingMs = 320; s_chaosRingMaxMs = 320;
            s_chaosRingX = px; s_chaosRingY = py;
            s_chaosRingStartR = 10; s_chaosRingEndR = 72;
            itemBurst(px, py, 0x66ffd9, 10);
            sfxHeal();
            showToast("Chaos: Bullets vanished!", Gfx::COL_MINT);
        } else if (roll == 1) {
            s_chaosRingMs = 240; s_chaosRingMaxMs = 240;
            s_chaosRingX = px; s_chaosRingY = py;
            s_chaosRingStartR = 6; s_chaosRingEndR = 26;
            itemBurst(px, py, 0xffe066, 8);
            sfxShoot();
            s_consumableShot = true;
            for (int k = 0; k < 12; k++) {
                spawnPlayerProj((int16_t)itemRand(BRAD_FULL), 195, 2 * 4, 1600, 2, false, false, false, orbSpr, false, false, false, false, false, false, false, false, false, false, -1, tintPal(TINT_GOLD));
            }
            s_consumableShot = false;
            showToast("Chaos: Bouncing Barrage!", Gfx::COL_YELLOW);
        } else if (roll == 2) {
            healPlayer(3);
            addStatus(s_player, StatusId::moonblessed, 10000);
            s_chaosRingMs = 340; s_chaosRingMaxMs = 340;
            s_chaosRingX = px; s_chaosRingY = py;
            s_chaosRingStartR = 8; s_chaosRingEndR = 30;
            itemBurst(px, py, 0xff75c3, 12);
            itemBurst(px, py, 0xffe066, 6);
            sfxHeal();
            showToast("Chaos: +3 HP & Moonblessed!", Gfx::COL_PINK);
        } else {
            int targetIdx = -1;
            for (int i = 0; i < r.enemyCount; i++) {
                if (r.enemies[i].alive) { targetIdx = i; break; }
            }
            int tx = (targetIdx >= 0) ? r.enemies[targetIdx].x : clampInt(px + toInt(fxCos(s_player.aimAngle) * 44), 24, std::max(24, roomW - 24));
            int ty = (targetIdx >= 0) ? r.enemies[targetIdx].y : clampInt(py + toInt(fxSin(s_player.aimAngle) * 44), 24, std::max(24, roomH - 24));
            netBroadcastItemFx("chaos_dice", px, py, tx, ty, 3);
            s_chaosBoltX = tx; s_chaosBoltY = ty;
            s_chaosBoltMs = 240;
            itemBurst(tx, ty, 0x6ef3ff, 14);
            triggerShake(110, 3);
            if (targetIdx >= 0) damageEnemy(r, r.enemies[targetIdx], 7 * 4);
            g_audio.playSfx(SfxId::explosion);
            showToast("Chaos: Arcane Lightning!", Gfx::COL_SKY);
        }
    } else if (cid == "decoy_plush") {
        for (int i = 0; i < MAX_DECOYS; i++) {
            if (!s_decoys[i].active) {
                s_decoys[i] = { true, (int16_t)px, (int16_t)py, 2600 };
                s_decoyAgeMs[i] = 0;
                break;
            }
        }
        addStatus(s_player, StatusId::featherlight, 4000);
        sfxPickup();
        showToast("Decoy Plush armed (3s)!", Gfx::COL_PINK);
    } else if (cid == "titan_shroom") {
        addStatus(s_player, StatusId::giant, 8000);
        sfxUnlock();
        triggerShake(120, 3);
        itemBurst(px, py, 0xff9f1c, 14);
        showToast("TITAN MODE! Stomp enemies (8s)!", Gfx::COL_ORANGE);
    } else if (cid == "pocket_watch") {
        s_timeWarpMs = 5000;
        sfxUnlock();
        itemBurst(px, py, 0xffd275, 12);
        showToast("Time slows for 5s!", Gfx::COL_YELLOW);
    } else if (cid == "chrono_hourglass") {
        for (int i = 0; i < r.enemyCount; i++) {
            EnemySpawn& e = r.enemies[i];
            if (!e.alive) continue;
            if (e.isBoss) {
                if (e.slowMs < 5000) e.slowMs = 5000;
            } else if (e.timeFrozenMs < 5000) {
                e.timeFrozenMs = 5000;
            }
            itemBurst(e.x, e.y, 0x6ef3ff, 6);
            netEnemyMove(r, e, -1, -1);
        }
        for (auto& pr : s_projs) {
            if (pr.active && !pr.fromPlayer) pr.frozenMs = 5000;
        }
        addStatus(s_player, StatusId::sparkling, 5000);
        addStatus(s_player, StatusId::moonblessed, 5000);
        sfxUnlock();
        showToast("Time Frozen for 5s!", Gfx::COL_SKY);
    } else if (cid == "swap_orb") {
        int nearest = -1;
        int minD = 0x7FFFFFFF;
        for (int i = 0; i < r.enemyCount; i++) {
            if (!r.enemies[i].alive || r.enemies[i].isBoss) continue;
            int d = iDistSq(r.enemies[i].x - px, r.enemies[i].y - py);
            if (d < minD) { minD = d; nearest = i; }
        }
        if (nearest >= 0) {
            EnemySpawn& e = r.enemies[nearest];
            int tx = clampInt(e.x, 20, std::max(20, roomW - 20));
            int ty = clampInt(e.y, 20, std::max(20, roomH - 20));
            netBroadcastItemFx("swap_orb", px, py, tx, ty);
            s_player.xFx = toFx(tx);
            s_player.yFx = toFx(ty);
            placeEnemy(e, px, py);
            netEnemyMove(r, e, px, py);
            s_player.invulnMs = (int16_t)std::max((int)s_player.invulnMs, 450);
            itemBurst(tx, ty, 0x6ef3ff, 10);
            itemBurst(px, py, 0xf49ac1, 10);
            damageEnemy(r, e, 3 * 4);
            sfxPickup();
            showToast("Swapped & Shocked!", Gfx::COL_SKY);
        } else {
            int nx = roomW - px, ny = roomH - py;
            if (!itemPointSolid(r, nx, ny)) {
                s_player.xFx = toFx(nx);
                s_player.yFx = toFx(ny);
            }
            s_player.invulnMs = (int16_t)std::max((int)s_player.invulnMs, 400);
            sfxPickup();
            showToast("Warped!", Gfx::COL_SKY);
        }
    } else if (cid == "disco_prism") {
        sfxShoot();
        static constexpr ItemTint kDisco[5] = { TINT_PINK, TINT_GOLD, TINT_TEAL, TINT_CYAN, TINT_VIOLET };
        s_consumableShot = true;
        for (int k = 0; k < 16; k++) {
            uint8_t pal = (k % 5 == 3) ? 0 : tintPal(kDisco[k % 5]);
            spawnPlayerProj((int16_t)((k * BRAD_FULL) / 16), 200, 2 * 4, 1600, 2, false, false, false, orbSpr, false, false, false, false, false, false, false, false, false, false, -1, pal);
        }
        s_consumableShot = false;
        showToast("Disco Prism!", Gfx::COL_YELLOW);
    } else if (cid == "meteor_whistle") {
        sfxPickup();
        showToast("Meteors incoming!", Gfx::COL_ORANGE);
        int spawned = 0;
        for (int m = 0; m < MAX_METEORS && spawned < 3; m++) {
            if (!s_meteors[m].active) {
                s_meteors[m] = { true, (int16_t)(spawned * 320), 0, 0, 0, 0 };
                spawned++;
            }
        }
    }

    consumeUse(s_player, slotIdx, 1);
    redrawSubScreen();
}

// ---------------------------------------------------------------------------------------------
// Artifacts
// ---------------------------------------------------------------------------------------------
static void triggerStarseed() {
    int idx = hasArtifact(s_player, "starseed");
    if (idx < 0) return;
    healPlayer(1);
    consumeUse(s_player, idx, 1);
    sfxHeal();
    showToast("Starseed healed +1 HP!", Gfx::COL_MINT);
    redrawSubScreen();
}

static void onRoomClearedArtifacts() {
    int acorn = hasArtifact(s_player, "lucky_acorn");
    if (acorn >= 0) {
        int acornShards = scaleShardAmount(3);
        s_player.shards += (int16_t)acornShards;
        consumeUse(s_player, acorn, 1);
        char msg[48];
        std::snprintf(msg, sizeof(msg), "Lucky Acorn: +%d Shard%s!", acornShards, acornShards == 1 ? "" : "s");
        showToast(msg, Gfx::COL_YELLOW);
        redrawSubScreen();
    }
    int crown = hasArtifact(s_player, "moth_crown");
    if (crown >= 0) {
        consumeUse(s_player, crown, 1);
        redrawSubScreen();
    }
}

// Kill-loot rules (shards, 18% heart, elite/boss drops) live with the enemy death code; elite/boss kills call triggerStarseed().

// ---------------------------------------------------------------------------------------------
// Per-frame status effects (StatusEffectManager.tick + burning/poison/warmth/giant) and item visuals
// ---------------------------------------------------------------------------------------------
static void updatePlayerStatusEffects(int dt) {
    if (tickStatuses(s_player, dt)) {
        s_player.maxHp = (int16_t)std::max(16, s_player.maxHp - 4);
        s_player.hp = (int16_t)std::max(1, std::min((int)s_player.maxHp, s_player.hp - 4));
        showToast("Everheart Elixir wore off", Gfx::COL_PURPLE);
    }
    RoomData& r = curRoom();
    int px = toInt(s_player.xFx), py = toInt(s_player.yFx);

    if (s_giantStompCooldownMs > 0) s_giantStompCooldownMs -= dt;
    if (hasStatus(s_player, StatusId::giant)) {
        if (s_giantStompCooldownMs <= 0) {
            for (int i = 0; i < r.enemyCount; i++) {
                EnemySpawn& e = r.enemies[i];
                if (!e.alive) continue;
                int rad = e.isBoss ? 24 : 18;
                if (iDistSq(e.x - px, e.y - py) < rad * rad) {
                    int16_t ang = fxAtan2(e.y - py, e.x - px);
                    g_audio.playSfx(SfxId::stomp);
                    int ex = e.x, ey = e.y;
                    damageEnemy(r, e, e.isBoss ? 2 * 4 : 4 * 4, ang);
                    itemBurst(ex, ey, 0xff9f1c, 8);
                    triggerShake(90, 3);
                    s_giantStompCooldownMs = 380;
                    break;
                }
            }
        }
        int cIdx[16], cX[16], cY[16];
        int n = collectCrates(r, cIdx, cX, cY);
        bool smashed = false;
        for (int i = 0; i < n; i++) {
            if (iDistSq(cX[i] - px, cY[i] - py) < 20 * 20) {
                smashCrateAt(r, cIdx[i], cX[i], cY[i]);
                itemBurst(cX[i], cY[i], 0xff9f1c, 6);
                smashed = true;
            }
        }
        if (smashed) {
            buildRoomTilemap();
            g_audio.playSfx(SfxId::stomp);
            triggerShake(70, 2);
        }
    }

    const bool acidBurn = hasStatus(s_player, StatusId::acid_burning);
    if (acidBurn || hasStatus(s_player, StatusId::burning)) {
        s_burnFxMs += dt;
        if (s_burnFxMs >= 85) {
            s_burnFxMs = 0;
            spawnPlayerBurnParticles(px, py, 1, acidBurn);
        }
    } else {
        s_burnFxMs = 0;
    }

    s_statusTickMs += dt;
    if (s_statusTickMs >= 1000) {
        s_statusTickMs = 0;
        if (acidBurn || hasStatus(s_player, StatusId::burning)) {
            spawnPlayerBurnParticles(px, py, 2, acidBurn);
            damagePlayer(1, true);
        }
        if (hasStatus(s_player, StatusId::poisoned)) damagePlayer(1);
        if (hasStatus(s_player, StatusId::warmth)) healPlayer(1);
    }

    for (auto& fx : s_bombFx) {
        if (!fx.active) continue;
        fx.ageMs = (int16_t)(fx.ageMs + dt);
        if (fx.ageMs >= 480) fx.active = false;
    }
    if (s_chaosBoltMs > 0) s_chaosBoltMs -= dt;
    for (int i = 0; i < MAX_DECOYS; i++) {
        if (s_decoys[i].active) s_decoyAgeMs[i] += dt;
    }
}

static void resetItemRoomState() {
    for (auto& fx : s_bombFx) fx.active = false;
    for (auto& m : s_meteors) m.active = false;
    s_chaosBoltMs = 0;
}

// Star bomb blast and chaos lightning (the Starward ring is drawn with the player) (top-screen OAM).
static void renderItemEffects(int camX, int camY) {
    int starSpr = (int)(Assets::findProjSprite("proj_star") - Assets::PROJ_BASE);
    int pStarSpr = (int)(Assets::findProjSprite("particle_star") - Assets::PROJ_BASE);
    int sparkSpr = (int)(Assets::findProjSprite("particle_spark") - Assets::PROJ_BASE);

    for (const auto& fx : s_bombFx) {
        if (!fx.active) continue;
        int cx = fx.x - camX, cy = fx.y - camY;
        int age = fx.ageMs;
        if (age < 160) {
            int u = (age * 256) / 160;
            int inv = 256 - u;
            int ease = 256 - (inv * inv) / 256;
            int rad = 14 + (17 * ease) / 256; // 14 -> 30.8
            if (u < 150 || (s_frame & 1)) Gfx::g_renderer.drawTopSlashCircle(cx, cy, (rad * 256) / 15, 1, true);
        }
        if (age < 280) {
            int u = (age * 256) / 280;
            int inv = 256 - u;
            int ease = 256 - (((inv * inv) >> 8) * inv) / 256; // Cubic.Out
            int rad = 12 + (56 * ease) / 256;
            if (u < 180 || (s_frame & 1)) {
                for (int k = 0; k < 12 && Gfx::g_renderer.oamFree() >= 30; k++) {
                    int16_t a = (int16_t)((k * BRAD_FULL) / 12);
                    Gfx::g_renderer.drawTopProj(cx + toInt(fxCos(a) * rad), cy + toInt(fxSin(a) * rad), (k & 1) ? starSpr : sparkSpr, a, true, 3);
                }
            }
        }
        constexpr int pieces = 12; // reduced particles only
        int stride = 24 / pieces;
        for (int i = 0; i < 24 && Gfx::g_renderer.oamFree() >= 30; i += stride) {
            uint32_t h = (fx.seed ^ (uint32_t)(i * 2654435761u)) * 2246822519u;
            int dist = 24 + (int)((h >> 8) % 49u);
            int dur = 280 + (int)((h >> 16) % 181u);
            if (age >= dur) continue;
            int16_t a = (int16_t)((i * BRAD_FULL) / 24 + (int)((h >> 4) & 0x3FF) - 512);
            int u = (age * 256) / dur;
            int inv = 256 - u;
            int ease = 256 - (inv * inv) / 256;
            int spr = (i % 3 == 0) ? starSpr : ((i % 2 == 0) ? pStarSpr : sparkSpr);
            uint8_t pal = (i % 4 == 3) ? 1 : 3;
            int ox = cx + toInt(fxCos(a) * dist) * ease / 256;
            int oy = cy + toInt(fxSin(a) * dist) * ease / 256;
            if (u > 190 && (s_frame & 1)) continue;
            Gfx::g_renderer.drawTopProj(ox, oy, spr, (int16_t)(h & 0x7FFF), true, pal, u > 128);
        }
    }

    if (s_chaosBoltMs > 0) {
        int tx = s_chaosBoltX - camX, ty = s_chaosBoltY - camY;
        int ptsX[4] = { tx, tx - 6, tx + 7, tx };
        int ptsY[4] = { std::max(-camY, ty - 90), ty - 56, ty - 28, ty };
        if (s_chaosBoltMs > 80 || (s_frame & 1)) {
            for (int seg = 0; seg < 3; seg++) {
                int16_t segAng = fxAtan2(ptsY[seg + 1] - ptsY[seg], ptsX[seg + 1] - ptsX[seg]);
                for (int sub = 0; sub < 3; sub++) {
                    int bx = ptsX[seg] + ((ptsX[seg + 1] - ptsX[seg]) * (sub * 2 + 1)) / 6;
                    int by = ptsY[seg] + ((ptsY[seg + 1] - ptsY[seg]) * (sub * 2 + 1)) / 6;
                    Gfx::g_renderer.drawTopProj(bx, by, (sub & 1) ? starSpr : sparkSpr, segAng, true);
                }
            }
        }
    }
}
