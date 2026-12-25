#include "scenes.hpp"
#include "scene_ui.hpp"
#include "../core/input.hpp"
#include "../core/audio.hpp"
#include "../core/save.hpp"
#include "../data/enemies.hpp"
#include "../data/biomes.hpp"
#include "../data/weapons.hpp"
#include "../data/items.hpp"
#include "../gfx/font.hpp"
#include "../gfx/renderer.hpp"
#include "../gfx/asset_ids.hpp"
#include <nds.h>
#include <cstdio>
#include <cstring>

namespace {

constexpr int ITEMS_PER_PAGE = 8;
constexpr int WEAPON_COUNT = (int)Data::WEAPONS.size();
constexpr int CONSUMABLE_COUNT = (int)Data::CONSUMABLES.size();
constexpr int ARTIFACT_COUNT = (int)Data::ARTIFACTS.size();
constexpr int ITEM_TOTAL = WEAPON_COUNT + CONSUMABLE_COUNT + ARTIFACT_COUNT;
constexpr int MAX_ENTRIES = 80;

enum Category { CAT_ENEMIES = 0, CAT_BOSSES = 1, CAT_ITEMS = 2 };
const char* const TAB_LABELS[3] = { "ENEMIES", "BOSSES", "ITEMS" };
constexpr int TAB_TX[3] = { 1, 11, 21 };
constexpr int TAB_W = 10;

constexpr int LIST_TY = 4;
constexpr int NAV_TY = 21;

struct Entry {
    uint8_t idx;       // enemy / boss index, or unified item index
    bool discovered;
    Data::Rarity rarity;
};

int s_cat = CAT_ENEMIES;
int s_page = 0;
int s_selected = 0;
Entry s_entries[MAX_ENTRIES];
int s_entryCount = 0;

const char* behaviorName(Data::EnemyBehavior b) {
    switch (b) {
        case Data::EnemyBehavior::chase: return "CHASE";
        case Data::EnemyBehavior::orbit: return "ORBIT";
        case Data::EnemyBehavior::strafe: return "STRAFE";
        case Data::EnemyBehavior::charge: return "CHARGE";
        case Data::EnemyBehavior::ambush: return "AMBUSH";
        case Data::EnemyBehavior::zone: return "ZONE";
        case Data::EnemyBehavior::shielded: return "SHIELDED";
    }
    return "";
}

const char* rarityName(Data::Rarity r) {
    switch (r) {
        case Data::Rarity::common: return "COMMON";
        case Data::Rarity::uncommon: return "UNCOMMON";
        case Data::Rarity::rare: return "RARE";
        case Data::Rarity::super_rare: return "SUPER_RARE";
        case Data::Rarity::secret: return "SECRET";
    }
    return "";
}

// RARITY_COLORS: white / 55ff88 / 5eb8ff / c084fc / ffb326
Gfx::TextColor rarityColor(Data::Rarity r) {
    switch (r) {
        case Data::Rarity::common: return Gfx::COL_WHITE;
        case Data::Rarity::uncommon: return Gfx::COL_LGREEN;
        case Data::Rarity::rare: return Gfx::COL_BLUE;
        case Data::Rarity::super_rare: return Gfx::COL_VIOLET;
        case Data::Rarity::secret: return Gfx::COL_ORANGE;
    }
    return Gfx::COL_WHITE;
}

Data::Rarity itemRarity(int u) {
    if (u < WEAPON_COUNT) return Data::WEAPONS[u].rarity;
    if (const auto* c = Data::journalConsumable(u - WEAPON_COUNT)) return c->rarity;
    return Data::journalArtifact(u - WEAPON_COUNT)->rarity;
}

const char* itemName(int u) {
    if (u < WEAPON_COUNT) return Data::WEAPONS[u].name;
    if (const auto* c = Data::journalConsumable(u - WEAPON_COUNT)) return c->name;
    return Data::journalArtifact(u - WEAPON_COUNT)->name;
}

const char* itemDesc(int u) {
    if (u < WEAPON_COUNT) return Data::WEAPONS[u].description;
    if (const auto* c = Data::journalConsumable(u - WEAPON_COUNT)) return c->description;
    return Data::journalArtifact(u - WEAPON_COUNT)->description;
}

const char* itemIconKey(int u) {
    if (u < WEAPON_COUNT) return Data::WEAPONS[u].iconKey;
    if (const auto* c = Data::journalConsumable(u - WEAPON_COUNT)) return c->iconKey;
    return Data::journalArtifact(u - WEAPON_COUNT)->iconKey;
}

const char* itemKindName(int u) {
    if (u < WEAPON_COUNT) return "WEAPON";
    if (Data::journalConsumable(u - WEAPON_COUNT)) return "ITEM";
    return "ARTIFACT";
}

// Stable insertion sort by rarity (JS Array.sort is stable)
void sortByRarity(Entry* arr, int n) {
    for (int i = 1; i < n; i++) {
        Entry e = arr[i];
        int j = i - 1;
        while (j >= 0 && (int)arr[j].rarity > (int)e.rarity) { arr[j + 1] = arr[j]; j--; }
        arr[j + 1] = e;
    }
}

// Encountered entries first (in discovery order; items by rarity then discovery order), then the rest
// First level (1-based) whose enemy or elite pool contains the enemy; unlisted enemies sort last
int firstLevel(const char* id) {
    for (const auto& b : Data::BIOMES) {
        for (int k = 0; k < b.enemyPoolCount; k++) if (std::strcmp(b.enemyPool[k], id) == 0) return b.level;
        for (int k = 0; k < b.elitePoolCount; k++) if (std::strcmp(b.elitePool[k], id) == 0) return b.level;
    }
    return 99;
}

bool enemyBefore(int a, int b) {
    int la = firstLevel(Data::ENEMIES[a].id), lb = firstLevel(Data::ENEMIES[b].id);
    if (la != lb) return la < lb;
    return Data::ENEMIES[a].hp < Data::ENEMIES[b].hp;
}
void buildEntries() {
    const JournalSave& j = g_save.journal();
    s_entryCount = 0;
    if (s_cat == CAT_ENEMIES) {
        for (int i = 0; i < (int)Data::ENEMIES.size(); i++)
            s_entries[s_entryCount++] = { (uint8_t)i, g_save.isEnemyDiscovered(i), Data::Rarity::common };
        // Ordered by the first level the enemy appears on, then by health (lowest first)
        for (int i = 1; i < s_entryCount; i++) {
            Entry e = s_entries[i];
            int j2 = i - 1;
            while (j2 >= 0 && enemyBefore(e.idx, s_entries[j2].idx)) { s_entries[j2 + 1] = s_entries[j2]; j2--; }
            s_entries[j2 + 1] = e;
        }
    } else if (s_cat == CAT_BOSSES) {
        for (int i = 0; i < j.bossOrderCount; i++) s_entries[s_entryCount++] = { j.bossOrder[i], true, Data::Rarity::common };
        for (int i = 0; i < (int)Data::BOSSES.size(); i++)
            if (!g_save.isBossDiscovered(i)) s_entries[s_entryCount++] = { (uint8_t)i, false, Data::Rarity::common };
    } else {
        for (int i = 0; i < j.itemOrderCount; i++)
            s_entries[s_entryCount++] = { j.itemOrder[i], true, itemRarity(j.itemOrder[i]) };
        sortByRarity(s_entries, s_entryCount);
        int firstUndiscovered = s_entryCount;
        for (int u = 0; u < ITEM_TOTAL; u++)
            if (!g_save.isItemDiscovered(u)) s_entries[s_entryCount++] = { (uint8_t)u, false, itemRarity(u) };
        sortByRarity(s_entries + firstUndiscovered, s_entryCount - firstUndiscovered);
    }
}

const char* entryName(const Entry& e) {
    if (s_cat == CAT_ENEMIES) return Data::ENEMIES[e.idx].name;
    if (s_cat == CAT_BOSSES) return Data::BOSSES[e.idx].name;
    return itemName(e.idx);
}

int totalPages() {
    int p = (s_entryCount + ITEMS_PER_PAGE - 1) / ITEMS_PER_PAGE;
    return p < 1 ? 1 : p;
}

void redraw() {
    Gfx::clearText(false);
    Gfx::clearText(true);
    Gfx::g_renderer.clearRoomMap();
    Gfx::g_renderer.clearSubUi();

    if (s_page > totalPages() - 1) s_page = totalPages() - 1;
    const int start = s_page * ITEMS_PER_PAGE;
    if (s_selected < start || s_selected >= start + ITEMS_PER_PAGE || s_selected >= s_entryCount) s_selected = start;

    // ---- Top screen: header + detail panel ----
    Gfx::drawText(false, 1, 1, "LORE JOURNAL", Gfx::COL_PINK);
    int discoveredCount = 0;
    for (int i = 0; i < s_entryCount; i++) if (s_entries[i].discovered) discoveredCount++;
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%d / %d", discoveredCount, s_entryCount);
    SceneUi::drawTextRight(false, 30, 1, buf, Gfx::COL_MINT);

    if (s_selected < s_entryCount) {
        const Entry& e = s_entries[s_selected];
        const char* title = "???";
        Gfx::TextColor titleCol = Gfx::COL_GRAY;
        Gfx::TextColor descCol = Gfx::COL_PURPLE;
        const char* desc = "Not yet encountered.";
        if (s_cat == CAT_ITEMS) titleCol = rarityColor(e.rarity);
        if (e.discovered) {
            title = entryName(e);
            titleCol = (s_cat == CAT_ITEMS) ? rarityColor(e.rarity) : Gfx::COL_YELLOW;
            if (s_cat == CAT_ENEMIES) {
                const auto& en = Data::ENEMIES[e.idx];
                std::snprintf(buf, sizeof(buf), "HP %d | DMG %d | %s", en.hp, en.damage, behaviorName(en.behavior));
            } else if (s_cat == CAT_BOSSES) {
                const auto& b = Data::BOSSES[e.idx];
                std::snprintf(buf, sizeof(buf), "%s (HP %d, DMG %d)", b.subtitle, b.hp, b.damage);
            } else {
                std::snprintf(buf, sizeof(buf), "[%s - %s] %s", itemKindName(e.idx), rarityName(e.rarity), itemDesc(e.idx));
            }
            desc = buf;
        } else {
            descCol = Gfx::COL_GRAY;
        }
        SceneUi::drawWrapped(false, 1, 11, 30, 2, title, titleCol, true);
        SceneUi::drawWrapped(false, 1, 14, 30, 7, desc, descCol, true);
    } else {
        Gfx::drawTextCentered(false, 11, "NO ENTRIES", Gfx::COL_WHITE);
    }

    // ---- Bottom screen: tabs, list, navigation ----
    for (int c = 0; c < 3; c++) {
        bool sel = (c == s_cat);
        Gfx::g_renderer.fillSubRect(TAB_TX[c], 0, TAB_W, 3, sel ? Gfx::RT_UI_SLOT_SEL : Gfx::RT_UI_SLOT);
        int len = (int)std::strlen(TAB_LABELS[c]);
        Gfx::drawText(true, TAB_TX[c] + (TAB_W - len) / 2, 1, TAB_LABELS[c], sel ? Gfx::COL_PINK : Gfx::COL_WHITE);
    }
    for (int i = 0; i < ITEMS_PER_PAGE && start + i < s_entryCount; i++) {
        const Entry& e = s_entries[start + i];
        int ty = LIST_TY + i * 2;
        bool sel = (start + i == s_selected);
        if (sel) Gfx::g_renderer.fillSubRect(0, ty, 32, 2, Gfx::RT_UI_PANEL, 15);
        Gfx::TextColor col = e.discovered ? (sel ? Gfx::COL_YELLOW : Gfx::COL_WHITE) : Gfx::COL_GRAY;
        if (e.discovered && s_cat == CAT_ITEMS && !sel) col = rarityColor(e.rarity);
        Gfx::drawText(true, 1, ty, sel ? ">" : " ", Gfx::COL_YELLOW);
        Gfx::drawText(true, 5, ty, e.discovered ? entryName(e) : "???", col);
    }
    Gfx::g_renderer.fillSubRect(0, NAV_TY, 8, 3, Gfx::RT_UI_SLOT);
    Gfx::drawText(true, 1, NAV_TY + 1, "< PREV", s_page > 0 ? Gfx::COL_WHITE : Gfx::COL_GRAY);
    std::snprintf(buf, sizeof(buf), "%d / %d", s_page + 1, totalPages());
    Gfx::drawText(true, 12 - (int)std::strlen(buf) / 2, NAV_TY + 1, buf, Gfx::COL_PURPLE);
    Gfx::g_renderer.fillSubRect(15, NAV_TY, 8, 3, Gfx::RT_UI_SLOT);
    Gfx::drawText(true, 16, NAV_TY + 1, "NEXT >", s_page + 1 < totalPages() ? Gfx::COL_WHITE : Gfx::COL_GRAY);
    Gfx::g_renderer.fillSubRect(24, NAV_TY, 8, 3, Gfx::RT_UI_SLOT);
    Gfx::drawText(true, 26, NAV_TY + 1, "BACK", Gfx::COL_WHITE);
}

void selectCategory(int c) {
    if (c == s_cat) return;
    g_audio.playSfx(SfxId::pickup);
    s_cat = c;
    s_page = 0;
    s_selected = 0;
    buildEntries();
    redraw();
}

void gotoPage(int page) {
    g_audio.playSfx(SfxId::swing);
    s_page = page;
    s_selected = s_page * ITEMS_PER_PAGE;
    redraw();
}

void moveSelection(int delta) {
    int next = s_selected + delta;
    if (next < 0 || next >= s_entryCount) return;
    g_audio.playSfx(SfxId::swing);
    s_selected = next;
    s_page = s_selected / ITEMS_PER_PAGE;
    redraw();
}

void goBack() {
    g_audio.playSfx(SfxId::hit);
    g_scenes.start(SceneId::menu);
}

} // namespace

