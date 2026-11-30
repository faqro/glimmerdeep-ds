#include "scenes.hpp"
#include "scene_ui.hpp"
#include "../core/input.hpp"
#include "../core/audio.hpp"
#include "../gfx/font.hpp"
#include "../gfx/renderer.hpp"
#include <nds.h>

namespace {

// Credit lines follow the Phaser CreditsScene.ts, except the engine line (the DS version is built with BlocksDS) and the multiplayer credit (dropped with the multiplayer modes)
struct CreditSlide {
    const char* line1;
    const char* line2;
    const char* line3;
    int holdMs;
    bool isTitle;
};

constexpr CreditSlide kSlides[] = {
    { "Written by Faraaz Jan", nullptr, nullptr, 2800, false },
    { "Developed by Faraaz Jan", nullptr, nullptr, 2800, false },
    { "Created using BlocksDS", nullptr, nullptr, 2800, false },
    { "Music licensed from MOJI,", "NearTheAtmosphere,", "and David Renda", 3000, false },
    { "Audio licensed from Vsessa,", "SolarPhasing, jeckkech,", "and Electrobuz", 3000, false },
    { nullptr, nullptr, nullptr, 5600, true }, // GLIMMERDEEP title card
};
constexpr int kSlideCount = (int)(sizeof(kSlides) / sizeof(kSlides[0]));

constexpr int FADE_MS = 800;
constexpr int GAP_MS = 350;
constexpr int END_DELAY_MS = 500;

enum class Phase : uint8_t { fadeIn, hold, fadeOut, gap, endWait };
int s_idx = 0;
Phase s_phase = Phase::fadeIn;
int s_timerMs = 0;

void setTopFade(int level0to16) {
    if (level0to16 <= 0) { REG_MASTER_BRIGHT = 0; return; }
    if (level0to16 > 16) level0to16 = 16;
    REG_MASTER_BRIGHT = (2 << 14) | level0to16;
}

// Tween ease 'Sine.easeInOut' over FADE_MS, returned as 0..16 brightness-to-black amount for fade-in
int easedAlpha16(int elapsedMs) {
    if (elapsedMs > FADE_MS) elapsedMs = FADE_MS;
    int angle = (elapsedMs * 16384) / FADE_MS; // half circle
    int a4096 = (4096 - cosLerp((s16)angle)) / 2;
    return (a4096 * 16) / 4096;
}

void showSlide(int idx) {
    s_idx = idx;
    s_phase = Phase::fadeIn;
    s_timerMs = 0;
    Gfx::clearText(false);
    const auto& sl = kSlides[idx];
    if (sl.isTitle) {
        SceneUi::setSplash(true);
    } else {
        SceneUi::setSplash(false);
        BG_PALETTE[0] = 0;
        if (sl.line2 && sl.line3) {
            Gfx::drawTextCentered(false, 10, sl.line1, Gfx::COL_WHITE);
            Gfx::drawTextCentered(false, 12, sl.line2, Gfx::COL_WHITE);
            Gfx::drawTextCentered(false, 14, sl.line3, Gfx::COL_WHITE);
        } else if (sl.line1) {
            Gfx::drawTextCentered(false, 12, sl.line1, Gfx::COL_WHITE);
        }
    }
    setTopFade(16);
}

void leaveCredits() {
    setTopFade(0);
    g_scenes.start(SceneId::menu);
}

} // namespace

void creditsSceneEnter() {
    g_audio.stopAllGameplayLoops();
    g_audio.stopBossLaughLoop();
    g_audio.setMusicTrack(MusicTrack::credits);
    SceneUi::setSplash(false);
    Gfx::clearText(false);
    Gfx::clearText(true);
    Gfx::g_renderer.clearRoomMap();
    Gfx::g_renderer.clearSubUi();
    Gfx::drawTextCentered(true, 11, "PRESS A OR B TO SKIP", Gfx::COL_GRAY);
    showSlide(0);
}

void creditsSceneUpdate() {
    if (g_input.interactDown() || g_input.attackDown() || g_input.pauseDown()) {
        leaveCredits();
        return;
    }

    s_timerMs += 17;
    const auto& sl = kSlides[s_idx];
    if (s_phase == Phase::fadeIn) {
        setTopFade(16 - easedAlpha16(s_timerMs));
        if (s_timerMs >= FADE_MS) { setTopFade(0); s_phase = Phase::hold; s_timerMs = 0; }
    } else if (s_phase == Phase::hold) {
        if (s_timerMs >= sl.holdMs) { s_phase = Phase::fadeOut; s_timerMs = 0; }
    } else if (s_phase == Phase::fadeOut) {
        setTopFade(easedAlpha16(s_timerMs));
        if (s_timerMs >= FADE_MS) {
            setTopFade(16);
            Gfx::clearText(false);
            SceneUi::setSplash(false);
            BG_PALETTE[0] = 0;
            s_phase = Phase::gap;
            s_timerMs = 0;
        }
    } else if (s_phase == Phase::gap) {
        if (s_timerMs >= GAP_MS) {
            if (s_idx + 1 >= kSlideCount) { s_phase = Phase::endWait; s_timerMs = 0; }
            else showSlide(s_idx + 1);
        }
    } else if (s_timerMs >= END_DELAY_MS) {
        leaveCredits();
    }
}

void creditsSceneRender() {
    Gfx::g_renderer.beginFrame();
    Gfx::g_renderer.endFrame();
}
