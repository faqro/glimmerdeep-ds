#include "audio.hpp"
#include "save.hpp"
#include <nds.h>
#include <maxmod9.h>
#include "soundbank.h"
#include <cstdio>
#include <cstring>
#include <malloc.h>

AudioSystem g_audio;

// Mix levels mirror SoundSystem.ts: music element volume = 0.175 * musicVolume,
// effect volume = per-sfx base volume * sfxVolume. Samples are converted without gain so 255 == 1.0.
static constexpr int BGM_BASE_PER_1000 = 175;
static constexpr int BGM_VOL_SHIFT = 12;

static FILE* s_bgmFile = nullptr;
static FILE* s_bgmFiles[static_cast<int>(MusicTrack::none) + 1] = {};
static constexpr uint32_t BGM_STREAM_SAMPLES = 2048; // 128 ms at 16 kHz: a slow frame (room load, SD write) must not starve the mixer
static volatile bool s_bgmPaused = false;
static int s_bgmVolume = 0; // 0..4096 (1.0)
static long s_trackPos[static_cast<int>(MusicTrack::none) + 1];
static bool s_trackPosInit = false;

struct SfxDef {
    mm_word id;
    uint16_t vol;        // base volume x1000 (Phaser audio.volume / tone peak gain)
    uint8_t debounceMs;
    bool sfxScaled;      // multiplied by the SFX volume setting
};

static SfxDef sfxDef(SfxId sfx) {
    switch (sfx) {
        case SfxId::swing:          return { SFX_TONE_SWING,       140, 0,   true };
        case SfxId::shoot:          return { SFX_TONE_SHOOT,       90,  0,   true };
        case SfxId::enemy_shoot:    return { SFX_TONE_ENEMYSHOOT,  76,  45,  true };
        case SfxId::hit:            return { SFX_TONE_HIT,         140, 0,   true };
        case SfxId::player_hurt:    return { SFX_TONE_PLAYERHURT,  200, 0,   true };
        case SfxId::dodge:          return { SFX_TONE_DODGE,       120, 0,   true };
        case SfxId::pickup:         return { SFX_TONE_PICKUP,      140, 0,   true };
        case SfxId::break_item:     return { SFX_TONE_BREAK,       160, 0,   true };
        case SfxId::unlock:         return { SFX_TONE_UNLOCK,      140, 0,   true };
        case SfxId::heal:           return { SFX_TONE_HEAL,        140, 0,   true };
        case SfxId::enemy_spawn:    return { SFX_TONE_ENEMYSPAWN,  180, 0,   true };
        case SfxId::explosion:      return { SFX_EXPLOSION,        380, 60,  true };
        case SfxId::stomp:          return { SFX_STOMP,            380, 80,  true };
        case SfxId::meteor_crash:   return { SFX_METEORCRASH,      400, 80,  true };
        case SfxId::grapple_hit:    return { SFX_GRAPPLEHIT,       360, 60,  true };
        case SfxId::arrow_hit:      return { SFX_ARROWHIT,         320, 40,  true };
        case SfxId::bow_draw:       return { SFX_BOWDRAW,          340, 60,  true };
        case SfxId::bubble_pop:     return { SFX_BUBBLEPOP,        340, 45,  true };
        case SfxId::heavy_slam:     return { SFX_HEAVYSLAM,        380, 70,  true };
        case SfxId::laser_powerup:  return { SFX_LASERPOWERUP,     300, 180, true };
        case SfxId::lightning:      return { SFX_LIGHTNINGELECTRIC, 360, 70, true };
        case SfxId::magic_shoot:    return { SFX_MAGICSHOOT,       300, 45,  true };
        case SfxId::merchant_buy:   return { SFX_MERCHANTPURCHASE, 380, 80,  true };
        case SfxId::necromancy:     return { SFX_NECROMANCYSUMMON, 360, 120, true };
        case SfxId::puzzle_success: return { SFX_PUZZLESUCCESS,    400, 200, true };
        case SfxId::slime_jump:     return { SFX_SLIMEJUMP,        280, 110, true };
        case SfxId::spore_poof:     return { SFX_SPOREPOOF,        300, 110, true };
        case SfxId::floor_slam:     return { SFX_WEAPONFLOORSLAM,  360, 70,  true };
        case SfxId::slash:          return { SFX_WEAPONSLASH,      320, 45,  true };
        case SfxId::stab:           return { SFX_WEAPONSTAB,       320, 45,  true };
        case SfxId::whip:           return { SFX_WEAPONWHIP,       340, 60,  true };
        case SfxId::wind_gust:      return { SFX_WINDGUST,         360, 0,   true };
        case SfxId::boss_awaken:    return { SFX_BOSSAWAKEN,       400, 0,   false };
        case SfxId::boss_spawn:     return { SFX_BOSSSPAWN,        420, 0,   false };
        case SfxId::boss_dead:      return { SFX_BOSSDEAD,         450, 0,   false };
        case SfxId::boss_laugh:     return { SFX_BOSSEVILLAUGH,    320, 0,   false };
        case SfxId::grapple_reel:   return { SFX_GRAPPLEREEL,      240, 0,   true };
        case SfxId::flamethrower:   return { SFX_FLAMETHROWERLOOP, 240, 0,   true };
        case SfxId::laser_loop:     return { SFX_LASERLOOP,        220, 0,   true };
        case SfxId::rain_loop:      return { SFX_RAINLOOP,         220, 0,   true };
        case SfxId::acid_rain_loop: return { SFX_ACIDRAINLOOP,     220, 0,   true };
        case SfxId::cicada_loop:    return { SFX_CICADALOOP,       110, 0,   true };
        default:                    return { SFX_TONE_SWING,       140, 0,   true };
    }
}

