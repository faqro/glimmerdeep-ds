#pragma once
#include <cstdint>
#include <array>
#include <string_view>
#include "weapons.hpp"

namespace Data {

enum class ArtifactTrigger : uint8_t { dodge, hit, level, room_clear, elite_kill };
enum class StatusEffectId : uint8_t {
    moonblessed,
    starlit,
    featherlight,
    warmth,
    sparkling,
    starward,
    vitality,
    giant,
    burning,
    poisoned,
    sluggish,
    fragile,
    blinded,
    acid_burning,
    fireproof,
    COUNT
};

struct ConsumableDef {
    const char* id;
    const char* name;
    Rarity rarity;
    const char* description;
    int maxUses;
    const char* iconKey;
    int price;
    bool merchantOnly;
};

struct ArtifactDef {
    const char* id;
    const char* name;
    Rarity rarity;
    const char* description;
    int maxUses;
    ArtifactTrigger triggerType;
    const char* iconKey;
    int price;
    bool merchantOnly;
};

struct StatusEffectMeta {
    StatusEffectId id;
    const char* name;
    bool isPositive;
    uint16_t color15;
};

inline constexpr std::array<ConsumableDef, 24> CONSUMABLES = {{
    { "heartdew_potion", "Heartdew Potion", Rarity::common, "Restores 4 HP. One use.", 1, "item_heartdew_potion", 16, false },
    { "syringe", "Syringe", Rarity::common, "Shoot to heal an ally 1.5 hearts (alone: heals self).", 1, "item_syringe", 12, false },
    { "star_bomb", "Star Bomb", Rarity::common, "Explodes for 10 AoE dmg & opens secret walls.", 1, "item_star_bomb", 14, false },
    { "fairy_dust", "Fairy Dust", Rarity::common, "Restores 2 stamina & grants Moonblessed.", 1, "item_fairy_dust", 12, false },
    { "revive_totem", "Revive Totem", Rarity::rare, "Revives a downed ally (or saves you once).", 1, "item_revive_totem", 28, false },
    { "pocket_fireworks", "Pocket Fireworks", Rarity::uncommon, "Fires 16 sparkling bolts around you.", 1, "item_pocket_fireworks", 18, false },
    { "moonmilk", "Moonmilk", Rarity::uncommon, "Grants a 3-damage shield.", 1, "item_moonmilk", 20, false },
    { "starlight_brew", "Starlight Brew", Rarity::uncommon, "Deflects bolts 15s", 1, "item_starlight_brew", 20, false },
    { "everheart_elixir", "Everheart Elixir", Rarity::rare, "+2 max hearts 2m", 1, "item_everheart_elixir", 24, false },
    { "blink_scroll", "Blink Scroll", Rarity::uncommon, "Teleport forward through danger (2 uses).", 2, "item_blink_scroll", 20, false },
    { "grappling_hook", "Grappling Hook", Rarity::rare, "Yank yourself to an enemy or wall (10 uses).", 10, "item_grappling_hook", 22, false },
    { "gravity_jar", "Gravity Jar", Rarity::uncommon, "Pulls all enemies inward & slows them.", 1, "item_gravity_jar", 20, false },
    { "chaos_dice", "Chaos Dice", Rarity::uncommon, "Triggers a wild random arcane effect (2 uses).", 2, "item_chaos_dice", 18, false },
    { "decoy_plush", "Decoy Plush", Rarity::uncommon, "Drops a ticking bomb plush + Featherlight (2 uses).", 2, "item_decoy_plush", 20, false },
    { "titan_shroom", "Titan Shroom", Rarity::rare, "Grow giant for 8s and stomp enemies on contact!", 1, "item_titan_shroom", 30, false },
    { "chrono_hourglass", "Chrono Hourglass", Rarity::rare, "Freezes enemies for 5s & boosts your speed.", 1, "item_chrono_hourglass", 32, false },
    { "swap_orb", "Swap Orb", Rarity::rare, "Swap places with the nearest enemy & shock it (2 uses).", 2, "item_swap_orb", 26, false },
    { "disco_prism", "Disco Prism", Rarity::rare, "Fires 16 bouncing rainbow bolts around you.", 1, "item_disco_prism", 28, false },
    { "meteor_whistle", "Meteor Whistle", Rarity::rare, "Calls down 3 explosive arcane meteors on foes.", 1, "item_meteor_whistle", 30, false },
    { "starlight_flask", "Starlight Flask", Rarity::super_rare, "Full heal + 15s ward", 2, "item_starlight_flask", 46, true },
    { "necromancy_altar", "Necromancy Altar", Rarity::super_rare, "Revives all allies/self", 1, "item_necromancy_altar", 52, true },
    { "lucky_backpack", "Lucky Backpack", Rarity::super_rare, "Gives you what you need most.", 1, "item_lucky_backpack", 48, true },
    { "pocket_watch", "Pocket Watch", Rarity::rare, "Enemies and all projectiles move at quarter speed for 5s.", 1, "item_pocket_watch", 28, false },
    { "firebreathing", "Firebreathing", Rarity::uncommon, "Immune to lava, acid & burns 5m", 1, "item_heartdew_potion", 20, false },
}};

inline constexpr std::array<ArtifactDef, 7> ARTIFACTS = {{
    { "tiny_comet", "Tiny Comet", Rarity::uncommon, "Dodging leaves a damaging star trail (5 dodges).", 5, ArtifactTrigger::dodge, "item_tiny_comet", 24, false },
    { "glass_heart", "Glass Heart", Rarity::rare, "Negates the next hit completely (1 hit).", 1, ArtifactTrigger::hit, "item_glass_heart", 26, false },
    { "wandering_eye", "Wandering Eye", Rarity::uncommon, "Reveals secret rooms & opens cracked walls (2 uses).", 2, ArtifactTrigger::level, "item_wandering_eye", 22, false },
    { "lucky_acorn", "Lucky Acorn", Rarity::common, "Bonus shards on room clears (5 rooms).", 5, ArtifactTrigger::room_clear, "item_lucky_acorn", 18, false },
    { "moth_crown", "Moth Crown", Rarity::uncommon, "Attracts shards & hearts; more crate hearts (5 rooms).", 5, ArtifactTrigger::room_clear, "item_moth_crown", 20, false },
    { "starseed", "Starseed", Rarity::rare, "Heals 1 HP after elite/boss kills (3 triggers).", 3, ArtifactTrigger::elite_kill, "item_starseed", 28, false },
    { "everheart_core", "Everheart Core", Rarity::super_rare, "Blocks hit + heals 2", 3, ArtifactTrigger::hit, "item_everheart_core", 55, true },
}};

inline constexpr std::array<StatusEffectMeta, 15> STATUS_EFFECTS = {{
    { StatusEffectId::moonblessed, "Moonblessed", true, 0x7f14 },
    { StatusEffectId::starlit, "Starlit", true, 0x339f },
    { StatusEffectId::featherlight, "Featherlight", true, 0x6fda },
    { StatusEffectId::warmth, "Warmth", true, 0x56bf },
    { StatusEffectId::sparkling, "Sparkling", true, 0x7fee },
    { StatusEffectId::starward, "Starward", true, 0x7fcd },
    { StatusEffectId::vitality, "Vitality", true, 0x61df },
    { StatusEffectId::giant, "Giant", true, 0xe7f },
    { StatusEffectId::burning, "Burning", false, 0x19bf },
    { StatusEffectId::poisoned, "Poisoned", false, 0xfd3 },
    { StatusEffectId::sluggish, "Sluggish", false, 0x6d33 },
    { StatusEffectId::fragile, "Fragile", false, 0x45df },
    { StatusEffectId::blinded, "Blinded", false, 0x3529 },
    { StatusEffectId::acid_burning, "Acid Burn", false, 0x27f4 },
    { StatusEffectId::fireproof, "Fireproof", true, 0x0dff },
}};

inline const ConsumableDef* findConsumable(std::string_view id) {
    for (const auto& c : CONSUMABLES) if (id.data() == c.id) return &c;
    for (const auto& c : CONSUMABLES) if (id == c.id) return &c;
    return nullptr;
}
inline const ArtifactDef* findArtifact(std::string_view id) {
    for (const auto& a : ARTIFACTS) if (id.data() == a.id) return &a;
    for (const auto& a : ARTIFACTS) if (id == a.id) return &a;
    return nullptr;
}

// Save/journal index of the non-weapon items (bit in itemsDiscovered = unified index - WEAPON_COUNT): the first 22 consumables, then the
// artifacts, then any later consumables (Pocket Watch), so discoveries recorded by older saves keep their slots.
inline constexpr int JOURNAL_LEGACY_CONSUMABLES = 22;
inline constexpr int journalIndexOfConsumable(int i) { return i < JOURNAL_LEGACY_CONSUMABLES ? i : (int)ARTIFACTS.size() + i; }
inline constexpr int journalIndexOfArtifact(int i) { return JOURNAL_LEGACY_CONSUMABLES + i; }
inline const ArtifactDef* journalArtifact(int o) {
    return (o >= JOURNAL_LEGACY_CONSUMABLES && o < JOURNAL_LEGACY_CONSUMABLES + (int)ARTIFACTS.size()) ? &ARTIFACTS[o - JOURNAL_LEGACY_CONSUMABLES] : nullptr;
}
inline const ConsumableDef* journalConsumable(int o) {
    if (journalArtifact(o)) return nullptr;
    return &CONSUMABLES[o < JOURNAL_LEGACY_CONSUMABLES ? o : o - (int)ARTIFACTS.size()];
}

} // namespace Data