void journalSceneEnter() {
    s_cat = CAT_ENEMIES;
    s_page = 0;
    s_selected = 0;
    SceneUi::setBackdrop(RGB15(1, 1, 4), RGB15(1, 1, 4));
    buildEntries();
    redraw();
}

void journalSceneUpdate() {
    if (g_input.down & KEY_L) { selectCategory((s_cat + 2) % 3); return; }
    if (g_input.down & KEY_R) { selectCategory((s_cat + 1) % 3); return; }
    if (g_input.down & KEY_LEFT) { if (s_page > 0) gotoPage(s_page - 1); return; }
    if (g_input.down & KEY_RIGHT) { if (s_page + 1 < totalPages()) gotoPage(s_page + 1); return; }
    if (g_input.down & KEY_UP) { moveSelection(-1); return; }
    if (g_input.down & KEY_DOWN) { moveSelection(1); return; }
    if (g_input.attackDown()) { goBack(); return; }

    for (int c = 0; c < 3; c++) {
        if (SceneUi::touchInTiles(TAB_TX[c], 0, TAB_W, 3)) { selectCategory(c); return; }
    }
    const int start = s_page * ITEMS_PER_PAGE;
    for (int i = 0; i < ITEMS_PER_PAGE && start + i < s_entryCount; i++) {
        if (SceneUi::touchInTiles(0, LIST_TY + i * 2, 32, 2)) {
            g_audio.playSfx(SfxId::swing);
            s_selected = start + i;
            redraw();
            return;
        }
    }
    if (SceneUi::touchInTiles(0, NAV_TY, 8, 3)) { if (s_page > 0) gotoPage(s_page - 1); return; }
    if (SceneUi::touchInTiles(15, NAV_TY, 8, 3)) { if (s_page + 1 < totalPages()) gotoPage(s_page + 1); return; }
    if (SceneUi::touchInTiles(24, NAV_TY, 8, 3)) { goBack(); return; }
}

