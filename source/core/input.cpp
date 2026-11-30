#include "input.hpp"

InputState g_input;

void InputState::update() {
    scanKeys();
    down = keysDown();
    held = keysHeld();
    up = keysUp();

    bool prevTouch = touchHeld;
    touchHeld = (held & KEY_TOUCH) != 0;
    touchDown = !prevTouch && touchHeld;
    touchUp = prevTouch && !touchHeld;

    if (touchHeld) {
        touchPosition tp;
        touchRead(&tp);
        touchX = tp.px;
        touchY = tp.py;
    }
}

int InputState::moveX() const {
    int dx = 0;
    if (held & KEY_LEFT) dx -= 1;
    if (held & KEY_RIGHT) dx += 1;
    return dx;
}

int InputState::moveY() const {
    int dy = 0;
    if (held & KEY_UP) dy -= 1;
    if (held & KEY_DOWN) dy += 1;
    return dy;
}