static uint8_t effVolume(const SfxDef& d) {
    int v = (d.vol * 255) / 1000;
    if (d.sfxScaled) v = (v * g_save.settings().sfxVolume) / 100;
    if (g_save.settings().muted) v = 0;
    return (uint8_t)(v > 255 ? 255 : v);
}

// Looping effect (HTMLAudioElement.loop equivalent): maxmod can't report playback state on ARM9,
// so the sample is restarted once its known length (in frames) has elapsed.
struct LoopFx {
    SfxId sfx;
    uint16_t durFrames;
    mm_sfxhand handle = 0;
    bool active = false;
    uint32_t nextFrame = 0;
};

static LoopFx s_flame{ SfxId::flamethrower, 399 };    // 6.68 s
static LoopFx s_laser{ SfxId::laser_loop, 135 };      // 2.27 s
static LoopFx s_grapple{ SfxId::grapple_reel, 119 };  // 2.00 s
static LoopFx s_cicada{ SfxId::cicada_loop, 476 };    // 7.97 s
static LoopFx s_rain{ SfxId::rain_loop, 3010 };       // 50.3 s
static int s_rainFadeMs = 0; // 0..800, rain fades in/out over 800 ms
static int s_rainSentVol = -1;
static bool s_rainAcid = false;
static LoopFx s_laugh{ SfxId::boss_laugh, 556 };      // 9.30 s
static uint32_t s_frame = 0;
static constexpr int RAIN_FADE_TOTAL_MS = 800;
static constexpr int LAUGH_GAP_FRAMES = 60; // 1000 ms between laughs

static void startLoop(LoopFx& l, int volOverride = -1) {
    SfxDef d = sfxDef(l.sfx);
    if (l.handle) mmEffectCancel(l.handle);
    mm_sound_effect eff{};
    eff.id = d.id;
    eff.rate = 1024;
    eff.volume = volOverride >= 0 ? (uint8_t)volOverride : effVolume(d);
    eff.panning = 128;
    l.handle = mmEffectEx(&eff);
    l.nextFrame = s_frame + l.durFrames + (l.sfx == SfxId::boss_laugh ? LAUGH_GAP_FRAMES : 0);
}

static void stopLoop(LoopFx& l) {
    if (l.handle) { mmEffectCancel(l.handle); l.handle = 0; }
    l.active = false;
}

static void tickSimpleLoop(LoopFx& l) {
    if (!l.active) return;
    if (!l.handle || s_frame >= l.nextFrame) startLoop(l);
}