void journalSceneRender() {
    Gfx::g_renderer.beginFrame();
    if (s_selected < s_entryCount) {
        const Entry& e = s_entries[s_selected];
        const int cx = 128, cy = 56;
        Gfx::Renderer::SpriteFx fx;
        fx.scaleX = fx.scaleY = 512;
        fx.tint = e.discovered ? 0 : 0x0b0917;
        if (s_cat == CAT_ENEMIES) {
            Gfx::g_renderer.drawTopEnemyFx(cx, cy, Assets::findEnemySprite(Data::ENEMIES[e.idx].spriteKey), 0, false,
                                           fx.tint, 512);
        } else if (s_cat == CAT_BOSSES) {
            if (e.discovered) Gfx::g_renderer.drawTopBossFx(cx, cy, Assets::findBossSprite(Data::BOSSES[e.idx].spriteKey), 0, false);
        } else {
            Gfx::g_renderer.drawTopItemEx(cx, cy, Assets::findItemIcon(itemIconKey(e.idx)), fx);
        }
    }

    const int start = s_page * ITEMS_PER_PAGE;
    for (int i = 0; i < ITEMS_PER_PAGE && start + i < s_entryCount; i++) {
        const Entry& e = s_entries[start + i];
        if (!e.discovered) continue;
        int x = 20, y = (LIST_TY + i * 2) * 8;
        if (s_cat == CAT_ENEMIES) Gfx::g_renderer.drawSubItemIcon(x, y, Assets::findEnemySprite(Data::ENEMIES[e.idx].spriteKey));
        else if (s_cat == CAT_ITEMS) Gfx::g_renderer.drawSubItemIcon(x, y, Assets::findItemIcon(itemIconKey(e.idx)));
    }
    Gfx::g_renderer.endFrame();
}
