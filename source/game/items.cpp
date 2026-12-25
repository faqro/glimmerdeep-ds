#include "items.hpp"
#include "dungeon_gen.hpp"
#include "../data/items.hpp"
#include "../data/weapons.hpp"
#include "../core/save.hpp"
#include <string_view>

namespace Game {

static void removeFromOrder(PlayerState& p, int id);

void addStatus(PlayerState& p, StatusId id, int32_t durationMs) {
    const bool isBurn = id == StatusId::burning || id == StatusId::acid_burning;
    if (isBurn && (hasStatus(p, StatusId::giant) || hasStatus(p, StatusId::fireproof))) return;
    if (isBurn) {
        // Fire and acid burns are mutually exclusive: the most recent one wins
        const StatusId other = id == StatusId::burning ? StatusId::acid_burning : StatusId::burning;
        p.statuses[static_cast<int>(other)].remainingMs = 0;
        removeFromOrder(p, static_cast<int>(other));
    }
    auto& st = p.statuses[static_cast<int>(id)];
    st.id = id;
    st.isPositive = Data::STATUS_EFFECTS[static_cast<int>(id)].isPositive;
    if (st.remainingMs <= 0) {
        bool listed = false;
        for (int i = 0; i < p.statusOrderCount; i++) listed = listed || p.statusOrder[i] == static_cast<uint8_t>(id);
        if (!listed && p.statusOrderCount < static_cast<int>(StatusId::COUNT)) {
            p.statusOrder[p.statusOrderCount++] = static_cast<uint8_t>(id);
        }
    }
    if (st.remainingMs < durationMs) st.remainingMs = durationMs;
}

static void removeFromOrder(PlayerState& p, int id) {
    int w = 0;
    for (int i = 0; i < p.statusOrderCount; i++) {
        if (p.statusOrder[i] != id) p.statusOrder[w++] = p.statusOrder[i];
    }
    p.statusOrderCount = (uint8_t)w;
}

void clearNegativeStatuses(PlayerState& p) {
    for (int i = 0; i < static_cast<int>(StatusId::COUNT); i++) {
        if (p.statuses[i].remainingMs > 0 && !p.statuses[i].isPositive) {
            p.statuses[i].remainingMs = 0;
            removeFromOrder(p, i);
        }
    }
}

bool tickStatuses(PlayerState& p, int dtMs) {
    bool vitalityExpired = false;
    for (int i = 0; i < static_cast<int>(StatusId::COUNT); i++) {
        auto& st = p.statuses[i];
        if (st.remainingMs <= 0) continue;
        st.remainingMs -= dtMs;
        if (st.remainingMs <= 0) {
            st.remainingMs = 0;
            removeFromOrder(p, i);
            if (i == static_cast<int>(StatusId::vitality)) vitalityExpired = true;
        }
    }
    return vitalityExpired;
}

int32_t applyStatusSpeed(const PlayerState& p, int32_t base) {
    if (hasStatus(p, StatusId::moonblessed)) base = (base * 6) / 5;
    if (hasStatus(p, StatusId::giant)) base = (base * 5) / 4;
    if (hasStatus(p, StatusId::sluggish)) base = (base * 18) / 25;
    return base;
}

int32_t applyDodgeDistance(const PlayerState& p, int32_t base) {
    return hasStatus(p, StatusId::featherlight) ? (base * 13) / 10 : base;
}

int32_t applyProjectileSpeed(const PlayerState& p, int32_t base) {
    return hasStatus(p, StatusId::sparkling) ? (base * 27) / 20 : base;
}

SlotAddResult addItemToSlots(PlayerState& p, const InventoryItem& item) {
    SlotAddResult res;
    g_save.discoverItem(item.id); // InventorySystem.addItemToSlots records every added item in the journal
    int active = p.activeSlot;
    if (active >= 0 && active < MAX_INV_SLOTS && p.inventory[active].empty()) {
        p.inventory[active] = item;
        return res;
    }
    for (int i = 0; i < MAX_INV_SLOTS; i++) {
        if (p.inventory[i].empty()) {
            p.inventory[i] = item;
            return res;
        }
    }
    res.replaced = true;
    res.item = p.inventory[active];
    p.inventory[active] = item;
    return res;
}

bool consumeUse(PlayerState& p, int slotIdx, int amount) {
    if (slotIdx < 0 || slotIdx >= MAX_INV_SLOTS) return false;
    auto& it = p.inventory[slotIdx];
    if (it.empty()) return false;
    it.uses = (int16_t)(it.uses - amount);
    if (it.uses <= 0) {
        it.clear();
        return true;
    }
    return false;
}

int hasArtifact(const PlayerState& p, const char* artifactId) {
    for (int i = 0; i < MAX_INV_SLOTS; i++) {
        const auto& it = p.inventory[i];
        if (!it.empty() && it.category == ItemCategory::artifact && it.uses > 0 && std::string_view(it.id) == artifactId) return i;
    }
    return -1;
}

bool hasAnyArtifact(const PlayerState& p, const char* artifactId) {
    return hasArtifact(p, artifactId) >= 0;
}

namespace {

constexpr int MAX_POOL = 128;

bool isMeleeStyle(Data::WeaponStyle s) {
    using S = Data::WeaponStyle;
    return s == S::melee_arc || s == S::heavy_slam || s == S::heavy_sword || s == S::echo_blade || s == S::whip_pull ||
           s == S::spin_flail || s == S::honey_slam || s == S::frost_blade || s == S::venom_blade || s == S::lightning_horn;
}

bool isBossNonCombatId(const char* id) {
    std::string_view v(id);
    return v == "wandering_eye" || v == "lucky_acorn" || v == "moth_crown" || v == "starseed";
}

} // namespace

const char* rollItemIdByRarities(SeededRandom& rng, uint8_t rarityMask, bool includeWeapons) {
    const char* pool[MAX_POOL];
    int count = 0;
    for (const auto& c : Data::CONSUMABLES) {
        if (!c.merchantOnly && (rarityMask & rarityBit(c.rarity)) && count < MAX_POOL) pool[count++] = c.id;
    }
    for (const auto& a : Data::ARTIFACTS) {
        if (!a.merchantOnly && (rarityMask & rarityBit(a.rarity)) && count < MAX_POOL) pool[count++] = a.id;
    }
    if (includeWeapons) {
        for (const auto& w : Data::WEAPONS) {
            if (std::string_view(w.id) != "moonblade" && !w.merchantOnly && (rarityMask & rarityBit(w.rarity)) && count < MAX_POOL) {
                pool[count++] = w.id;
            }
        }
    }
    if (count == 0) return rollRandomItemId(rng, includeWeapons);
    return pool[(int)(rng.next() * (double)count)];
}

const char* rollSecretChestItemId(SeededRandom& rng) {
    const char* secretPool[MAX_POOL];
    const char* superPool[MAX_POOL];
    int ns = 0, nr = 0;
    auto consider = [&](const char* id, Data::Rarity r) {
        if (r == Data::Rarity::secret && ns < MAX_POOL) secretPool[ns++] = id;
        else if (r == Data::Rarity::super_rare && nr < MAX_POOL) superPool[nr++] = id;
    };
    for (const auto& w : Data::WEAPONS) consider(w.id, w.rarity);
    for (const auto& c : Data::CONSUMABLES) consider(c.id, c.rarity);
    for (const auto& a : Data::ARTIFACTS) consider(a.id, a.rarity);
    if (ns > 0 && rng.chance(1.0 / 7.0)) return secretPool[(int)(rng.next() * (double)ns)];
    if (nr > 0) return superPool[(int)(rng.next() * (double)nr)];
    return rollRandomItemId(rng, true);
}

// Common-rarity item dropped periodically during boss fights (floors 1-6); Phaser rollBossSupplyItemId
const char* rollBossSupplyItemId(SeededRandom& rng) {
    const char* pool[MAX_POOL];
    int count = 0;
    auto excluded = [](const char* id) {
        std::string_view v(id);
        return v == "lucky_acorn" || v == "heartdew_potion" || v == "star_bomb";
    };
    for (const auto& c : Data::CONSUMABLES) {
        if (!c.merchantOnly && c.rarity == Data::Rarity::common && !excluded(c.id) && count < MAX_POOL) pool[count++] = c.id;
    }
    for (const auto& a : Data::ARTIFACTS) {
        if (!a.merchantOnly && a.rarity == Data::Rarity::common && !excluded(a.id) && count < MAX_POOL) pool[count++] = a.id;
    }
    for (const auto& w : Data::WEAPONS) {
        if (std::string_view(w.id) != "moonblade" && !w.merchantOnly && w.rarity == Data::Rarity::common && !excluded(w.id) && count < MAX_POOL) pool[count++] = w.id;
    }
    if (count == 0) return rollRandomItemId(rng, true);
    return pool[(int)(rng.next() * (double)count)];
}
const char* rollBossCombatItemId(SeededRandom& rng) {
    constexpr uint8_t allowed = (1u << (int)Data::Rarity::common) | (1u << (int)Data::Rarity::uncommon) | (1u << (int)Data::Rarity::rare);
    struct Entry { const char* id; uint8_t weight; };
    Entry entries[MAX_POOL];
    int n = 0;
    int total = 0;
    auto add = [&](const char* id, int weight) {
        if (n < MAX_POOL) { entries[n++] = { id, (uint8_t)weight }; total += weight; }
    };
    for (const auto& c : Data::CONSUMABLES) {
        if (!c.merchantOnly && (allowed & rarityBit(c.rarity)) && !isBossNonCombatId(c.id)) add(c.id, 4);
    }
    for (const auto& a : Data::ARTIFACTS) {
        if (!a.merchantOnly && (allowed & rarityBit(a.rarity)) && !isBossNonCombatId(a.id)) add(a.id, 2);
    }
    for (const auto& w : Data::WEAPONS) {
        if (std::string_view(w.id) != "moonblade" && !w.merchantOnly && (allowed & rarityBit(w.rarity)) && !isBossNonCombatId(w.id)) {
            add(w.id, isMeleeStyle(w.style) ? 1 : 5);
        }
    }
    int pick = (int)(rng.next() * (double)total);
    for (int i = 0; i < n; i++) {
        if (pick < entries[i].weight) return entries[i].id;
        pick -= entries[i].weight;
    }
    return "heartdew_potion";
}

bool hasSuperRareMerchantItems() {
    for (const auto& w : Data::WEAPONS) if (w.merchantOnly) return true;
    for (const auto& c : Data::CONSUMABLES) if (c.merchantOnly) return true;
    for (const auto& a : Data::ARTIFACTS) if (a.merchantOnly) return true;
    return false;
}

const char* pickSuperRareMerchantId(SeededRandom& rng) {
    const char* pool[MAX_POOL];
    int n = 0;
    for (const auto& w : Data::WEAPONS) if (w.merchantOnly && n < MAX_POOL) pool[n++] = w.id;
    for (const auto& c : Data::CONSUMABLES) if (c.merchantOnly && n < MAX_POOL) pool[n++] = c.id;
    for (const auto& a : Data::ARTIFACTS) if (a.merchantOnly && n < MAX_POOL) pool[n++] = a.id;
    if (n == 0) return nullptr;
    return pool[(int)(rng.next() * (double)n)];
}

static int itemPrice(const char* id) {
    if (const auto* w = Data::findWeapon(id)) return w->price;
    if (const auto* c = Data::findConsumable(id)) return c->price;
    if (const auto* a = Data::findArtifact(id)) return a->price;
    return 50;
}

void generateMerchantStock(int levelIndex, SeededRandom& rng, ShopStockItem out[3]) {
    const char* weapons[MAX_POOL];
    const char* consumables[MAX_POOL];
    const char* artifacts[MAX_POOL];
    int nw = 0, nc = 0, na = 0;
    bool eyeInPool = false;
    for (const auto& w : Data::WEAPONS) {
        if (std::string_view(w.id) != "moonblade" && !w.merchantOnly && w.rarity != Data::Rarity::secret && nw < MAX_POOL) weapons[nw++] = w.id;
    }
    for (const auto& c : Data::CONSUMABLES) {
        if (!c.merchantOnly && c.rarity != Data::Rarity::secret && nc < MAX_POOL) consumables[nc++] = c.id;
    }
    for (const auto& a : Data::ARTIFACTS) {
        bool isEye = std::string_view(a.id) == "wandering_eye";
        if (!a.merchantOnly && a.rarity != Data::Rarity::secret && !(levelIndex >= 6 && isEye) && na < MAX_POOL) {
            artifacts[na++] = a.id;
            if (isEye) eyeInPool = true;
        }
    }
    const char* wId = weapons[(int)(rng.next() * (double)nw)];
    const char* cId = consumables[(int)(rng.next() * (double)nc)];
    bool forceEye = levelIndex == 1 && eyeInPool && rng.chance(0.25);
    const char* aId = forceEye ? "wandering_eye" : artifacts[(int)(rng.next() * (double)na)];
    out[0] = { wId, (int16_t)rng.range(22, 34), false };
    out[1] = { cId, (int16_t)itemPrice(cId), false };
    out[2] = { aId, (int16_t)itemPrice(aId), false };

    if (hasSuperRareMerchantItems() && rng.chance(0.1)) {
        const char* srId = pickSuperRareMerchantId(rng);
        int slotIdx = forceEye ? rng.range(0, 1) : rng.range(0, 2);
        out[slotIdx] = { srId, (int16_t)itemPrice(srId), false };
    }
}

} // namespace Game