static void setSimpleLoop(LoopFx& l, bool active, bool nitroReady) {
    if (!nitroReady || l.active == active) return;
    l.active = active;
    if (active) startLoop(l);
    else if (l.handle) { mmEffectCancel(l.handle); l.handle = 0; }
}

static int rainVolume() {
    int v = (220 * 255 / 1000) * g_save.settings().sfxVolume / 100;
    if (g_save.settings().muted) v = 0;
    return (v * s_rainFadeMs) / RAIN_FADE_TOTAL_MS;
}

static void applyBgmVolume() {
    const auto& s = g_save.settings();
    s_bgmVolume = s.muted ? 0 : (s.musicVolume * BGM_BASE_PER_1000 * (1 << BGM_VOL_SHIFT)) / (100 * 1000);
}

static mm_word bgmStreamCallback(mm_word length, mm_addr dest, mm_stream_formats format) {
    int16_t* out = (int16_t*)dest;
    if (s_bgmPaused || !s_bgmFile) {
        std::memset(out, 0, length * 2);
        return length;
    }
    size_t want = (size_t)length;
    size_t got = std::fread(out, 2, want, s_bgmFile);
    if (got < want) {
        // Loop back past 44-byte WAV header
        std::fseek(s_bgmFile, 44, SEEK_SET);
        size_t rem = want - got;
        size_t got2 = std::fread(out + got, 2, rem, s_bgmFile);
        if (got2 < rem) {
            std::memset(out + got + got2, 0, (rem - got2) * 2);
        }
    }
    const int vol = s_bgmVolume;
    for (size_t i = 0; i < want; i++) {
        out[i] = (int16_t)((out[i] * vol) >> BGM_VOL_SHIFT);
    }
    return length;
}

static const char* trackToPath(MusicTrack t) {
    switch (t) {
        case MusicTrack::menu:      return "nitro:/bgm/menutheme.wav";
        case MusicTrack::normal:    return "nitro:/bgm/lakeshrine.wav";
        case MusicTrack::boss:      return "nitro:/bgm/suspicious.wav";
        case MusicTrack::darkcave:  return "nitro:/bgm/darkcave.wav";
        case MusicTrack::nyar_boss: return "nitro:/bgm/bossmusic.wav";
        case MusicTrack::credits:   return "nitro:/bgm/credittheme.wav";
        default: return nullptr;
    }
}

void AudioSystem::init(bool nitroReady) {
    nitroReady_ = nitroReady;
    if (!s_trackPosInit) {
        for (auto& p : s_trackPos) p = 44;
        s_trackPosInit = true;
    }
    if (nitroReady_) {
        const bool bankOk = mmInitDefault((char*)"nitro:/soundbank.bin");
        int failed = 0;
        for (mm_word i = 0; i < MSL_NSAMPS; i++) {
            if (i == SFX_ACIDRAINLOOP) continue; // RAM is tight: only one 1.1 MB rain loop is resident at a time (swapped in updateAmbient)
            if (mmLoadEffect(i) != 0) failed++;
        }
        sfxLoaded_ = true;
        const struct mallinfo mi = mallinfo();
        const int freeKb = (int)((mi.fordblks + (getHeapLimit() - getHeapEnd())) / 1024);
        std::snprintf(diag_[2], sizeof(diag_[2]), "BANK %s FX FAIL %d/%d", bankOk ? "OK" : "FAIL", failed, (int)MSL_NSAMPS);
        std::snprintf(diag_[3], sizeof(diag_[3]), "FREE RAM %d KB", freeKb);
    }
    applySettings();
}

