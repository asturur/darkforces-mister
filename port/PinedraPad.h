#pragma once
#include <TFE_Input/input.h>

// Only called by the original game's menus. Never synthesize held keyboard
// state that can leak into movement, actions, or controller rebinding.
namespace PinedraPad {
inline bool accept() { return TFE_Input::buttonPressed(CONTROLLER_BUTTON_A); }
inline bool cancel() { return TFE_Input::buttonPressed(CONTROLLER_BUTTON_B); }
inline bool start()  { return TFE_Input::buttonPressed(CONTROLLER_BUTTON_START); }

inline float stick(Button button) {
    switch (button) {
        case CONTROLLER_BUTTON_DPAD_UP:    return  TFE_Input::getAxis(AXIS_LEFT_Y);
        case CONTROLLER_BUTTON_DPAD_DOWN:  return -TFE_Input::getAxis(AXIS_LEFT_Y);
        case CONTROLLER_BUTTON_DPAD_LEFT:  return -TFE_Input::getAxis(AXIS_LEFT_X);
        case CONTROLLER_BUTTON_DPAD_RIGHT: return  TFE_Input::getAxis(AXIS_LEFT_X);
        default: return 0;
    }
}
inline unsigned& latched() {
    static unsigned mask = 0;
    return mask;
}
inline void endFrame() {
    // Hysteresis keeps one stick deflection from advancing several items.
    for (int i=CONTROLLER_BUTTON_DPAD_UP; i<=CONTROLLER_BUTTON_DPAD_RIGHT; ++i) {
        float value=stick(Button(i));
        if (value>.55f) latched() |= 1u<<i;
        if (value<.35f) latched() &= ~(1u<<i);
    }
}
inline bool pressed(Button b) {
    return TFE_Input::buttonPressed(b) || (stick(b)>.55f && !(latched() & (1u<<b)));
}
inline bool held(Button b) {
    return TFE_Input::buttonDown(b) || stick(b)>.55f;
}
inline int horizontal() {
    return int(pressed(CONTROLLER_BUTTON_DPAD_RIGHT)) - int(pressed(CONTROLLER_BUTTON_DPAD_LEFT));
}
inline int vertical() {
    return int(pressed(CONTROLLER_BUTTON_DPAD_DOWN)) - int(pressed(CONTROLLER_BUTTON_DPAD_UP));
}
}
