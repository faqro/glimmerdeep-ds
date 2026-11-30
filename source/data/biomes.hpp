#pragma once
#include <cstdint>
#include <array>

namespace Data {

enum class LevelModifierId : uint8_t {
    none = 0,
    lunar_bloom = 1,
    mischievous_spirits = 2,
    starfall = 3,
    enchanted_floors = 4,
    greedy_shadows = 5,
    sleepy_night = 6,
    wild_magic = 7,
    COUNT
};

struct LevelModifierDef {
    LevelModifierId id;
    const char* name;
    const char* description;
};

inline constexpr std::array<LevelModifierDef, 8> LEVEL_MODIFIERS = {{
    { LevelModifierId::none, "Quiet Night", "A calm, undisturbed floor." },
    { LevelModifierId::lunar_bloom, "Lunar Bloom", "Healing is 50% stronger." },
    { LevelModifierId::mischievous_spirits, "Mischievous Spirits", "Enemies move slightly faster." },
    { LevelModifierId::starfall, "Starfall", "Extra shards shimmer in chests." },
    { LevelModifierId::enchanted_floors, "Enchanted Floors", "Player movement speed +15%." },
    { LevelModifierId::greedy_shadows, "Greedy Shadows", "Enemies drop +1 shard." },
    { LevelModifierId::sleepy_night, "Sleepy Night", "Enemies move 15% slower." },
    { LevelModifierId::wild_magic, "Wild Magic", "Projectiles fly 20% faster." },
}};

enum class HazardKind : uint8_t { bramble, crystal_spike, spore_pool, acid_pool, cursed_tile, void_rift };

struct BiomeDef {
    const char* id;
    int level;
    const char* name;
    const char* subtitle;
    uint16_t floorDark15;
    uint16_t floorLight15;
    uint16_t wallDark15;
    uint16_t wallTop15;
    uint16_t accent15;
    uint16_t ambientGlow15;
    const char* enemyPool[8];
    int enemyPoolCount;
    const char* elitePool[4];
    int elitePoolCount;
    const char* bossId;
    HazardKind hazardKind;
    const char* loreSnippet;
};

inline constexpr std::array<BiomeDef, 7> BIOMES = {{
    { "moonlit_grove", 1, "The Moonlit Grove", "Soft shadows & sleepy roots", 0x1442, 0x1c63, 0x2484, 0x3ce8, 0x627e, 0x30a7, { "slimelet", "tiny_moth", "sleepy_mushroom", "glimmer_eye", nullptr, nullptr, nullptr, nullptr }, 4, { "crystal_beetle", "puffcap", nullptr, nullptr }, 2, "hollow_stag", HazardKind::bramble, "Once, the Everheart sang to every root. Now only moths remember the tune." },
    { "crystal_hollows", 2, "The Crystal Hollows", "Singing shards & deep echoes", 0x1861, 0x2482, 0x30c3, 0x51a9, 0x7fcd, 0x3923, { "crystal_beetle", "wisp_bat", "glimmer_eye", "prism_mite", "echo_wisp", "cave_crawler", "shard_golem", nullptr }, 7, { "crystal_beetle", "shard_golem", "haunted_armour", nullptr }, 3, "crystal_guardian", HazardKind::crystal_spike, "The crystals grew around the fallen sap, trapping starlight inside stone." },
    { "fungal_kingdom", 3, "The Fungal Kingdom", "Glowing caps & drifting spores", 0x1443, 0x1c65, 0x2887, 0x450d, 0x6fec, 0x2c89, { "puffcap", "spore_spirit", "sleepy_mushroom", "mycelium_mite", "glow_toadstool", "rot_moth", "spore_eye", "moss_hulk" }, 8, { "puffcap", "moss_hulk", "corrupted_flower", nullptr }, 3, "mothercap", HazardKind::spore_pool, "The Mothercap whispers that rot is just another kind of bloom." },
    { "verdigris_depths", 4, "The Verdigris Depths", "Bubbling pools & ancient copper", 0x1082, 0x18c3, 0x2104, 0x35c7, 0x27f4, 0x1d23, { "acid_blob", "corrupted_flower", "copper_scarab", "ooze_ling", "brine_wraith", "brass_sentinel", nullptr, nullptr }, 6, { "acid_blob", "brass_sentinel", "haunted_armour", nullptr }, 3, "sludge_empress", HazardKind::acid_pool, "Even the brass pipes of the old wardens turned green beneath the weeping roots." },
    { "forgotten_reliquary", 5, "The Forgotten Reliquary", "Ticking gears & dusty rose", 0x1044, 0x1866, 0x20a8, 0x3550, 0x3b5f, 0x20aa, { "haunted_armour", "button_doll", "clockwork_tick", "porcelain_mask", "pendulum_knight", "velvet_moth", "gear_golem", nullptr }, 7, { "haunted_armour", "pendulum_knight", "gear_golem", nullptr }, 3, "clockwork_witch", HazardKind::cursed_tile, "Someone locked the reliquary from the inside to keep time from spilling out." },
    { "the_evernight", 6, "The Evernight", "Heart of the withered roots", 0x821, 0x1442, 0x2043, 0x38a9, 0x591f, 0x2445, { "voidling", "button_doll", "shadow_mote", "night_weaver", "abyss_watcher", "dread_knight", nullptr, nullptr }, 6, { "voidling", "dread_knight", "haunted_armour", nullptr }, 3, "withered_everheart", HazardKind::void_rift, "At the bottom of the world, the Everheart waits—quiet, cold, and still dreaming." },
    { "the_crawling_chaos", 7, "The Outer Threshold", "Where ancient shadows breathe", 0x842, 0xc42, 0xc21, 0x1843, 0xdbf, 0x801, { "voidling", "shadow_mote", "night_weaver", "abyss_watcher", "dread_knight", nullptr, nullptr, nullptr }, 5, { "dread_knight", "abyss_watcher", nullptr, nullptr }, 2, "nyarlathotep", HazardKind::void_rift, "Eight sealed chambers guard the threshold of the Crawling Chaos." },
}};

} // namespace Data