void AudioSystem::setOnlineMode(bool on) {
    if (onlineMode_ == on) return;
    onlineMode_ = on;
    if (!nitroReady_) return;
    if (on) {
        stopAllGameplayLoops();
        stopBossLaughLoop();
        s_bgmPaused = true;
        s_bgmFile = nullptr;
        if (streamOpen_) {
            mmStreamClose();
            streamOpen_ = false;
        }
        for (auto& f : s_bgmFiles) {
            if (f) { std::fclose(f); f = nullptr; }
        }
        currentTrack_ = MusicTrack::none;
        if (sfxLoaded_) {
            for (mm_word i = 0; i < MSL_NSAMPS; i++) {
                mmUnloadEffect(i);
            }
            sfxLoaded_ = false;
        }
        s_rain.sfx = SfxId::rain_loop;
        s_rainFadeMs = 0;
        s_rainSentVol = -1;
    } else if (!sfxLoaded_) {
        for (mm_word i = 0; i < MSL_NSAMPS; i++) {
            if (i == SFX_ACIDRAINLOOP) continue;
            mmLoadEffect(i);
        }
        sfxLoaded_ = true;
    }
}

void AudioSystem::setDiagnostics(const char* nitro, const char* argv0) {
    std::snprintf(diag_[0], sizeof(diag_[0]), "%s", nitro);
    const size_t n = std::strlen(argv0);
    std::snprintf(diag_[1], sizeof(diag_[1]), "%s", n > 30 ? argv0 + (n - 30) : argv0);
}

void AudioSystem::applySettings() {
    applyBgmVolume();
    if (!nitroReady_ || onlineMode_) return;
    // Live volume updates for running loops (settingsSystem.onChange in SoundSystem.ts)
    LoopFx* loops[] = { &s_flame, &s_laser, &s_grapple, &s_cicada, &s_laugh };
    for (LoopFx* l : loops) {
        if (l->handle) mmEffectVolume(l->handle, effVolume(sfxDef(l->sfx)));
    }
    if (s_rain.handle) { s_rainSentVol = rainVolume(); mmEffectVolume(s_rain.handle, s_rainSentVol); }
}

void AudioSystem::setMusicTrack(MusicTrack track) {
    if (onlineMode_ || track == currentTrack_) return;

    if (currentTrack_ != MusicTrack::none && s_bgmFile) {
        s_trackPos[static_cast<int>(currentTrack_)] = std::ftell(s_bgmFile);
    }
    const MusicTrack prev = currentTrack_;
    currentTrack_ = track;

    // The laugh loop only accompanies the final boss theme
    if (prev == MusicTrack::nyar_boss) stopBossLaughLoop();

    s_bgmPaused = true;
    s_bgmFile = nullptr; // handles stay open per track: re-opening a NitroFS file on every music change stalled the frame
    if (!nitroReady_ || track == MusicTrack::none) return;

    FILE*& file = s_bgmFiles[static_cast<int>(track)];
    if (!file) {
        const char* path = trackToPath(track);
        if (!path) return;
        file = std::fopen(path, "rb");
    }
    s_bgmFile = file;
    if (!s_bgmFile) return;

    // boss / nyar_boss / credits restart from the beginning; other tracks resume where they were paused
    const bool restart = (track == MusicTrack::boss || track == MusicTrack::nyar_boss || track == MusicTrack::credits);
    long pos = restart ? 44 : s_trackPos[static_cast<int>(track)];
    if (pos < 44) pos = 44;
    std::fseek(s_bgmFile, pos, SEEK_SET);
    s_bgmPaused = false;

    if (!streamOpen_) {
        mm_stream stream{};
        stream.sampling_rate = 16000;
        stream.buffer_length = BGM_STREAM_SAMPLES;
        stream.callback = bgmStreamCallback;
        stream.format = MM_STREAM_16BIT_MONO;
        stream.timer = MM_TIMER0;
        stream.manual = true;
        mmStreamOpen(&stream);
        streamOpen_ = true;
    }
}

