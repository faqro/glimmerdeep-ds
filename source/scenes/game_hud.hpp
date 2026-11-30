#pragma once
#include <cstdint>
#include "../game/types.hpp"
#include "../gfx/font.hpp"

// In-game HUD (port of UIScene.ts): compact HUD on the top screen, inventory / minimap / map / shop / pause on the bottom screen.
namespace GameHud {

inline constexpr int PAUSE_BTN_RESUME = 0;
inline constexpr int PAUSE_BTN_AUDIO = 1;
inline constexpr int PAUSE_BTN_SKIP = 2;
inline constexpr int PAUSE_BTN_QUIT = 3;

struct View {
    const Game::FloorData* floor = nullptr;
    const Game::PlayerState* player = nullptr;
    const Game::RoomData* room = nullptr;
    bool paused = false;
    bool shopOpen = false;
    bool mapExpanded = false;
    bool isTutorial = false;
    bool cheatSkip = false;
    int pauseCursor = 0;
    int shopCursor = 0; // 0..2 cards, 3 = CLOSE

    bool bossActive = false;
    const char* bossName = nullptr;
    int bossHp = 0;
    int bossMaxHp = 1;
    uint16_t bossAccent15 = 0;

    const char* toast = nullptr;
    Gfx::TextColor toastColor = Gfx::COL_MINT;
    const char* prompt = nullptr;
    uint32_t runElapsedMs = 0;
    uint32_t frame = 0;
};

// Number of pause menu buttons and the kind (PAUSE_BTN_*) of button i.
int pauseButtonCount(bool tutorial);
int pauseButtonKind(bool tutorial, int index);

Gfx::TextColor rarityColor(Data::Rarity r);

// Bottom screen (static tiles + text); call whenever inventory / map / overlay state changes.
void drawSubScreen(const View& v);
// Bottom screen item icons (OAM); call every frame after Renderer::beginFrame().
void drawSubIcons(const View& v);
// Top screen HUD sprites (hearts, shields, stamina, shard icon); call right after Renderer::beginFrame().
void drawTopSprites(const View& v);
// Top screen HUD text/tiles; call every frame after clearText(false).
void drawTopText(const View& v);

// Touch hit regions on the bottom screen (pixels).
bool slotTouchRect(int slot, int& x, int& y, int& w, int& h);
void dropTouchRect(int& x, int& y, int& w, int& h);
void skipTouchRect(int& x, int& y, int& w, int& h);
void mapTouchRect(int& x, int& y, int& w, int& h);
void shopCardTouchRect(int card, int& x, int& y, int& w, int& h);
void shopCloseTouchRect(int& x, int& y, int& w, int& h);
bool pauseButtonTouchRect(bool tutorial, int index, int& x, int& y, int& w, int& h);

} // namespace GameHud
