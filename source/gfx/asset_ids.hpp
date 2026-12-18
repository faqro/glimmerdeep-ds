#pragma once
#include <string_view>
#include <cstdint>

namespace Assets {

inline constexpr int PLAYER_BASE = 0; // 6 frames x 2 cells (16x32 tall OAM): idle0, idle1, walk0, walk1, dodge, downed
inline constexpr int ENEMY_BASE = 12;
inline constexpr int ITEM_BASE = 86;
inline constexpr int PROJ_BASE = 158;
inline constexpr int ENV_BASE = 175;
inline constexpr int TALL_BASE = 201; // 16x32 env objects (2 cells each)
inline constexpr int BIG_BASE = 209;   // 32x32 env objects (4 cells each, TL TR BL BR)
inline constexpr int HUD_BASE = 225;
inline constexpr int ATLAS_CELLS = 235;
inline constexpr int ENEMY_COUNT = 37;
inline constexpr int BOSS_COUNT = 7;
inline constexpr int ITEM_ICON_COUNT = 72; // the Umbral Lance and Pocket Watch icons live in the spare cells 233/234 after the HUD cells
inline constexpr int PROJ_COUNT = 17;
inline constexpr int ENV_COUNT = 26;
inline constexpr int TALL_COUNT = 4;
inline constexpr int BIG_COUNT = 4;

inline int findEnemySpriteScan(std::string_view key) {
    if (key == "ally_skeleton") return 12;
    if (key == "enemy_abyss_watcher") return 14;
    if (key == "enemy_acid_blob") return 16;
    if (key == "enemy_brass_sentinel") return 18;
    if (key == "enemy_brine_wraith") return 20;
    if (key == "enemy_button_doll") return 22;
    if (key == "enemy_cave_crawler") return 24;
    if (key == "enemy_clockwork_tick") return 26;
    if (key == "enemy_copper_scarab") return 28;
    if (key == "enemy_corrupted_flower") return 30;
    if (key == "enemy_crystal_beetle") return 32;
    if (key == "enemy_dread_knight") return 34;
    if (key == "enemy_echo_wisp") return 36;
    if (key == "enemy_eldritch_spawn") return 38;
    if (key == "enemy_gear_golem") return 40;
    if (key == "enemy_glimmer_eye") return 42;
    if (key == "enemy_glow_toadstool") return 44;
    if (key == "enemy_haunted_armour") return 46;
    if (key == "enemy_moss_hulk") return 48;
    if (key == "enemy_mycelium_mite") return 50;
    if (key == "enemy_night_weaver") return 52;
    if (key == "enemy_ooze_ling") return 54;
    if (key == "enemy_pendulum_knight") return 56;
    if (key == "enemy_porcelain_mask") return 58;
    if (key == "enemy_prism_mite") return 60;
    if (key == "enemy_puffcap") return 62;
    if (key == "enemy_rot_moth") return 64;
    if (key == "enemy_shadow_mote") return 66;
    if (key == "enemy_shard_golem") return 68;
    if (key == "enemy_sleepy_mushroom") return 70;
    if (key == "enemy_slimelet") return 72;
    if (key == "enemy_spore_eye") return 74;
    if (key == "enemy_spore_spirit") return 76;
    if (key == "enemy_tiny_moth") return 78;
    if (key == "enemy_velvet_moth") return 80;
    if (key == "enemy_voidling") return 82;
    if (key == "enemy_wisp_bat") return 84;
    return 12;
}

inline int findBossSpriteScan(std::string_view key) {
    if (key == "boss_clockwork_witch") return 0;
    if (key == "boss_crystal_guardian") return 2;
    if (key == "boss_hollow_stag") return 4;
    if (key == "boss_mothercap") return 6;
    if (key == "boss_nyarlathotep") return 8;
    if (key == "boss_sludge_empress") return 10;
    if (key == "boss_withered_everheart") return 12;
    return 0;
}

inline int findItemIconScan(std::string_view key) {
    if (key == "fx_vine_scythe") return 86;
    if (key == "icon_prohibited") return 87;
    if (key == "item_acorn_blaster") return 88;
    if (key == "item_astral_greatsword") return 89;
    if (key == "item_aurora_harp") return 90;
    if (key == "item_black_staff") return 91;
    if (key == "item_blink_scroll") return 92;
    if (key == "item_bubble_wand") return 93;
    if (key == "item_celestial_scepter") return 94;
    if (key == "item_chaos_dice") return 95;
    if (key == "item_chrono_hourglass") return 96;
    if (key == "item_cloudbreaker") return 97;
    if (key == "item_comet_slingshot") return 98;
    if (key == "item_crescent_katana") return 99;
    if (key == "item_crystal_glaive") return 100;
    if (key == "item_decoy_plush") return 101;
    if (key == "item_disco_prism") return 102;
    if (key == "item_dream_reaper") return 103;
    if (key == "item_echo_dagger") return 104;
    if (key == "item_eclipse_bow") return 105;
    if (key == "item_ember_staff") return 106;
    if (key == "item_everheart_core") return 107;
    if (key == "item_everheart_elixir") return 108;
    if (key == "item_fairy_dust") return 109;
    if (key == "item_flamethrower") return 110;
    if (key == "item_frost_fang") return 111;
    if (key == "item_frost_needle") return 112;
    if (key == "item_glass_heart") return 113;
    if (key == "item_grappling_hook") return 114;
    if (key == "item_gravity_jar") return 115;
    if (key == "item_haunters_eye") return 116;
    if (key == "item_heart") return 117;
    if (key == "item_heartdew_potion") return 118;
    if (key == "item_honey_hammer") return 119;
    if (key == "item_lantern_flail") return 120;
    if (key == "item_lucky_acorn") return 121;
    if (key == "item_lucky_backpack") return 122;
    if (key == "item_lunar_chakram") return 123;
    if (key == "item_meteor_whistle") return 124;
    if (key == "item_umbral_lance") return 233;
    if (key == "item_pocket_watch") return 234;
    if (key == "item_moonblade") return 125;
    if (key == "item_moonmilk") return 126;
    if (key == "item_moth_crown") return 127;
    if (key == "item_mushroom_staff") return 128;
    if (key == "item_necromancy_altar") return 129;
    if (key == "item_obsidian_axe") return 130;
    if (key == "item_petal_fan") return 131;
    if (key == "item_pocket_fireworks") return 132;
    if (key == "item_prism_wand") return 133;
    if (key == "item_revive_totem") return 134;
    if (key == "item_shadow_fork") return 135;
    if (key == "item_shard") return 136;
    if (key == "item_shugorons_horn") return 137;
    if (key == "item_slime_launcher") return 138;
    if (key == "item_spark_wand") return 139;
    if (key == "item_star_bomb") return 140;
    if (key == "item_star_cannon") return 141;
    if (key == "item_starcleaver") return 142;
    if (key == "item_starlight_brew") return 143;
    if (key == "item_starlight_flask") return 144;
    if (key == "item_starseed") return 145;
    if (key == "item_starstring_bow") return 146;
    if (key == "item_sun_rapier") return 147;
    if (key == "item_swap_orb") return 148;
    if (key == "item_syringe") return 149;
    if (key == "item_thorn_whip") return 150;
    if (key == "item_thunder_rod") return 151;
    if (key == "item_tiny_comet") return 152;
    if (key == "item_titan_shroom") return 153;
    if (key == "item_vine_scythe") return 154;
    if (key == "item_void_orb") return 155;
    if (key == "item_wandering_eye") return 156;
    if (key == "item_wisp_staff") return 157;
    return 136; // Phaser falls back to item_shard for unknown item textures
}

inline int findProjSpriteScan(std::string_view key) {
    if (key == "particle_spark") return 158;
    if (key == "particle_star") return 159;
    if (key == "proj_arrow") return 160;
    if (key == "proj_gear") return 161;
    if (key == "proj_glob") return 162;
    if (key == "proj_lunar_chakram") return 163;
    if (key == "proj_needle") return 164;
    if (key == "proj_note_0") return 165;
    if (key == "proj_note_1") return 166;
    if (key == "proj_note_2") return 167;
    if (key == "proj_note_3") return 168;
    if (key == "proj_orb") return 169;
    if (key == "proj_shadow_wisp") return 170;
    if (key == "proj_shard") return 171;
    if (key == "proj_spore") return 172;
    if (key == "proj_star") return 173;
    if (key == "proj_void_bolt") return 174;
    return 158;
}

inline int findEnvSpriteScan(std::string_view key) {
    if (key == "obj_beam_target") return 175;
    if (key == "obj_beam_target_lit") return 176;
    if (key == "obj_block_goal") return 177;
    if (key == "obj_block_goal_lit") return 178;
    if (key == "obj_chest_closed") return 179;
    if (key == "obj_chest_open") return 180;
    if (key == "obj_crate") return 181;
    if (key == "obj_crystal_shield") return 182;
    if (key == "obj_emitter") return 183;
    if (key == "obj_mirror_backslash") return 184;
    if (key == "obj_mirror_slash") return 185;
    if (key == "obj_plate") return 186;
    if (key == "obj_plate_lit") return 187;
    if (key == "obj_push_block") return 188;
    if (key == "obj_reset_rune") return 189;
    if (key == "obj_spike_active") return 190;
    if (key == "obj_spike_idle") return 191;
    if (key == "obj_spike_mid") return 192;
    if (key == "prop_lantern") return 193;
    if (key == "prop_mushroom") return 194;
    if (key == "tile_acid_0") return 195;
    if (key == "tile_acid_1") return 196;
    if (key == "tile_acid_2") return 197;
    if (key == "tile_lava_0") return 198;
    if (key == "tile_lava_1") return 199;
    if (key == "tile_lava_2") return 200;
    if (key == "obj_altar") return 201;
    if (key == "obj_merchant") return 203;
    if (key == "obj_shrine") return 205;
    if (key == "obj_anvil") return 207;
    if (key == "obj_portal") return 213;
    if (key == "prop_pillar") return 217;
    if (key == "prop_pillar_broken") return 221;
    return 175;
}

// 32x32 dithered radial glow (use with blended OAM + tint)
inline constexpr int GLOW_SOFT = 209;

inline int findHudSprite(std::string_view key) {
    if (key == "ui_heart_full") return 0;
    if (key == "ui_heart_half") return 1;
    if (key == "ui_heart_empty") return 2;
    if (key == "ui_shield") return 3;
    if (key == "ui_stam_full") return 4;
    if (key == "ui_stam_empty") return 5;
    if (key == "ui_heart_q1") return 6;
    if (key == "ui_heart_q3") return 7;
    return 0;
}

// The scans above are string-compare chains; callers pass string literals or static table strings, so each result is
// memoised by string address (direct-mapped, 64 slots per lookup kind).
namespace detail {
struct Memo { const char* p; int16_t len; int16_t v; };
template <int Tag, int (*Scan)(std::string_view)>
inline int memoFind(std::string_view key) {
    static Memo memo[64];
    Memo& m = memo[(reinterpret_cast<uintptr_t>(key.data()) >> 2) & 63];
    if (m.p == key.data() && m.p && m.len == (int16_t)key.size()) return m.v;
    const int v = Scan(key);
    m = { key.data(), (int16_t)key.size(), (int16_t)v };
    return v;
}
} // namespace detail

inline int findEnemySprite(std::string_view key) { return detail::memoFind<0, findEnemySpriteScan>(key); }
inline int findBossSprite(std::string_view key) { return detail::memoFind<1, findBossSpriteScan>(key); }
inline int findItemIcon(std::string_view key) { return detail::memoFind<2, findItemIconScan>(key); }
inline int findProjSprite(std::string_view key) { return detail::memoFind<3, findProjSpriteScan>(key); }
inline int findEnvSprite(std::string_view key) { return detail::memoFind<4, findEnvSpriteScan>(key); }

} // namespace Assets