void AudioSystem::update() {
    frameCounter_++;
    if (onlineMode_) return;
    if (streamOpen_) {
        mmStreamUpdate();
    }
    if (!nitroReady_) return;

    s_frame = frameCounter_;
    tickSimpleLoop(s_flame);
    tickSimpleLoop(s_laser);
    tickSimpleLoop(s_grapple);
    tickSimpleLoop(s_cicada);
    tickSimpleLoop(s_laugh);

    // Rain fades in/out over 800 ms and keeps fading after the gameplay scene has left
    if (s_rain.active && s_rainFadeMs < RAIN_FADE_TOTAL_MS) {
        s_rainFadeMs += 17;
        if (s_rainFadeMs > RAIN_FADE_TOTAL_MS) s_rainFadeMs = RAIN_FADE_TOTAL_MS;
    } else if (!s_rain.active && s_rainFadeMs > 0) {
        s_rainFadeMs -= 17;
        if (s_rainFadeMs < 0) s_rainFadeMs = 0;
    }
    if (s_rain.active || s_rainFadeMs > 0) {
        const SfxId wantRain = s_rainAcid ? SfxId::acid_rain_loop : SfxId::rain_loop;
        if (s_rain.sfx != wantRain) {
            if (s_rain.handle) { mmEffectCancel(s_rain.handle); s_rain.handle = 0; }
            mmUnloadEffect(sfxDef(s_rain.sfx).id);
            mmLoadEffect(sfxDef(wantRain).id);
            s_rain.sfx = wantRain;
        }
        const int vol = rainVolume();
        if (!s_rain.handle || s_frame >= s_rain.nextFrame) {
            startLoop(s_rain, vol);
            s_rainSentVol = vol;
        } else if (vol != s_rainSentVol) { // only talk to the ARM7 when the fade/volume actually changed
            mmEffectVolume(s_rain.handle, vol);
            s_rainSentVol = vol;
        }
    } else if (s_rain.handle) {
        mmEffectCancel(s_rain.handle);
        s_rain.handle = 0;
    }
}

void AudioSystem::playSfx(SfxId sfx) {
    if (!nitroReady_ || onlineMode_ || g_save.settings().muted) return;
    // Loop effects are driven by their set*Active() state only (SoundSystem has no one-shot for them)
    if (sfx == SfxId::grapple_reel || sfx == SfxId::flamethrower || sfx == SfxId::laser_loop ||
        sfx == SfxId::rain_loop || sfx == SfxId::acid_rain_loop || sfx == SfxId::cicada_loop || sfx == SfxId::boss_laugh) return;
    const SfxDef d = sfxDef(sfx);
    if (d.sfxScaled && g_save.settings().sfxVolume == 0) return;
    int idx = static_cast<int>(sfx);
    if (d.debounceMs) {
        if (lastSfxFrame_[idx] != 0 && ((frameCounter_ - lastSfxFrame_[idx]) * 1000u) / 60u < d.debounceMs) return;
        lastSfxFrame_[idx] = frameCounter_;
    }

    mm_sound_effect eff{};
    eff.id = d.id;
    eff.rate = 1024;
    eff.handle = 0;
    eff.volume = effVolume(d);
    eff.panning = 128;
    mmEffectEx(&eff);
}

void AudioSystem::stopAllGameplayLoops() {
    setRainActive(false);
    setCicadaActive(false);
    setFlamethrowerActive(false);
    setLaserActive(false);
    setGrappleReelActive(false);
}

void AudioSystem::setRainActive(bool active, bool acid) {
    if (!nitroReady_ || onlineMode_) return;
    s_rain.active = active;
    if (active) s_rainAcid = acid;
}

void AudioSystem::setCicadaActive(bool active) { if (!onlineMode_) setSimpleLoop(s_cicada, active, nitroReady_); }
void AudioSystem::setFlamethrowerActive(bool active) { if (!onlineMode_) setSimpleLoop(s_flame, active, nitroReady_); }
void AudioSystem::setLaserActive(bool active) { if (!onlineMode_) setSimpleLoop(s_laser, active, nitroReady_); }
void AudioSystem::setGrappleReelActive(bool active) { if (!onlineMode_) setSimpleLoop(s_grapple, active, nitroReady_); }

void AudioSystem::updateAmbient(bool rainActive, bool cicadaActive, bool acidRain) {
    if (onlineMode_) return;
    setRainActive(rainActive, acidRain);
    setCicadaActive(cicadaActive);
}

void AudioSystem::startBossLaughLoop() {
    if (!nitroReady_ || onlineMode_ || s_laugh.active) return;
    s_laugh.active = true;
    startLoop(s_laugh);
}

void AudioSystem::stopBossLaughLoop() {
    if (!nitroReady_) return;
    stopLoop(s_laugh);
}
