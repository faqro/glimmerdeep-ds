#pragma once
#include <cstdint>
#include <array>
#include <string_view>

namespace Data {

enum class Rarity : uint8_t { common, uncommon, rare, super_rare, secret };
enum class WeaponStyle : uint8_t {
    melee_arc,
    bow,
    homing_staff,
    fireball,
    flamethrower,
    heavy_slam,
    heavy_sword,
    boomerang,
    prism_bounce,
    frost_needle,
    bubble,
    whip_pull,
    spin_flail,
    echo_blade,
    honey_slam,
    venom_blade,
    frost_blade,
    heavy_cannon,
    bounce_spore,
    comet_shot,
    fan_spread,
    lightning_horn,
    necromancy_staff,
    beam_prism,
    lance_charge,
};

struct WeaponDef {
    const char* id;
    const char* name;
    Rarity rarity;
    const char* description;
    WeaponStyle style;
    int damageQ4;
    int maxUses;
    int cooldownMs;
    int range;
    int staminaCost;
    int projectileSpeed;
    const char* iconKey;
    uint16_t color15;
    int price;
    bool merchantOnly;
};

inline constexpr std::array<WeaponDef, 40> WEAPONS = {{
    { "moonblade", "Moonblade", Rarity::common, "Fast slash (2 dmg)", WeaponStyle::melee_arc, 8, 30, 260, 34, 0, 0, "item_moonblade", 0x627e, 0, false },
    { "starstring_bow", "Starstring Bow", Rarity::common, "Star arrows (3 dmg)", WeaponStyle::bow, 12, 12, 360, 280, 0, 260, "item_starstring_bow", 0x339f, 0, false },
    { "wisp_staff", "Wisp Staff", Rarity::uncommon, "Homing wisps (2 dmg)", WeaponStyle::homing_staff, 8, 10, 420, 240, 0, 145, "item_wisp_staff", 0x77f0, 0, false },
    { "ember_staff", "Ember Staff", Rarity::rare, "Fireballs (2 dmg + burn)", WeaponStyle::fireball, 8, 32, 380, 240, 0, 185, "item_ember_staff", 0x19bf, 0, false },
    { "flamethrower", "Flamethrower", Rarity::rare, "Hold to spray continuous fire (15s total)", WeaponStyle::flamethrower, 2, 150, 0, 88, 0, 165, "item_flamethrower", 0x19bf, 30, false },
    { "cloudbreaker", "Cloudbreaker", Rarity::uncommon, "Heavy slam (5 dmg, 1 stam)", WeaponStyle::heavy_slam, 20, 12, 580, 42, 1, 0, "item_cloudbreaker", 0x7e97, 0, false },
    { "starcleaver", "Starcleaver", Rarity::uncommon, "4 dmg, cuts bolts, slow", WeaponStyle::heavy_sword, 16, 10, 880, 40, 0, 0, "item_starcleaver", 0x3b5f, 0, false },
    { "dream_reaper", "Dream Reaper", Rarity::rare, "Boomerang (4.5 dmg x2)", WeaponStyle::boomerang, 18, 10, 480, 140, 0, 285, "item_dream_reaper", 0x61df, 0, false },
    { "prism_wand", "Prism Wand", Rarity::rare, "0.25s piercing white laser (4 dmg)", WeaponStyle::prism_bounce, 16, 8, 450, 260, 0, 200, "item_prism_wand", 0x7fee, 0, false },
    { "frost_needle", "Frost Needle", Rarity::uncommon, "Slows foes (2 dmg)", WeaponStyle::frost_needle, 8, 12, 320, 220, 0, 220, "item_frost_needle", 0x7fd3, 0, false },
    { "bubble_wand", "Bubble Wand", Rarity::rare, "Traps foes (1 dmg)", WeaponStyle::bubble, 4, 16, 440, 170, 0, 120, "item_bubble_wand", 0x72df, 0, false },
    { "thorn_whip", "Thorn Whip", Rarity::common, "Pulls foes in (2 dmg)", WeaponStyle::whip_pull, 8, 16, 360, 46, 0, 0, "item_thorn_whip", 0x4f46, 0, false },
    { "lantern_flail", "Lantern Flail", Rarity::uncommon, "360 spin hit (3 dmg)", WeaponStyle::spin_flail, 12, 10, 460, 36, 0, 0, "item_lantern_flail", 0x3b5f, 0, false },
    { "echo_dagger", "Echo Dagger", Rarity::uncommon, "Strikes twice (2 dmg)", WeaponStyle::echo_blade, 8, 12, 340, 30, 0, 0, "item_echo_dagger", 0x7e18, 0, false },
    { "honey_hammer", "Honey Hammer", Rarity::uncommon, "3 dmg + slows foes", WeaponStyle::honey_slam, 12, 16, 500, 36, 0, 0, "item_honey_hammer", 0x12ff, 0, false },
    { "shadow_fork", "Shadow Fork", Rarity::super_rare, "Spear poke in a line (4 dmg, knockback)", WeaponStyle::melee_arc, 16, 16, 380, 64, 0, 0, "item_shadow_fork", 0x7971, 0, false },
    { "crescent_katana", "Crescent Katana", Rarity::rare, "Swift blade (3 dmg)", WeaponStyle::melee_arc, 12, 16, 210, 36, 0, 0, "item_crescent_katana", 0x627e, 0, false },
    { "vine_scythe", "Vine Scythe", Rarity::uncommon, "3 dmg + burn/rot", WeaponStyle::venom_blade, 12, 12, 400, 38, 0, 0, "item_vine_scythe", 0xfd3, 0, false },
    { "sun_rapier", "Sun Rapier", Rarity::common, "Long thrust (2 dmg)", WeaponStyle::melee_arc, 8, 14, 230, 42, 0, 0, "item_sun_rapier", 0x339f, 0, false },
    { "frost_fang", "Frost Fang", Rarity::uncommon, "Chill slash (3 dmg)", WeaponStyle::frost_blade, 12, 16, 320, 34, 0, 0, "item_frost_fang", 0x7fd3, 0, false },
    { "obsidian_axe", "Obsidian Axe", Rarity::rare, "5 dmg, heavy knock", WeaponStyle::heavy_slam, 20, 12, 650, 38, 1, 0, "item_obsidian_axe", 0x7955, 0, false },
    { "crystal_glaive", "Crystal Glaive", Rarity::uncommon, "Long reach (3 dmg)", WeaponStyle::melee_arc, 12, 12, 360, 46, 0, 0, "item_crystal_glaive", 0x7fcd, 0, false },
    { "star_cannon", "Star Cannon", Rarity::rare, "Heavy blast (5 dmg) & opens secret walls.", WeaponStyle::heavy_cannon, 20, 8, 360, 240, 1, 210, "item_star_cannon", 0x339f, 0, false },
    { "mushroom_staff", "Mushroom Staff", Rarity::uncommon, "Bouncing spores (2 dmg)", WeaponStyle::bounce_spore, 8, 12, 390, 240, 0, 165, "item_mushroom_staff", 0x59de, 0, false },
    { "comet_slingshot", "Comet Slingshot", Rarity::uncommon, "Gains dmg over range", WeaponStyle::comet_shot, 8, 12, 350, 260, 0, 230, "item_comet_slingshot", 0x7fac, 0, false },
    { "lunar_chakram", "Lunar Chakram", Rarity::rare, "Multi-slice lunar disc (2 dmg/tick)", WeaponStyle::boomerang, 8, 10, 360, 150, 0, 235, "item_lunar_chakram", 0x7f14, 0, false },
    { "spark_wand", "Spark Wand", Rarity::common, "30-deg spark arc (1 dmg)", WeaponStyle::fan_spread, 4, 14, 280, 200, 0, 215, "item_spark_wand", 0x47df, 0, false },
    { "void_orb", "Void Orb", Rarity::rare, "Heavy dark orb (4 dmg)", WeaponStyle::bow, 16, 10, 520, 220, 0, 140, "item_void_orb", 0x591f, 0, false },
    { "petal_fan", "Petal Fan", Rarity::common, "3-petal burst (1 dmg)", WeaponStyle::fan_spread, 4, 12, 360, 180, 0, 190, "item_petal_fan", 0x72df, 0, false },
    { "thunder_rod", "Thunder Rod", Rarity::rare, "Instant lightning bolt (3 dmg)", WeaponStyle::bow, 12, 7, 320, 260, 0, 310, "item_thunder_rod", 0x7fee, 0, false },
    { "acorn_blaster", "Acorn Blaster", Rarity::common, "Bouncy acorn (2 dmg)", WeaponStyle::bounce_spore, 8, 12, 350, 220, 0, 195, "item_acorn_blaster", 0x1db, 0, false },
    { "aurora_harp", "Aurora Harp", Rarity::rare, "Hold for homing notes (0.75 dmg)", WeaponStyle::homing_staff, 3, 36, 180, 240, 0, 160, "item_aurora_harp", 0x6fec, 0, false },
    { "slime_launcher", "Slime Launcher", Rarity::uncommon, "Slows foes (2 dmg)", WeaponStyle::frost_needle, 8, 12, 360, 210, 0, 175, "item_slime_launcher", 0x27f4, 0, false },
    { "astral_greatsword", "Astral Greatsword", Rarity::super_rare, "6 dmg, deflects bolts", WeaponStyle::heavy_sword, 24, 12, 620, 42, 1, 0, "item_astral_greatsword", 0x339f, 54, true },
    { "celestial_scepter", "Celestial Scepter", Rarity::super_rare, "4 dmg homing shock bolts", WeaponStyle::homing_staff, 16, 10, 360, 260, 0, 265, "item_celestial_scepter", 0x7fcd, 52, true },
    { "eclipse_bow", "Eclipse Bow", Rarity::super_rare, "3x 3-dmg spread", WeaponStyle::fan_spread, 12, 12, 380, 260, 0, 260, "item_eclipse_bow", 0x591f, 48, true },
    { "shugorons_horn", "Shugoron's Horn", Rarity::secret, "12 dmg strike + 5 dmg chain lightning to all foes", WeaponStyle::lightning_horn, 48, 7, 480, 38, 0, 0, "item_shugorons_horn", 0x12df, 0, false },
    { "umbral_lance", "Umbral Lance", Rarity::super_rare, "Charge through foes (replaces dash)", WeaponStyle::lance_charge, 16, 10, 500, 96, 1, 0, "item_umbral_lance", 0x7971, 0, false },
    { "black_staff", "Black Staff", Rarity::secret, "Raises up to 4 skeletons that follow you (7 uses)", WeaponStyle::necromancy_staff, 8, 7, 450, 220, 0, 0, "item_black_staff", 0x7e18, 0, false },
    { "haunters_eye", "Haunter's Eye", Rarity::secret, "Hold to fire burning light beam (15s total)", WeaponStyle::beam_prism, 12, 150, 0, 320, 0, 0, "item_haunters_eye", 0x12df, 0, false },
}};

inline const WeaponDef* findWeapon(std::string_view id) {
    for (const auto& w : WEAPONS) if (id.data() == w.id) return &w; // callers normally pass the table's own pointer
    for (const auto& w : WEAPONS) if (id == w.id) return &w;
    return nullptr;
}

} // namespace Data
