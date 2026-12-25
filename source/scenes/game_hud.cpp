#include "game_hud.hpp"
#include "../core/save.hpp"
#include "../data/biomes.hpp"
#include "../game/dungeon_gen.hpp"
#include "../gfx/asset_ids.hpp"
#include "../gfx/merchant_art.hpp"
#include "../gfx/renderer.hpp"
#include <cstdio>
#include <cstring>

namespace GameHud {

using namespace Game;

namespace {

constexpr int MAX_LINE = 40;

// printf-free unsigned formatting for the per-frame HUD numbers (newlib's vfprintf costs thousands of cycles per call)
char* putUInt(char* out, uint32_t v, int minDigits) {
    char tmp[11];
    int n = 0;
    do { tmp[n++] = (char)('0' + v % 10); v /= 10; } while (v);
    while (n < minDigits) tmp[n++] = '0';
    while (n) *out++ = tmp[--n];
    return out;
}

int wrapLines(const char* text, int width, char lines[][MAX_LINE], int maxLines) {
    int n = 0;
    if (!text) return 0;
    const char* p = text;
    while (*p && n < maxLines) {
        while (*p == ' ') p++;
        if (!*p) break;
        int len = (int)std::strlen(p);
        if (len <= width) {
            std::memcpy(lines[n], p, (size_t)len);
            lines[n++][len] = '\0';
            break;
        }
        int cut = width;
        while (cut > 0 && p[cut] != ' ') cut--;
        if (cut == 0) cut = width;
        std::memcpy(lines[n], p, (size_t)cut);
        lines[n++][cut] = '\0';
        p += cut;
    }
    return n;
}

int drawWrapped(bool sub, int tx, int ty, int width, int maxLines, const char* text, Gfx::TextColor col, bool centered = false) {
    char lines[4][MAX_LINE];
    int n = wrapLines(text, width, lines, maxLines > 4 ? 4 : maxLines);
    for (int i = 0; i < n; i++) {
        if (centered) Gfx::drawTextCentered(sub, ty + i, lines[i], col);
        else Gfx::drawText(sub, tx, ty + i, lines[i], col);
    }
    return n;
}

void drawBar3(bool sub, int tx, int ty, int tiles, int fillPx, Gfx::TextColor col) {
    for (int i = 0; i < tiles; i++) {
        int k = fillPx - i * 8;
        if (k < 0) k = 0;
        if (k > 8) k = 8;
        Gfx::setTextTile(sub, tx + i, ty, (uint16_t)(Gfx::TILE_BAR3_BASE + k), (uint8_t)col);
    }
}

int roomMapColorIdx(const RoomData& r) {
    switch (r.type) {
        case RoomType::boss: return 5;
        case RoomType::merchant: return 7;
        case RoomType::healing: return 8;
        case RoomType::treasure:
        case RoomType::secret: return 6;
        case RoomType::anvil: return 12;
        default: return -1;
    }
}

// Floor 7's hallway (grid cell 0,1) is a 37-tile corridor that the chambers hang off, so the map draws it five cells wide
int mapCellSpan(const RoomData& r) { return (r.hallwayDoorCount > 0 && r.widthTiles == 37) ? 5 : 1; }

bool adjacentToVisited(const FloorData& f, int x, int y) {
    const RoomData& cur = f.rooms[y][x];
    for (int i = 0; i < cur.hallwayDoorCount; i++) {
        const HallwayDoor& d = cur.hallwayDoors[i];
        if (d.targetGx < GRID_SIZE && d.targetGy < GRID_SIZE && f.rooms[d.targetGy][d.targetGx].visited) return true;
    }
    if (cur.connN && y > 0 && f.rooms[y - 1][x].visited) return true;
    if (cur.connS && y + 1 < GRID_SIZE && f.rooms[y + 1][x].visited) return true;
    if (cur.connW && x > 0 && f.rooms[y][x - 1].visited) return true;
    if (cur.connE && x + 1 < GRID_SIZE && f.rooms[y][x + 1].visited) return true;
    return false;
}

bool roomShownOnMap(const FloorData& f, int x, int y) {
    const RoomData& r = f.rooms[y][x];
    if (!r.exists) return false;
    if ((r.type == RoomType::secret || r.type == RoomType::anvil) && !r.secretRevealed && !r.visited) return false;
    if (!r.visited && !adjacentToVisited(f, x, y)) return false;
    return true;
}

const char* modifierName(const FloorData& f) { return Data::LEVEL_MODIFIERS[(int)f.modifier].name; }

void drawPause(const View& v) {
    Gfx::g_renderer.fillSubRect(0, 0, 32, 24, Gfx::RT_UI_PANEL);
    int n = pauseButtonCount(v.isTutorial);
    int panelH = 6 + n * 4;
    int top = (24 - panelH) / 2;
    Gfx::g_renderer.fillSubRect(5, top, 22, panelH, Gfx::RT_UI_SLOT);
    Gfx::drawTextCentered(true, top + 1, "PAUSED", Gfx::COL_PINK);
    for (int i = 0; i < n; i++) {
        bool sel = (i == v.pauseCursor);
        int by = top + 3 + i * 4;
        Gfx::g_renderer.fillSubRect(7, by, 18, 3, sel ? Gfx::RT_UI_SLOT_SEL : Gfx::RT_UI_SLOT);
        const char* label = "";
        switch (pauseButtonKind(v.isTutorial, i)) {
            case PAUSE_BTN_RESUME: label = "RESUME"; break;
            case PAUSE_BTN_AUDIO: label = g_save.settings().muted ? "AUDIO: OFF" : "AUDIO: ON"; break;
            case PAUSE_BTN_SKIP: label = "SKIP TUTORIAL"; break;
            default: label = "QUIT TO MENU"; break;
        }
        Gfx::drawTextCentered(true, by + 1, label, sel ? Gfx::COL_YELLOW : Gfx::COL_WHITE);
    }
}

constexpr int SHOP_CARD_TOP = 2;
constexpr int SHOP_CARD_H = 6;

void drawShop(const View& v) {
    Gfx::g_renderer.fillSubRect(0, 0, 32, 24, Gfx::RT_UI_PANEL);
    Gfx::drawTextCentered(true, 0, Gfx::MERCHANT_SHOP_TITLES[v.room->merchantId % Gfx::MERCHANT_COUNT], Gfx::COL_YELLOW);
    char hdr[40];
    std::snprintf(hdr, sizeof(hdr), "Shards: %d (A Buy, B Close)", v.player->shards);
    Gfx::drawTextCentered(true, 1, hdr, Gfx::COL_SKY);
    for (int i = 0; i < 3; i++) {
        const ShopStockItem& st = v.room->shopStock[i];
        int top = SHOP_CARD_TOP + i * SHOP_CARD_H;
        bool sel = (i == v.shopCursor);
        Gfx::g_renderer.fillSubRect(1, top, 30, SHOP_CARD_H, sel ? Gfx::RT_UI_SLOT_SEL : Gfx::RT_UI_SLOT);
        if (!st.itemId) continue;
        InventoryItem it = createItemInstance(st.itemId);
        Gfx::drawText(true, 5, top + 1, it.name ? it.name : st.itemId, rarityColor(it.rarity));
        drawWrapped(true, 5, top + 2, 25, 2, it.description ? it.description : "", Gfx::COL_PURPLE);
        char price[24];
        Gfx::TextColor pc;
        if (st.sold) { std::snprintf(price, sizeof(price), "SOLD"); pc = Gfx::COL_GRAY; }
        else {
            std::snprintf(price, sizeof(price), "%d SHARDS", st.price);
            pc = v.player->shards >= st.price ? Gfx::COL_MINT : Gfx::COL_ROSE;
        }
        Gfx::drawText(true, 5, top + 4, price, pc);
    }
    Gfx::drawTextCentered(true, 21, "[CLOSE]", v.shopCursor == 3 ? Gfx::COL_YELLOW : Gfx::COL_PINK);
}

void drawFullMap(const View& v) {
    const FloorData& f = *v.floor;
    Gfx::g_renderer.fillSubRect(0, 0, 32, 24, Gfx::RT_UI_SLOT);
    if (v.room->isTutorial) {
        Gfx::drawTextCentered(true, 0, "TUTORIAL GROUNDS", Gfx::COL_PINK);
        Gfx::drawTextCentered(true, 1, "Learn the ropes of Glimmerdeep!", Gfx::COL_MINT);
    } else {
        const auto& biome = Data::BIOMES[f.levelIndex % (int)Data::BIOMES.size()];
        char title[48];
        std::snprintf(title, sizeof(title), "FLOOR %d: ", biome.level);
        char up[32];
        int k = 0;
        for (const char* c = biome.name; *c && k < 30; c++) up[k++] = (*c >= 'a' && *c <= 'z') ? (char)(*c - 32) : *c;
        up[k] = '\0';
        std::strncat(title, up, sizeof(title) - std::strlen(title) - 1);
        Gfx::drawTextCentered(true, 0, title, Gfx::COL_PINK);
        char mod[96];
        std::snprintf(mod, sizeof(mod), "%s - %s", modifierName(f), Data::LEVEL_MODIFIERS[(int)f.modifier].description);
        drawWrapped(true, 0, 1, 32, 2, mod, Gfx::COL_MINT, true);
    }
    const int ox = 7, oy = 3;
    for (int y = 0; y < GRID_SIZE; y++) {
        for (int x = 0; x < GRID_SIZE; x++) {
            if (!roomShownOnMap(f, x, y)) continue;
            const RoomData& r = f.rooms[y][x];
            int tx = ox + x * 3, ty = oy + y * 3;
            const int span = mapCellSpan(r);
            if (r.connE && span == 1) {
                Gfx::setTextTile(true, tx + 2, ty, Gfx::TILE_CORR_BASE);
                Gfx::setTextTile(true, tx + 2, ty + 1, Gfx::TILE_CORR_BASE + 1);
            }
            if (r.connS) {
                Gfx::setTextTile(true, tx, ty + 2, Gfx::TILE_CORR_BASE + 2);
                Gfx::setTextTile(true, tx + 1, ty + 2, Gfx::TILE_CORR_BASE + 3);
            }
            int slot = r.visited ? 0 : 1;
            int ci = roomMapColorIdx(r);
            if (ci == 5) slot = 2;
            else if (ci == 7) slot = 3;
            else if (ci == 8) slot = 4;
            else if (ci == 6) slot = 5;
            else if (ci == 12) slot = 7;
            if (r.gx == v.room->gx && r.gy == v.room->gy) slot = 6;
            uint16_t base = (uint16_t)(Gfx::TILE_FRAME_BASE + slot * 4);
            Gfx::setTextTile(true, tx, ty, base);
            Gfx::setTextTile(true, tx + 1, ty, base + 1);
            Gfx::setTextTile(true, tx, ty + 1, base + 2);
            Gfx::setTextTile(true, tx + 1, ty + 1, base + 3);
            for (int k = 1; k < span; k++) {
                const int cx = tx + k * 3;
                Gfx::setTextTile(true, cx - 1, ty, Gfx::TILE_CORR_BASE);
                Gfx::setTextTile(true, cx - 1, ty + 1, Gfx::TILE_CORR_BASE + 1);
                Gfx::setTextTile(true, cx, ty, base);
                Gfx::setTextTile(true, cx + 1, ty, base + 1);
                Gfx::setTextTile(true, cx, ty + 1, base + 2);
                Gfx::setTextTile(true, cx + 1, ty + 1, base + 3);
                if (y + 1 < GRID_SIZE && x + k < GRID_SIZE && roomShownOnMap(f, x + k, y + 1)) {
                    Gfx::setTextTile(true, cx, ty + 2, Gfx::TILE_CORR_BASE + 2);
                    Gfx::setTextTile(true, cx + 1, ty + 2, Gfx::TILE_CORR_BASE + 3);
                }
            }
            if (span > 1 && x + span < GRID_SIZE && roomShownOnMap(f, x + span, y)) {
                Gfx::setTextTile(true, tx + (span - 1) * 3 + 2, ty, Gfx::TILE_CORR_BASE);
                Gfx::setTextTile(true, tx + (span - 1) * 3 + 2, ty + 1, Gfx::TILE_CORR_BASE + 1);
            }
        }
    }
    Gfx::drawTextCentered(true, 21, "You: Gold  Boss: Pink", Gfx::COL_PURPLE);
    Gfx::drawTextCentered(true, 22, "Shop: Cyan  Heal: Mint", Gfx::COL_PURPLE);
}

void drawInventory(const View& v) {
    const PlayerState& p = *v.player;
    for (int i = 0; i < MAX_INV_SLOTS; i++) {
        int sx = 1 + i * 6;
        bool sel = (i == p.activeSlot);
        Gfx::g_renderer.fillSubRect(sx, 1, 5, 5, sel ? Gfx::RT_UI_SLOT_SEL : Gfx::RT_UI_SLOT);
        const InventoryItem& it = p.inventory[i];
        if (!it.empty() && it.maxUses > 0) {
            int pct256 = (it.uses * 256) / it.maxUses;
            if (pct256 < 0) pct256 = 0;
            if (pct256 > 256) pct256 = 256;
            int px = (24 * pct256 + 255) / 256;
            bool healthy = it.uses * 100 > it.maxUses * 35;
            drawBar3(true, sx + 1, 4, 3, px, healthy ? Gfx::COL_MINT : Gfx::COL_ROSE);
        }
    }
    if (v.cheatSkip) {
        Gfx::g_renderer.fillSubRect(24, 1, 7, 3, Gfx::RT_UI_SLOT);
        Gfx::drawText(true, 25, 2, "SKIP", Gfx::COL_YELLOW);
    }

    const InventoryItem& cur = p.inventory[p.activeSlot];
    if (!cur.empty()) {
        char label[64];
        std::snprintf(label, sizeof(label), "%s (%d/%d)", cur.name ? cur.name : "", cur.uses, cur.maxUses);
        int n = drawWrapped(true, 1, 6, 30, 2, label, rarityColor(cur.rarity));
        drawWrapped(true, 1, 6 + n, 30, 3, cur.description ? cur.description : "", Gfx::COL_PURPLE);
    } else {
        Gfx::drawText(true, 1, 6, "Empty Hand", Gfx::COL_WHITE);
    }

    // Minimap
    const FloorData& f = *v.floor;
    Gfx::g_renderer.fillSubRect(0, 12, 8, 8, Gfx::RT_UI_SLOT);
    for (int y = 0; y < GRID_SIZE; y++) {
        for (int x = 0; x < GRID_SIZE; x++) {
            if (!roomShownOnMap(f, x, y)) continue;
            const RoomData& r = f.rooms[y][x];
            int ci = r.visited ? 3 : 4;
            int typeCi = roomMapColorIdx(r);
            if (typeCi > 0) ci = typeCi;
            if (r.gx == v.room->gx && r.gy == v.room->gy) ci = 9;
            for (int k = 0; k < mapCellSpan(r); k++) Gfx::setTextTile(true, 1 + x + k, 13 + y, (uint16_t)(Gfx::TILE_CELL_BASE + ci - 2));
        }
    }
    char coord[8];
    std::snprintf(coord, sizeof(coord), "%c%d", (char)('A' + v.room->gx), v.room->gy + 1);
    Gfx::drawText(true, 3, 20, coord, Gfx::COL_YELLOW);

    if (g_save.settings().showControlHints) {
        Gfx::drawText(true, 10, 13, "SELECT: DROP", Gfx::COL_GRAY);
        Gfx::drawText(true, 10, 15, "Y: DASH", Gfx::COL_GRAY);
        Gfx::drawText(true, 10, 17, "X: NEXT SLOT", Gfx::COL_GRAY);
        Gfx::drawText(true, 10, 19, "TAP MAP: MAP", Gfx::COL_GRAY);
    }
}

} // namespace

int pauseButtonCount(bool tutorial) { return tutorial ? 4 : 3; }

int pauseButtonKind(bool tutorial, int index) {
    if (index == 0) return PAUSE_BTN_RESUME;
    if (index == 1) return PAUSE_BTN_AUDIO;
    if (tutorial && index == 2) return PAUSE_BTN_SKIP;
    return PAUSE_BTN_QUIT;
}

Gfx::TextColor rarityColor(Data::Rarity r) {
    switch (r) {
        case Data::Rarity::uncommon: return Gfx::COL_LGREEN;
        case Data::Rarity::rare: return Gfx::COL_BLUE;
        case Data::Rarity::super_rare: return Gfx::COL_VIOLET;
        case Data::Rarity::secret: return Gfx::COL_ORANGE;
        default: return Gfx::COL_WHITE;
    }
}

void drawSubScreen(const View& v) {
    Gfx::clearText(true);
    Gfx::g_renderer.clearSubUi();
    if (v.paused) { drawPause(v); return; }
    if (v.shopOpen) { drawShop(v); return; }
    if (v.mapExpanded) { drawFullMap(v); return; }
    drawInventory(v);
}

void drawSubIcons(const View& v) {
    if (v.paused || v.mapExpanded) return;
    if (v.shopOpen) {
        for (int i = 0; i < 3; i++) {
            const ShopStockItem& st = v.room->shopStock[i];
            if (!st.itemId) continue;
            InventoryItem it = createItemInstance(st.itemId);
            if (it.iconKey) Gfx::g_renderer.drawSubItemIcon(24, (SHOP_CARD_TOP + i * SHOP_CARD_H) * 8 + 16, Assets::findItemIcon(it.iconKey));
        }
        return;
    }
    for (int i = 0; i < MAX_INV_SLOTS; i++) {
        const InventoryItem& it = v.player->inventory[i];
        if (!it.empty() && it.iconKey) {
            Gfx::g_renderer.drawSubItemIcon((1 + i * 6) * 8 + 12, 8 + 8, Assets::findItemIcon(it.iconKey));
        }
    }
}

void drawTopSprites(const View& v) {
    const PlayerState& p = *v.player;
    int numHearts = (p.maxHp + 1) / 2;
    if (numHearts > 10) numHearts = 10;
    int cols = numHearts <= 8 ? 4 : 5;
    int spacing = 40 / cols;
    for (int i = 0; i < numHearts; i++) {
        int row = i / cols, col = i % cols;
        int rowCount = numHearts - row * cols;
        if (rowCount > cols) rowCount = cols;
        int cx = 236 - ((rowCount - 1) * spacing) / 2 + col * spacing;
        int cy = 12 + row * 10;
        // Quarter hearts: hp is in half-hearts, hpQuarter removes a quarter from the last one
        int quarters = p.hp * 2 - p.hpQuarter - i * 4;
        static constexpr int kIconForQuarters[5] = { 2, 6, 1, 7, 0 }; // empty, 1/4, 1/2, 3/4, full
        int idx = kIconForQuarters[quarters < 0 ? 0 : (quarters > 4 ? 4 : quarters)];
        Gfx::g_renderer.drawTopHudIcon(cx - 8, cy - 8, idx);
    }
    int shieldCount = p.shield < 6 ? p.shield : 6;
    for (int i = 0; i < shieldCount; i++) Gfx::g_renderer.drawTopHudIcon(222 + i * 6 - 8, 34 - 8, 3);
    int maxPips = p.maxStamina / 100;
    if (maxPips > 4) maxPips = 4;
    int pips = p.stamina / 100;
    for (int i = 0; i < maxPips; i++) Gfx::g_renderer.drawTopHudIcon(222 + i * 9 - 8, 44 - 8, i < pips ? 4 : 5);
    Gfx::g_renderer.drawTopItem(222, 54, Assets::findItemIcon("item_shard"), 0, true, 192);
}

void drawTopText(const View& v) {
    const PlayerState& p = *v.player;
    char buf[16];
    {
        char* o = buf;
        int shards = p.shards;
        if (shards < 0) { *o++ = '-'; shards = -shards; }
        o = putUInt(o, (uint32_t)shards, 1);
        *o = '\0';
    }
    Gfx::drawText(false, 29, 6, buf, Gfx::COL_SKY);

    // Status badges: first four active effects in the order they were applied
    int shown = 0;
    for (int i = 0; i < p.statusOrderCount && shown < 4; i++) {
        int id = p.statusOrder[i];
        if (p.statuses[id].remainingMs <= 0) continue;
        Gfx::setTextSharedColor(false, 11 + shown, Data::STATUS_EFFECTS[id].color15);
        Gfx::setTextTile(false, 27 + shown, 8, (uint16_t)(Gfx::TILE_BADGE_BASE + shown));
        shown++;
    }

    if (g_save.settings().speedrunCounter && !v.paused && !v.shopOpen && !v.mapExpanded) {
        uint32_t total = v.runElapsedMs;
        char* o = putUInt(buf, total / 60000, 2);
        *o++ = ':';
        o = putUInt(o, (total % 60000) / 1000, 2);
        *o++ = '.';
        o = putUInt(o, total % 1000, 3);
        *o = '\0';
        Gfx::drawText(true, 23, 22, buf, Gfx::COL_YELLOW);
    }

    int toastRow = 1;
    if (v.bossActive && v.bossName && v.bossHp > 0) {
        toastRow = 3;
        Gfx::setTextSharedColor(false, 15, v.bossAccent15);
        char name[40];
        int k = 0;
        for (const char* c = v.bossName; *c && k < 22; c++) name[k++] = (*c >= 'a' && *c <= 'z') ? (char)(*c - 32) : *c;
        name[k] = '\0';
        char row[24];
        std::memset(row, ' ', 22);
        row[22] = '\0';
        std::memcpy(row + (22 - k) / 2, name, (size_t)k);
        Gfx::drawTextBoxed(false, 5, 0, row, Gfx::COL_PINK);
        int fillPx = (166 * v.bossHp) / (v.bossMaxHp > 0 ? v.bossMaxHp : 1);
        if (fillPx > 166) fillPx = 166;
        for (int i = 0; i < 21; i++) {
            int kk = fillPx - i * 8;
            if (kk < 0) kk = 0;
            if (kk > 8) kk = 8;
            Gfx::setTextTile(false, 5 + i, 1, (uint16_t)(Gfx::TILE_BOSSBAR_BASE + kk));
        }
        Gfx::setTextTile(false, 26, 1, (uint16_t)Gfx::TILE_SOLID_BASE);
    }
    if (v.toast && v.toast[0]) drawWrapped(false, 0, toastRow, 26, 3, v.toast, v.toastColor, true);

    if (v.prompt && v.prompt[0] && g_save.settings().showControlHints) {
        const char* label = v.prompt;
        if (label[0] == 'A' && label[1] == ':' && label[2] == ' ') label += 3;
        // " (A) <label> " clipped to the 32 text columns (no snprintf: this runs every frame while a prompt is shown)
        char pr[34];
        int len = 0;
        auto put = [&](char c) { if (len < 32) pr[len++] = c; };
        for (const char* s = " (A) "; *s; s++) put(*s);
        for (const char* s = label; *s; s++) put(*s);
        put(' ');
        pr[len] = '\0';
        Gfx::drawTextBoxed(false, (32 - len) / 2, 23, pr, Gfx::COL_WHITE);
    }
}

bool slotTouchRect(int slot, int& x, int& y, int& w, int& h) {
    if (slot < 0 || slot >= MAX_INV_SLOTS) return false;
    x = (1 + slot * 6) * 8; y = 8; w = 40; h = 40;
    return true;
}
void dropTouchRect(int& x, int& y, int& w, int& h) { x = 10 * 8; y = 13 * 8; w = 12 * 8; h = 8; }
void skipTouchRect(int& x, int& y, int& w, int& h) { x = 24 * 8; y = 8; w = 7 * 8; h = 24; }
void mapTouchRect(int& x, int& y, int& w, int& h) { x = 0; y = 12 * 8; w = 8 * 8; h = 8 * 8; }
void shopCardTouchRect(int card, int& x, int& y, int& w, int& h) {
    x = 8; y = (SHOP_CARD_TOP + card * SHOP_CARD_H) * 8; w = 240; h = SHOP_CARD_H * 8;
}
void shopCloseTouchRect(int& x, int& y, int& w, int& h) { x = 80; y = 21 * 8 - 4; w = 96; h = 16; }
bool pauseButtonTouchRect(bool tutorial, int index, int& x, int& y, int& w, int& h) {
    // Matches drawPause() layout; the tutorial menu has one extra button
    int n = pauseButtonCount(tutorial);
    if (index < 0 || index >= n) return false;
    int panelH = 6 + n * 4;
    int top = (24 - panelH) / 2;
    x = 7 * 8; y = (top + 3 + index * 4) * 8; w = 18 * 8; h = 24;
    return true;
}

} // namespace GameHud
