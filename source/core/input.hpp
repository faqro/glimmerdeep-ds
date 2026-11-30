#pragma once
#include <nds.h>
#include <cstdint>

struct InputState {
    uint32_t down = 0;
    uint32_t held = 0;
    uint32_t up = 0;

    bool touchHeld = false;
    bool touchDown = false;
    bool touchUp = false;
    int touchX = 0;
    int touchY = 0;

    void update();

    // Gameplay semantic helpers matching the DS porting plan:
    // D-Pad: movement
    // L / R: rotate aim angle
    // A: Interact | B: Attack / Use | Y: Dodge | X: Map toggle
    // START: Pause | SELECT: Misc HUD toggle
    int moveX() const;
    int moveY() const;
    bool aimLeftHeld() const { return (held & KEY_L) != 0; }
    bool aimRightHeld() const { return (held & KEY_R) != 0; }
    bool interactDown() const { return (down & KEY_A) != 0; }
    bool attackDown() const { return (down & KEY_B) != 0; }
    bool attackHeld() const { return (held & KEY_B) != 0; }
    bool dodgeDown() const { return (down & KEY_Y) != 0; }
    bool mapToggleDown() const { return (down & KEY_X) != 0; }
    bool pauseDown() const { return (down & KEY_START) != 0; }
    bool miscDown() const { return (down & KEY_SELECT) != 0; }

    bool touchInRect(int x, int y, int w, int h) const {
        return touchDown && touchX >= x && touchX < x + w && touchY >= y && touchY < y + h;
    }
};

extern InputState g_input;
