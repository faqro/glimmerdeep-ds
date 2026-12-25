#pragma once
#include <cstdint>
#include "types.hpp"
#include "../core/rng.hpp"

// Status effects, inventory slot rules and item-roll tables (ports of StatusEffectSystem.ts / InventorySystem.ts).
namespace Game {

using StatusId = Data::StatusEffectId;

inline bool hasStatus(const PlayerState& p, StatusId id) {
    return p.statuses[static_cast<int>(id)].remainingMs > 0;
}

// StatusEffectManager.addEffect: keeps the longer of the existing/new duration.
void addStatus(PlayerState& p, StatusId id, int32_t durationMs);

// StatusEffectManager.tick: returns true when Vitality expired during this tick.
bool tickStatuses(PlayerState& p, int dtMs);
// Removes every negative effect (tutorial respawn).
void clearNegativeStatuses(PlayerState& p);

// Multipliers from StatusEffectManager (moonblessed x1.2, giant x1.25, sluggish x0.72; featherlight dodge x1.3; sparkling shots x1.35).
int32_t applyStatusSpeed(const PlayerState& p, int32_t base);
int32_t applyDodgeDistance(const PlayerState& p, int32_t base);
int32_t applyProjectileSpeed(const PlayerState& p, int32_t base);

struct SlotAddResult {
    bool replaced = false;
    InventoryItem item;
};

// InventorySystem.addItemToSlots: active slot if empty, else first empty slot, else swap with the active slot.
SlotAddResult addItemToSlots(PlayerState& p, const InventoryItem& item);
// InventorySystem.consumeUse: returns true when the item ran out and its slot was cleared.
bool consumeUse(PlayerState& p, int slotIdx, int amount = 1);
// Index of the first slot holding the artifact with uses left, or -1.
int hasArtifact(const PlayerState& p, const char* artifactId);
bool hasAnyArtifact(const PlayerState& p, const char* artifactId);

// InventorySystem item-roll functions (mask bit = 1 << Data::Rarity).
const char* rollItemIdByRarities(SeededRandom& rng, uint8_t rarityMask, bool includeWeapons = true);
const char* rollSecretChestItemId(SeededRandom& rng);
const char* rollBossCombatItemId(SeededRandom& rng);
const char* rollBossSupplyItemId(SeededRandom& rng);
const char* pickSuperRareMerchantId(SeededRandom& rng);
bool hasSuperRareMerchantItems();
// DungeonGenerator.generateMerchantStock (RNG call order preserved).
void generateMerchantStock(int levelIndex, SeededRandom& rng, ShopStockItem out[3]);

// Crystal Shard income is tuned to 1/3 of its original value.
constexpr int SHARD_YIELD_DIVISOR = 3;

constexpr uint8_t rarityBit(Data::Rarity r) { return (uint8_t)(1u << static_cast<uint8_t>(r)); }

} // namespace Game
