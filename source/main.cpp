#include <nds.h>
#include <fat.h>
#include <dirent.h>
#include <filesystem.h>
#include <strings.h>
#include <cstdio>
#include <cstring>
#include <cerrno>
#include <exception>
#include <malloc.h>
#include "core/input.hpp"
#include "core/save.hpp"
#include "core/audio.hpp"
#include "core/overlay.hpp"
#include "net/online_gate.hpp"
#include "gfx/renderer.hpp"
#include "scenes/scenes.hpp"

namespace {

bool isOurRom(const char* name) {
    const size_t n = std::strlen(name);
    if (n < 5 || strncasecmp(name, "glimmerdeep", 11) != 0) return false;
    return strcasecmp(name + n - 4, ".nds") == 0;
}

// Some flash-cart kernels do not pass the ROM path (argv[0]), so NitroFS cannot find the ROM on its own. Look for it on the SD card.
bool findRomOnSd(const char* dir, int depth, char* out, size_t outLen) {
    DIR* d = opendir(dir);
    if (!d) return false;
    bool found = false;
    while (!found) {
        dirent* e = readdir(d);
        if (!e) break;
        if (e->d_name[0] == '.') continue;
        char path[600];
        std::snprintf(path, sizeof(path), "%s%s%s", dir, dir[std::strlen(dir) - 1] == '/' ? "" : "/", e->d_name);
        if (e->d_type == DT_DIR) {
            if (depth > 0) found = findRomOnSd(path, depth - 1, out, outLen);
        } else if (isOurRom(e->d_name)) {
            std::snprintf(out, outLen, "%s", path);
            found = true;
        }
    }
    closedir(d);
    return found;
}

bool nitroFilesReadable() {
    FILE* f = std::fopen("nitro:/audio/common.sdat", "rb");
    if (!f) return false;
    std::fclose(f);
    return true;
}

// Returns true when NitroFS works; `how` describes the path taken (shown in Settings > AUDIO for troubleshooting flash-cart loaders).
bool initNitroFs(const char* argv0, char* how, size_t howLen) {
    if (nitroFSInit(nullptr)) {
        if (nitroFilesReadable()) { std::snprintf(how, howLen, "NITRO OK (ARGV)"); return true; }
        nitroFSExit();
    }
    const int firstErr = errno;
    if (!fatInitDefault()) { std::snprintf(how, howLen, "NITRO FAIL e%d NO FAT", firstErr); return false; }
    if (argv0 && argv0[0] && nitroFSInit(argv0) && nitroFilesReadable()) { std::snprintf(how, howLen, "NITRO OK (ARGV2)"); return true; }
    nitroFSExit();
    static const char* const kRoots[] = { "fat:/", "sd:/" };
    char path[600];
    for (const char* root : kRoots) {
        if (findRomOnSd(root, 2, path, sizeof(path)) && nitroFSInit(path)) {
            if (nitroFilesReadable()) { std::snprintf(how, howLen, "NITRO OK (SCAN)"); return true; }
            nitroFSExit();
        }
    }
    std::snprintf(how, howLen, "NITRO FAIL e%d NO ROM", firstErr);
    return false;
}

// Sprites, audio and the online code are all loaded from the ROM file, so there is nothing to run without it.
void fatalNoNitro(const char* how) {
    consoleDemoInit();
    std::printf("\n Glimmerdeep could not read\n its game data.\n\n %s\n\n Put glimmerdeep.nds in the\n root of the SD card and\n launch it again.\n", how);
    while (1) swiWaitForVBlank();
}

// Without this an uncaught exception (running out of memory, mostly) ends in abort(), which just powers the DS off
[[noreturn]] void onTerminate() {
    const char* what = "unknown error";
    static char msg[64];
    if (auto e = std::current_exception()) {
        try {
            std::rethrow_exception(e);
        } catch (const std::exception& ex) {
            std::snprintf(msg, sizeof(msg), "%s", ex.what());
            what = msg;
        } catch (...) {
        }
    }
    setBrightness(3, 0);
    consoleDemoInit();
    std::printf("\n Glimmerdeep stopped:\n\n %s\n\n Free memory: %u KB\n\n Turn the DS off and on.\n", what,
                (unsigned)((getHeapLimit() - getHeapEnd() + mallinfo().fordblks) / 1024));
    while (1) swiWaitForVBlank();
}

} // namespace

int main(int argc, char* argv[]) {
    Overlay::reserve(); // before the heap grows into the online code's region
    std::set_terminate(onTerminate);
    char how[40];
    const char* argv0 = (argc > 0 && argv) ? argv[0] : nullptr;
    bool nitroOk = initNitroFs(argv0, how, sizeof(how));
    if (!nitroOk) fatalNoNitro(how);
    // Music is streamed from the ROM file on the SD card: without a lookup cache every backwards seek (looping a track, resuming one) walks the
    // FAT cluster chain from the start of the 26 MB file and stalls the audio.
    nitroFSInitLookupCache(96 * 1024);
    g_save.init();
    g_audio.init(nitroOk);
    g_audio.setDiagnostics(how, argv0 ? argv0 : "(NO ARGV)");
    Gfx::g_renderer.init();

    g_scenes.start(SceneId::menu);

    while (1) {
        g_input.update();
        Net::updateIfOnline();
        g_audio.update();
        g_scenes.update();

        if (Net::isOnlineActive()) {
            // Yield cooperatively so dswifi9/lwIP and Wiistero cothreads run while waiting for VBlank.
            cothread_yield_irq(IRQ_VBLANK);
        } else {
            swiWaitForVBlank();
        }
        Gfx::commitFrame();
        g_scenes.render();
    }
    return 0;
}
