#pragma once
#include <cstdint>

enum class MusicTrack : uint8_t {
    menu = 0,
    normal,
    boss,
    darkcave,
    nyar_boss,
    credits,
    none
};

enum class SfxId : uint8_t {
    swing = 0,
    stab,
    heavy_slam,
    floor_slam,
    whip,
    bow_draw,
    arrow_hit,
    magic_shoot,
    explosion,
    bubble_pop,
    slime_jump,
    spore_poof,
    stomp,
    meteor_crash,
    lightning,
    necromancy,
    puzzle_success,
    merchant_buy,
    grapple_hit,
    grapple_reel,
    boss_awaken,
    boss_spawn,
    boss_dead,
    boss_laugh,
    laser_powerup,
    pickup,
    hit,
    wind_gust,
    flamethrower,
    laser_loop,
    rain_loop,
    acid_rain_loop,
    cicada_loop,
    // SoundSystem.ts WebAudio-synth tones (pre-rendered): swing/hit/pickup above map to playSwing/playHit/playPickup
    shoot,        // playShoot
    enemy_shoot,  // playEnemyShoot (45 ms debounce)
    player_hurt,  // playPlayerHurt
    dodge,        // playDodge
    break_item,   // playBreak
    unlock,       // playUnlock
    heal,         // playHeal
    slash,        // playWeaponSlash (weaponslash.ogg); `swing` is the synth playSwing tone
    enemy_spawn,  // playEnemySpawn (first-visit room spawn-in swell)
    COUNT
};

class AudioSystem {
public:
    void init(bool nitroReady);
    void update();
    void setMusicTrack(MusicTrack track);
    void playSfx(SfxId sfx);
    void updateAmbient(bool rainActive, bool cicadaActive, bool acidRain = false);
    void setRainActive(bool active, bool acid = false);
    void setCicadaActive(bool active);
    void setFlamethrowerActive(bool active);
    void setLaserActive(bool active);
    void setGrappleReelActive(bool active);
    void startBossLaughLoop();
    void stopBossLaughLoop();
    void stopAllGameplayLoops();
    void applySettings();
    // Online mode unloads all SFX samples and closes the BGM stream to free main RAM and ARM9/SD CPU for Wiistero.
    // Returning to singleplayer reloads the sound effects and resumes normal audio behavior.
    void setOnlineMode(bool on);
    bool isOnlineMode() const { return onlineMode_; }
    // Troubleshooting text for Settings > AUDIO (NitroFS result, argv[0], maxmod/effect/heap state)
    void setDiagnostics(const char* nitro, const char* argv0);
    const char* diagLine(int i) const { return diag_[i]; }

private:
    char diag_[4][40] = {};
    MusicTrack currentTrack_ = MusicTrack::none;
    bool nitroReady_ = false;
    bool streamOpen_ = false;
    bool onlineMode_ = false;
    bool sfxLoaded_ = false;
    uint32_t lastSfxFrame_[static_cast<int>(SfxId::COUNT)] = {};
    uint32_t frameCounter_ = 0;
};

extern AudioSystem g_audio;
