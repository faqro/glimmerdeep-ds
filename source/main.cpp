#include <nds.h>
#include <filesystem.h>
#include "core/input.hpp"
#include "core/save.hpp"
#include "core/audio.hpp"
#include "gfx/renderer.hpp"
#include "scenes/scenes.hpp"

int main(int argc, char* argv[]) {
    bool nitroOk = nitroFSInit(nullptr);
    g_save.init();
    g_audio.init(nitroOk);
    Gfx::g_renderer.init();

    g_scenes.start(SceneId::menu);

    while (1) {
        g_input.update();
        g_audio.update();
        g_scenes.update();

        swiWaitForVBlank();
        g_scenes.render();
    }
    return 0;
}
