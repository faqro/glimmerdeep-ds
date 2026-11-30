#include "dungeon_gen.hpp"
#include "../core/rng.hpp"
#include "../data/enemies.hpp"
#include "../data/items.hpp"
#include "../data/weapons.hpp"
#include <string_view>

// Floor/room generation lives in floor_gen.cpp.
namespace Game {

InventoryItem createItemInstance(const char* itemId) {
    InventoryItem item;
    if (!itemId) return item;
    if (const auto* w = Data::findWeapon(itemId)) {
        item.category = ItemCategory::weapon;
        item.id = w->id;
        item.name = w->name;
        item.description = w->description;
        item.iconKey = w->iconKey;
        item.rarity = w->rarity;
        item.uses = (int16_t)w->maxUses;
        item.maxUses = (int16_t)w->maxUses;
        return item;
    }
    if (const auto* c = Data::findConsumable(itemId)) {
        item.category = ItemCategory::consumable;
        item.id = c->id;
        item.name = c->name;
        item.description = c->description;
        item.iconKey = c->iconKey;
        item.rarity = c->rarity;
        item.uses = (int16_t)c->maxUses;
        item.maxUses = (int16_t)c->maxUses;
        return item;
    }
    if (const auto* a = Data::findArtifact(itemId)) {
        item.category = ItemCategory::artifact;
        item.id = a->id;
        item.name = a->name;
        item.description = a->description;
        item.iconKey = a->iconKey;
        item.rarity = a->rarity;
        item.uses = (int16_t)a->maxUses;
        item.maxUses = (int16_t)a->maxUses;
        return item;
    }
    return item;
}

const char* rollRandomItemId(SeededRandom& rng, bool includeWeapons) {
    const char* pool[96];
    int count = 0;
    for (const auto& c : Data::CONSUMABLES) {
        if (!c.merchantOnly && c.rarity != Data::Rarity::secret && count < 96) pool[count++] = c.id;
    }
    for (const auto& a : Data::ARTIFACTS) {
        if (!a.merchantOnly && a.rarity != Data::Rarity::secret && count < 96) pool[count++] = a.id;
    }
    if (includeWeapons) {
        for (const auto& w : Data::WEAPONS) {
            if (std::string_view(w.id) != "moonblade" && !w.merchantOnly && w.rarity != Data::Rarity::secret && count < 96) {
                pool[count++] = w.id;
            }
        }
    }
    if (count == 0) return "moonberry_tart";
    return pool[rng.range(0, count - 1)];
}

} // namespace Game
