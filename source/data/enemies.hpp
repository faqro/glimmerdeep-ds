#pragma once
#include <cstdint>
#include <array>
#include <string_view>

namespace Data {

enum class EnemyBehavior : uint8_t { chase, orbit, strafe, charge, ambush, zone, shielded };

struct EnemyDef {
    const char* id;
    const char* name;
    int hp;
    int speed;
    int damage;
    EnemyBehavior behavior;
    const char* spriteKey;
    bool isElite;
    int attackCooldownMs;
    int shardDrop;
    uint16_t projectileColor15;
    bool hasProjectileColor;
};

struct BossDef {
    const char* id;
    const char* name;
    const char* subtitle;
    int hp;
    int speed;
    int damage;
    const char* spriteKey;
    uint16_t accent15;
};

inline constexpr std::array<EnemyDef, 37> ENEMIES = {{
    { "tutorial_dummy", "Training Dummy", 6, 0, 0, EnemyBehavior::chase, "enemy_sleepy_mushroom", false, 1500, 0, 0x7fff, false },
    { "slimelet", "Slimelet", 4, 44, 1, EnemyBehavior::chase, "enemy_slimelet", false, 1500, 2, 0x7fff, false },
    { "tiny_moth", "Tiny Moth", 4, 64, 1, EnemyBehavior::orbit, "enemy_tiny_moth", false, 2200, 2, 0x627e, true },
    { "sleepy_mushroom", "Sleepy Mushroom", 6, 32, 1, EnemyBehavior::charge, "enemy_sleepy_mushroom", false, 2400, 3, 0x7fff, false },
    { "glimmer_eye", "Glimmer Eye", 5, 48, 1, EnemyBehavior::strafe, "enemy_glimmer_eye", false, 1900, 3, 0x7e97, true },
    { "crystal_beetle", "Crystal Beetle", 8, 42, 2, EnemyBehavior::shielded, "enemy_crystal_beetle", false, 2500, 4, 0x7fff, false },
    { "wisp_bat", "Wisp Bat", 5, 72, 1, EnemyBehavior::orbit, "enemy_wisp_bat", false, 2000, 3, 0x7fcd, true },
    { "puffcap", "Puffcap", 7, 30, 1, EnemyBehavior::zone, "enemy_puffcap", false, 2600, 4, 0xfd3, true },
    { "spore_spirit", "Spore Spirit", 6, 55, 1, EnemyBehavior::strafe, "enemy_spore_spirit", false, 1800, 3, 0x6fec, true },
    { "acid_blob", "Acid Blob", 8, 40, 2, EnemyBehavior::zone, "enemy_acid_blob", false, 2300, 4, 0x27f4, true },
    { "corrupted_flower", "Corrupted Flower", 7, 0, 1, EnemyBehavior::strafe, "enemy_corrupted_flower", false, 1700, 4, 0x61df, true },
    { "haunted_armour", "Haunted Armour", 10, 46, 1, EnemyBehavior::charge, "enemy_haunted_armour", false, 2300, 5, 0x7fff, false },
    { "button_doll", "Button Doll", 7, 62, 1, EnemyBehavior::ambush, "enemy_button_doll", false, 1900, 5, 0x7fff, false },
    { "voidling", "Voidling", 6, 29, 1, EnemyBehavior::ambush, "enemy_voidling", false, 1650, 6, 0x591f, true },
    { "prism_mite", "Prism Mite", 3, 68, 1, EnemyBehavior::chase, "enemy_prism_mite", false, 1500, 2, 0x7fff, false },
    { "echo_wisp", "Echo Wisp", 5, 54, 1, EnemyBehavior::orbit, "enemy_echo_wisp", false, 1850, 3, 0x7fcd, true },
    { "shard_golem", "Shard Golem", 11, 34, 2, EnemyBehavior::shielded, "enemy_shard_golem", false, 2400, 5, 0x7fff, false },
    { "cave_crawler", "Cave Crawler", 6, 60, 2, EnemyBehavior::ambush, "enemy_cave_crawler", false, 2100, 3, 0x7fff, false },
    { "mycelium_mite", "Mycelium Mite", 3, 34, 1, EnemyBehavior::chase, "enemy_mycelium_mite", false, 1500, 2, 0x7fff, false },
    { "glow_toadstool", "Glow Toadstool", 7, 28, 2, EnemyBehavior::zone, "enemy_glow_toadstool", false, 2300, 4, 0x6fec, true },
    { "rot_moth", "Rot Moth", 5, 66, 1, EnemyBehavior::orbit, "enemy_rot_moth", false, 1950, 3, 0xfd3, true },
    { "moss_hulk", "Moss Hulk", 12, 36, 2, EnemyBehavior::charge, "enemy_moss_hulk", false, 2200, 5, 0x7fff, false },
    { "spore_eye", "Spore Eye", 6, 48, 2, EnemyBehavior::strafe, "enemy_spore_eye", false, 1750, 4, 0x4f46, true },
    { "copper_scarab", "Copper Scarab", 4, 64, 1, EnemyBehavior::chase, "enemy_copper_scarab", false, 1500, 3, 0x7fff, false },
    { "ooze_ling", "Oozeling", 4, 52, 1, EnemyBehavior::chase, "enemy_ooze_ling", false, 1500, 2, 0x7fff, false },
    { "brine_wraith", "Brine Wraith", 7, 52, 2, EnemyBehavior::strafe, "enemy_brine_wraith", false, 1800, 4, 0x27f4, true },
    { "brass_sentinel", "Brass Sentinel", 13, 34, 1, EnemyBehavior::shielded, "enemy_brass_sentinel", false, 2300, 6, 0x7fff, false },
    { "clockwork_tick", "Clockwork Tick", 4, 70, 1, EnemyBehavior::chase, "enemy_clockwork_tick", false, 1500, 3, 0x7fff, false },
    { "porcelain_mask", "Porcelain Mask", 6, 50, 2, EnemyBehavior::strafe, "enemy_porcelain_mask", false, 1700, 4, 0x3b5f, true },
    { "pendulum_knight", "Pendulum Knight", 13, 42, 1, EnemyBehavior::charge, "enemy_pendulum_knight", false, 1750, 6, 0x7fff, false },
    { "velvet_moth", "Velvet Moth", 5, 68, 2, EnemyBehavior::orbit, "enemy_velvet_moth", false, 1850, 4, 0x627e, true },
    { "gear_golem", "Gear Golem", 11, 36, 2, EnemyBehavior::shielded, "enemy_gear_golem", false, 2200, 5, 0x7fff, false },
    { "shadow_mote", "Shadow Mote", 4, 48, 2, EnemyBehavior::orbit, "enemy_shadow_mote", false, 1750, 3, 0x591f, true },
    { "night_weaver", "Night Weaver", 4, 62, 1, EnemyBehavior::ambush, "enemy_night_weaver", false, 1900, 5, 0x7fff, false },
    { "abyss_watcher", "Abyss Watcher", 8, 48, 1, EnemyBehavior::strafe, "enemy_abyss_watcher", false, 1600, 5, 0x7e18, true },
    { "dread_knight", "Dread Knight", 14, 44, 2, EnemyBehavior::charge, "enemy_dread_knight", false, 1950, 7, 0x7fff, false },
    { "eldritch_spawn", "Chaos Spawn", 4, 70, 1, EnemyBehavior::chase, "enemy_eldritch_spawn", false, 1400, 0, 0x7fff, false },
}};

inline constexpr std::array<BossDef, 7> BOSSES = {{
    { "hollow_stag", "The Hollow Stag", "Warden of the Moonlit Grove", 65, 58, 1, "boss_hollow_stag", 0x627e },
    { "crystal_guardian", "The Crystal Guardian", "Prism of the Hollows", 85, 20, 2, "boss_crystal_guardian", 0x7fcd },
    { "mothercap", "The Mothercap", "Sovereign of Spores", 105, 18, 2, "boss_mothercap", 0x6fec },
    { "sludge_empress", "The Sludge Empress", "Queen of Verdigris", 100, 34, 2, "boss_sludge_empress", 0x27f4 },
    { "clockwork_witch", "The Clockwork Witch", "Keeper of Stopped Time", 135, 55, 3, "boss_clockwork_witch", 0x3b5f },
    { "withered_everheart", "The Withered Everheart", "Source of the Evernight", 165, 18, 3, "boss_withered_everheart", 0x591f },
    { "nyarlathotep", "Nyarlathotep", "The Crawling Chaos", 260, 22, 3, "boss_nyarlathotep", 0xe3f },
}};

inline const EnemyDef* findEnemy(std::string_view id) {
    for (const auto& e : ENEMIES) if (id.data() == e.id) return &e;
    for (const auto& e : ENEMIES) if (id == e.id) return &e;
    return nullptr;
}
inline const BossDef* findBoss(std::string_view id) {
    for (const auto& b : BOSSES) if (id.data() == b.id) return &b;
    for (const auto& b : BOSSES) if (id == b.id) return &b;
    return nullptr;
}

// Enemies that spawn only on floors 6-7 drop hearts more often.
inline int heartDropPercent(std::string_view id) {
    if (id == "eldritch_spawn") return 15;
    return (id == "voidling" || id == "shadow_mote" || id == "night_weaver" ||
            id == "abyss_watcher" || id == "dread_knight") ? 30 : 18;
}

} // namespace Data
