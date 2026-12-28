/**
 * SDL_libretro - input subsystem
 * @file SDL_libretro_input.h
 */

#if defined(SDL_LIBRETRO_IMPLEMENTATION) && !defined(SDL_LIBRETRO_INPUT_IMPL_ONCE)
#define SDL_LIBRETRO_INPUT_IMPL_ONCE

/**
 * @internal
 * The default SDL button for each RETRO_DEVICE_ID_JOYPAD_* id; seeds
 * SDL_Libretro::gamepadButtons at creation.
 */
static const SDL_GamepadButton SDL_Libretro_DefaultGamepadButtons[SDL_LIBRETRO_MAX_JOYPAD_BUTTONS] = {
    SDL_GAMEPAD_BUTTON_SOUTH, // B
    SDL_GAMEPAD_BUTTON_WEST, // Y
    SDL_GAMEPAD_BUTTON_BACK, // Select
    SDL_GAMEPAD_BUTTON_START, // Start
    SDL_GAMEPAD_BUTTON_DPAD_UP, // Up
    SDL_GAMEPAD_BUTTON_DPAD_DOWN, // Down
    SDL_GAMEPAD_BUTTON_DPAD_LEFT, // Left
    SDL_GAMEPAD_BUTTON_DPAD_RIGHT, // Right
    SDL_GAMEPAD_BUTTON_EAST, // A
    SDL_GAMEPAD_BUTTON_NORTH, // X
    SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, // L
    SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, // R
    SDL_GAMEPAD_BUTTON_LEFT_PADDLE1, // L2, normally driven by the trigger axis
    SDL_GAMEPAD_BUTTON_RIGHT_PADDLE1, // R2, normally driven by the trigger axis
    SDL_GAMEPAD_BUTTON_LEFT_STICK, // L3
    SDL_GAMEPAD_BUTTON_RIGHT_STICK, // R3
};

/**
 * @internal
 * Ports a RETRO_DEVICE_ID_JOYPAD_* to a SDL_GamepadButton.
 *
 * @see RETRO_DEVICE_ID_JOYPAD_B
 * @see SDL_GAMEPAD_BUTTON_SOUTH
 */
static SDL_GamepadButton SDL_Libretro_RetroJoypadToGamepadButton(const SDL_Libretro* lr, unsigned port, unsigned button) {
    return port < SDL_LIBRETRO_MAX_USERS && button < SDL_LIBRETRO_MAX_JOYPAD_BUTTONS
               ? lr->gamepadButtons[port][button]
               : SDL_GAMEPAD_BUTTON_INVALID;
}

/**
 * @internal
 * Whether the port's analog-to-digital stick currently pushes the given
 * D-Pad direction, using the same threshold as the L2/R2 trigger axes.
 *
 * @see SDL_Libretro_SetAnalogToDigital()
 */
static bool SDL_Libretro_AnalogToDigitalPressed(const SDL_Libretro* lr, unsigned port, unsigned id) {
    SDL_LibretroAnalogToDigital stick = lr->analogToDigital[port];
    if (stick == SDL_LIBRETRO_ANALOG_TO_DIGITAL_NONE) {
        return false;
    }
    bool right = stick == SDL_LIBRETRO_ANALOG_TO_DIGITAL_RIGHT;
    SDL_GamepadAxis axisX = right ? SDL_GAMEPAD_AXIS_RIGHTX : SDL_GAMEPAD_AXIS_LEFTX;
    SDL_GamepadAxis axisY = right ? SDL_GAMEPAD_AXIS_RIGHTY : SDL_GAMEPAD_AXIS_LEFTY;
    switch (id) {
        case RETRO_DEVICE_ID_JOYPAD_UP: return SDL_GetGamepadAxis(lr->gamepads[port], axisY) < -8192;
        case RETRO_DEVICE_ID_JOYPAD_DOWN: return SDL_GetGamepadAxis(lr->gamepads[port], axisY) > 8192;
        case RETRO_DEVICE_ID_JOYPAD_LEFT: return SDL_GetGamepadAxis(lr->gamepads[port], axisX) < -8192;
        case RETRO_DEVICE_ID_JOYPAD_RIGHT: return SDL_GetGamepadAxis(lr->gamepads[port], axisX) > 8192;
        default: return false;
    }
}

/**
 * @internal
 * The one table behind both keyboard lookups: each RETROK_* and the SDL
 * physical key it stands for, one row per key so the polled state and the
 * keyboard callback cannot disagree.
 *
 * RETROK_* names a key by its unshifted US symbol, so the shifted symbols
 * (RETROK_EXCLAIM, RETROK_HASH, RETROK_PLUS...) have no key of their own and
 * are left out: they always read as not pressed, and reach the core as the
 * character of the keyboard callback instead. The Windows/Command keys are
 * RETROK_LSUPER/RSUPER, as in RetroArch, so RETROK_LMETA/RMETA have no key.
 */
#define SDL_LIBRETRO_KEYMAP(X)                        \
    X(RETROK_BACKSPACE, SDL_SCANCODE_BACKSPACE)       \
    X(RETROK_TAB, SDL_SCANCODE_TAB)                   \
    X(RETROK_CLEAR, SDL_SCANCODE_CLEAR)               \
    X(RETROK_PAUSE, SDL_SCANCODE_PAUSE)               \
    X(RETROK_RETURN, SDL_SCANCODE_RETURN)             \
    X(RETROK_ESCAPE, SDL_SCANCODE_ESCAPE)             \
    X(RETROK_SPACE, SDL_SCANCODE_SPACE)               \
    X(RETROK_QUOTE, SDL_SCANCODE_APOSTROPHE)          \
    X(RETROK_COMMA, SDL_SCANCODE_COMMA)               \
    X(RETROK_MINUS, SDL_SCANCODE_MINUS)               \
    X(RETROK_PERIOD, SDL_SCANCODE_PERIOD)             \
    X(RETROK_SLASH, SDL_SCANCODE_SLASH)               \
    X(RETROK_0, SDL_SCANCODE_0)                       \
    X(RETROK_1, SDL_SCANCODE_1)                       \
    X(RETROK_2, SDL_SCANCODE_2)                       \
    X(RETROK_3, SDL_SCANCODE_3)                       \
    X(RETROK_4, SDL_SCANCODE_4)                       \
    X(RETROK_5, SDL_SCANCODE_5)                       \
    X(RETROK_6, SDL_SCANCODE_6)                       \
    X(RETROK_7, SDL_SCANCODE_7)                       \
    X(RETROK_8, SDL_SCANCODE_8)                       \
    X(RETROK_9, SDL_SCANCODE_9)                       \
    X(RETROK_SEMICOLON, SDL_SCANCODE_SEMICOLON)       \
    X(RETROK_EQUALS, SDL_SCANCODE_EQUALS)             \
    X(RETROK_LEFTBRACKET, SDL_SCANCODE_LEFTBRACKET)   \
    X(RETROK_BACKSLASH, SDL_SCANCODE_BACKSLASH)       \
    X(RETROK_RIGHTBRACKET, SDL_SCANCODE_RIGHTBRACKET) \
    X(RETROK_BACKQUOTE, SDL_SCANCODE_GRAVE)           \
    X(RETROK_a, SDL_SCANCODE_A)                       \
    X(RETROK_b, SDL_SCANCODE_B)                       \
    X(RETROK_c, SDL_SCANCODE_C)                       \
    X(RETROK_d, SDL_SCANCODE_D)                       \
    X(RETROK_e, SDL_SCANCODE_E)                       \
    X(RETROK_f, SDL_SCANCODE_F)                       \
    X(RETROK_g, SDL_SCANCODE_G)                       \
    X(RETROK_h, SDL_SCANCODE_H)                       \
    X(RETROK_i, SDL_SCANCODE_I)                       \
    X(RETROK_j, SDL_SCANCODE_J)                       \
    X(RETROK_k, SDL_SCANCODE_K)                       \
    X(RETROK_l, SDL_SCANCODE_L)                       \
    X(RETROK_m, SDL_SCANCODE_M)                       \
    X(RETROK_n, SDL_SCANCODE_N)                       \
    X(RETROK_o, SDL_SCANCODE_O)                       \
    X(RETROK_p, SDL_SCANCODE_P)                       \
    X(RETROK_q, SDL_SCANCODE_Q)                       \
    X(RETROK_r, SDL_SCANCODE_R)                       \
    X(RETROK_s, SDL_SCANCODE_S)                       \
    X(RETROK_t, SDL_SCANCODE_T)                       \
    X(RETROK_u, SDL_SCANCODE_U)                       \
    X(RETROK_v, SDL_SCANCODE_V)                       \
    X(RETROK_w, SDL_SCANCODE_W)                       \
    X(RETROK_x, SDL_SCANCODE_X)                       \
    X(RETROK_y, SDL_SCANCODE_Y)                       \
    X(RETROK_z, SDL_SCANCODE_Z)                       \
    X(RETROK_DELETE, SDL_SCANCODE_DELETE)             \
    X(RETROK_KP0, SDL_SCANCODE_KP_0)                  \
    X(RETROK_KP1, SDL_SCANCODE_KP_1)                  \
    X(RETROK_KP2, SDL_SCANCODE_KP_2)                  \
    X(RETROK_KP3, SDL_SCANCODE_KP_3)                  \
    X(RETROK_KP4, SDL_SCANCODE_KP_4)                  \
    X(RETROK_KP5, SDL_SCANCODE_KP_5)                  \
    X(RETROK_KP6, SDL_SCANCODE_KP_6)                  \
    X(RETROK_KP7, SDL_SCANCODE_KP_7)                  \
    X(RETROK_KP8, SDL_SCANCODE_KP_8)                  \
    X(RETROK_KP9, SDL_SCANCODE_KP_9)                  \
    X(RETROK_KP_PERIOD, SDL_SCANCODE_KP_PERIOD)       \
    X(RETROK_KP_DIVIDE, SDL_SCANCODE_KP_DIVIDE)       \
    X(RETROK_KP_MULTIPLY, SDL_SCANCODE_KP_MULTIPLY)   \
    X(RETROK_KP_MINUS, SDL_SCANCODE_KP_MINUS)         \
    X(RETROK_KP_PLUS, SDL_SCANCODE_KP_PLUS)           \
    X(RETROK_KP_ENTER, SDL_SCANCODE_KP_ENTER)         \
    X(RETROK_KP_EQUALS, SDL_SCANCODE_KP_EQUALS)       \
    X(RETROK_UP, SDL_SCANCODE_UP)                     \
    X(RETROK_DOWN, SDL_SCANCODE_DOWN)                 \
    X(RETROK_RIGHT, SDL_SCANCODE_RIGHT)               \
    X(RETROK_LEFT, SDL_SCANCODE_LEFT)                 \
    X(RETROK_INSERT, SDL_SCANCODE_INSERT)             \
    X(RETROK_HOME, SDL_SCANCODE_HOME)                 \
    X(RETROK_END, SDL_SCANCODE_END)                   \
    X(RETROK_PAGEUP, SDL_SCANCODE_PAGEUP)             \
    X(RETROK_PAGEDOWN, SDL_SCANCODE_PAGEDOWN)         \
    X(RETROK_F1, SDL_SCANCODE_F1)                     \
    X(RETROK_F2, SDL_SCANCODE_F2)                     \
    X(RETROK_F3, SDL_SCANCODE_F3)                     \
    X(RETROK_F4, SDL_SCANCODE_F4)                     \
    X(RETROK_F5, SDL_SCANCODE_F5)                     \
    X(RETROK_F6, SDL_SCANCODE_F6)                     \
    X(RETROK_F7, SDL_SCANCODE_F7)                     \
    X(RETROK_F8, SDL_SCANCODE_F8)                     \
    X(RETROK_F9, SDL_SCANCODE_F9)                     \
    X(RETROK_F10, SDL_SCANCODE_F10)                   \
    X(RETROK_F11, SDL_SCANCODE_F11)                   \
    X(RETROK_F12, SDL_SCANCODE_F12)                   \
    X(RETROK_F13, SDL_SCANCODE_F13)                   \
    X(RETROK_F14, SDL_SCANCODE_F14)                   \
    X(RETROK_F15, SDL_SCANCODE_F15)                   \
    X(RETROK_NUMLOCK, SDL_SCANCODE_NUMLOCKCLEAR)      \
    X(RETROK_CAPSLOCK, SDL_SCANCODE_CAPSLOCK)         \
    X(RETROK_SCROLLOCK, SDL_SCANCODE_SCROLLLOCK)      \
    X(RETROK_RSHIFT, SDL_SCANCODE_RSHIFT)             \
    X(RETROK_LSHIFT, SDL_SCANCODE_LSHIFT)             \
    X(RETROK_RCTRL, SDL_SCANCODE_RCTRL)               \
    X(RETROK_LCTRL, SDL_SCANCODE_LCTRL)               \
    X(RETROK_RALT, SDL_SCANCODE_RALT)                 \
    X(RETROK_LALT, SDL_SCANCODE_LALT)                 \
    X(RETROK_LSUPER, SDL_SCANCODE_LGUI)               \
    X(RETROK_RSUPER, SDL_SCANCODE_RGUI)               \
    X(RETROK_MODE, SDL_SCANCODE_MODE)                 \
    X(RETROK_HELP, SDL_SCANCODE_HELP)                 \
    X(RETROK_PRINT, SDL_SCANCODE_PRINTSCREEN)         \
    X(RETROK_SYSREQ, SDL_SCANCODE_SYSREQ)             \
    X(RETROK_MENU, SDL_SCANCODE_APPLICATION)          \
    X(RETROK_POWER, SDL_SCANCODE_POWER)               \
    X(RETROK_UNDO, SDL_SCANCODE_UNDO)                 \
    X(RETROK_OEM_102, SDL_SCANCODE_NONUSBACKSLASH)

/**
 * @internal
 * Ports a RETROK_* to a SDL_SCANCODE_*
 *
 * @see RETROK_BACKSPACE
 * @see SDL_SCANCODE_BACKSPACE
 * @see SDL_Libretro_ScancodeToRetroKey()
 */
static SDL_Scancode SDL_Libretro_RetroKeyToScancode(unsigned key) {
    switch (key) {
#define SDL_LIBRETRO_KEYMAP_CASE(retrokey, scancode) \
    case retrokey: return scancode;
        SDL_LIBRETRO_KEYMAP(SDL_LIBRETRO_KEYMAP_CASE)
#undef SDL_LIBRETRO_KEYMAP_CASE
        default: return SDL_SCANCODE_UNKNOWN;
    }
}

/**
 * @internal
 * Ports a SDL physical key to a RETROK_*.
 *
 * @see SDL_SCANCODE_BACKSPACE
 * @see RETROK_BACKSPACE
 * @see SDL_Libretro_RetroKeyToScancode()
 */
static unsigned SDL_Libretro_ScancodeToRetroKey(SDL_Scancode scancode) {
    switch (scancode) {
#define SDL_LIBRETRO_KEYMAP_CASE(retrokey, scancode) \
    case scancode: return retrokey;
        SDL_LIBRETRO_KEYMAP(SDL_LIBRETRO_KEYMAP_CASE)
#undef SDL_LIBRETRO_KEYMAP_CASE
        default: return RETROK_UNKNOWN;
    }
}

/**
 * @internal
 * Map SDL modifier flags to the RETROKMOD_* bitmask the core expects.
 */
static uint16_t SDL_Libretro_KeymodToRetroMod(SDL_Keymod mod) {
    uint16_t retromod = RETROKMOD_NONE;
    if (mod & SDL_KMOD_SHIFT) retromod |= RETROKMOD_SHIFT;
    if (mod & SDL_KMOD_CTRL) retromod |= RETROKMOD_CTRL;
    if (mod & SDL_KMOD_ALT) retromod |= RETROKMOD_ALT;
    if (mod & SDL_KMOD_GUI) retromod |= RETROKMOD_META;
    if (mod & SDL_KMOD_NUM) retromod |= RETROKMOD_NUMLOCK;
    if (mod & SDL_KMOD_CAPS) retromod |= RETROKMOD_CAPSLOCK;
    if (mod & SDL_KMOD_SCROLL) retromod |= RETROKMOD_SCROLLOCK;
    return retromod;
}

static void SDL_Libretro_InputPoll(void) {
    SDL_Libretro* lr = SDL_Libretro_active;
    if (!lr) return;

    // Mouse Position and Buttons, snapshotted once so every query this frame agrees.
    lr->core.inputMouseButtons = SDL_GetMouseState(&lr->core.inputMouseX, &lr->core.inputMouseY);

    // Relative Mouse Motion Accumulator; whole pixels are reported this frame
    // and the sub-pixel remainder carries over so slow motion isn't lost.
    lr->core.inputMotionX = SDL_truncf(lr->core.inputMotionAccumX);
    lr->core.inputMotionY = SDL_truncf(lr->core.inputMotionAccumY);
    lr->core.inputMotionAccumX -= lr->core.inputMotionX;
    lr->core.inputMotionAccumY -= lr->core.inputMotionY;

    // Mouse Wheel Accumulator
    lr->core.inputWheelX = lr->core.inputWheelAccumX;
    lr->core.inputWheelY = lr->core.inputWheelAccumY;
    lr->core.inputWheelAccumX = 0.0f;
    lr->core.inputWheelAccumY = 0.0f;
}

/**
 * @internal
 * Drop the mouse motion and wheel deltas that haven't been polled yet.
 *
 * Events keep accumulating while the core isn't running (paused, in a menu, or
 * between games), and would otherwise all land on the first frame it polls.
 */
static void SDL_Libretro_ResetMouseAccumulators(SDL_Libretro* lr) {
    lr->core.inputMotionAccumX = 0.0f;
    lr->core.inputMotionAccumY = 0.0f;
    lr->core.inputWheelAccumX = 0.0f;
    lr->core.inputWheelAccumY = 0.0f;
}

static bool SDL_Libretro_IsKeyDown(SDL_Scancode scancode) {
    // A custom binding can be any number, so stay within the state array.
    int numKeys = 0;
    const bool* state = SDL_GetKeyboardState(&numKeys);
    return scancode > SDL_SCANCODE_UNKNOWN && (int)scancode < numKeys && state[scancode];
}

/**
 * @internal
 * Calculate the pointer coordinates based on the current mouse position.
 *
 * The libretro pointer/lightgun coordinates are [-0x7FFF, 0x7FFF],
 * mapping the window-space mouse into render coordinates, then
 * considering the render destination rectangle (letterbox/integer-scale),
 * along with the rotation applied by SDL_Libretro_Render().
 *
 * @returns true if the cursor is inside the on-screen image, false if offscreen.
 */
static bool SDL_Libretro_PointerCoords(const SDL_Libretro* lr, int16_t* outX, int16_t* outY) {
    float mx = lr->core.inputMouseX;
    float my = lr->core.inputMouseY;

    // The mouse is in window coordinates, while renderDstRect is in render
    // coordinates (HiDPI pixel density, logical presentation).
    if (lr->renderer) {
        SDL_RenderCoordinatesFromWindow(lr->renderer, mx, my, &mx, &my);
    }

    SDL_FRect r = lr->core.renderDstRect;
    bool inside = r.w > 0.0f && r.h > 0.0f &&
                  mx >= r.x && mx < r.x + r.w &&
                  my >= r.y && my < r.y + r.h;

    if (r.w <= 0.0f || r.h <= 0.0f) {
        if (outX) *outX = 0;
        if (outY) *outY = 0;
        return false;
    }

    // Position within the on-screen image from 0 to 1.
    float sx = (mx - r.x) / r.w;
    float sy = (my - r.y) / r.h;

    // Fix the coordinates based on the current rotation.
    float u, v;
    switch (lr->core.rotation & 3) {
        case 1:
            u = 1.0f - sy;
            v = sx;
            break; // 90' CCW
        case 2:
            u = 1.0f - sx;
            v = 1.0f - sy;
            break; // 180'
        case 3:
            u = sy;
            v = 1.0f - sx;
            break; // 270' CCW
        default:
            u = sx;
            v = sy;
            break; // 0'
    }

    if (outX) *outX = (int16_t)(SDL_clamp(u * 2.0f - 1.0f, -1.0f, 1.0f) * 0x7FFF);
    if (outY) *outY = (int16_t)(SDL_clamp(v * 2.0f - 1.0f, -1.0f, 1.0f) * 0x7FFF);
    return inside;
}

static int16_t SDL_Libretro_InputState(unsigned port, unsigned device, unsigned index, unsigned id) {
    SDL_Libretro* lr = SDL_Libretro_active;
    if (!lr) return 0;

    // During a backward step's throwaway re-run, report neutral input so the
    // discarded frame doesn't react to currently-held buttons.
    if (lr->rewindActive) return 0;

    unsigned baseDevice = device & RETRO_DEVICE_MASK;

    switch (baseDevice) {
        case RETRO_DEVICE_JOYPAD: {
            if (id == RETRO_DEVICE_ID_JOYPAD_MASK) {
                int16_t mask = 0;
                for (unsigned b = 0; b <= RETRO_DEVICE_ID_JOYPAD_R3; b++) {
                    if (SDL_Libretro_InputState(port, device, index, b)) {
                        mask |= (1 << b);
                    }
                }
                return mask;
            }

            // Virtual joypad (per-port)
            if (port < SDL_LIBRETRO_MAX_USERS && id < SDL_LIBRETRO_MAX_JOYPAD_BUTTONS &&
                lr->core.virtualJoypadState[port][id]) {
                return 1;
            }

            // Keyboard mapping (port 0)
            if (port == 0 && id <= RETRO_DEVICE_ID_JOYPAD_R3) {
                if (SDL_Libretro_IsKeyDown(lr->keyboardPlayer1[id])) {
                    return 1;
                }
            }

            // Gamepad
            if (port < SDL_LIBRETRO_MAX_USERS && lr->gamepads[port]) {
                // L2/R2 are axes first; a bound button can also drive them.
                if (id == RETRO_DEVICE_ID_JOYPAD_L2 &&
                    SDL_GetGamepadAxis(lr->gamepads[port], SDL_GAMEPAD_AXIS_LEFT_TRIGGER) > 8192) {
                    return 1;
                }
                if (id == RETRO_DEVICE_ID_JOYPAD_R2 &&
                    SDL_GetGamepadAxis(lr->gamepads[port], SDL_GAMEPAD_AXIS_RIGHT_TRIGGER) > 8192) {
                    return 1;
                }

                // The port's analog-to-digital stick can also push the D-Pad.
                if (SDL_Libretro_AnalogToDigitalPressed(lr, port, id)) {
                    return 1;
                }

                SDL_GamepadButton btn = SDL_Libretro_RetroJoypadToGamepadButton(lr, port, id);
                if (btn != SDL_GAMEPAD_BUTTON_INVALID) {
                    return SDL_GetGamepadButton(lr->gamepads[port], btn) ? 1 : 0;
                }
            }
            return 0;
        }

        case RETRO_DEVICE_ANALOG: {
            if (port < SDL_LIBRETRO_MAX_USERS && lr->gamepads[port]) {
                SDL_Gamepad* gp = lr->gamepads[port];
                if (index == RETRO_DEVICE_INDEX_ANALOG_LEFT ||
                    index == RETRO_DEVICE_INDEX_ANALOG_RIGHT) {
                    // Only the X and Y axes exist on a stick.
                    if (id != RETRO_DEVICE_ID_ANALOG_X && id != RETRO_DEVICE_ID_ANALOG_Y) return 0;
                    SDL_GamepadAxis axis = SDL_GAMEPAD_AXIS_INVALID;
                    if (index == RETRO_DEVICE_INDEX_ANALOG_LEFT) {
                        axis = (id == RETRO_DEVICE_ID_ANALOG_X) ? SDL_GAMEPAD_AXIS_LEFTX : SDL_GAMEPAD_AXIS_LEFTY;
                    }
                    else {
                        axis = (id == RETRO_DEVICE_ID_ANALOG_X) ? SDL_GAMEPAD_AXIS_RIGHTX : SDL_GAMEPAD_AXIS_RIGHTY;
                    }
                    return SDL_GetGamepadAxis(gp, axis);
                }
                if (index == RETRO_DEVICE_INDEX_ANALOG_BUTTON) {
                    // Per-button analog pressure. L2/R2 map to the trigger axes
                    // (0..0x7FFF); every other button is digital (0 or 0x7FFF).
                    if (id == RETRO_DEVICE_ID_JOYPAD_L2) {
                        return SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_LEFT_TRIGGER);
                    }
                    if (id == RETRO_DEVICE_ID_JOYPAD_R2) {
                        return SDL_GetGamepadAxis(gp, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
                    }
                    SDL_GamepadButton btn = SDL_Libretro_RetroJoypadToGamepadButton(lr, port, id);
                    if (btn != SDL_GAMEPAD_BUTTON_INVALID && SDL_GetGamepadButton(gp, btn)) {
                        return 0x7FFF;
                    }
                }
            }
            return 0;
        }

        case RETRO_DEVICE_KEYBOARD: {
            SDL_Scancode sc = SDL_Libretro_RetroKeyToScancode(id);
            return SDL_Libretro_IsKeyDown(sc) ? 1 : 0;
        }

        case RETRO_DEVICE_MOUSE: {
            if (port != lr->mousePort) return 0;
            switch (id) {
                case RETRO_DEVICE_ID_MOUSE_X:
                    return (int16_t)SDL_clamp(lr->core.inputMotionX, -32768.0f, 32767.0f);
                case RETRO_DEVICE_ID_MOUSE_Y:
                    return (int16_t)SDL_clamp(lr->core.inputMotionY, -32768.0f, 32767.0f);
                case RETRO_DEVICE_ID_MOUSE_LEFT:
                    return (lr->core.inputMouseButtons & SDL_BUTTON_LMASK) ? 1 : 0;
                case RETRO_DEVICE_ID_MOUSE_RIGHT:
                    return (lr->core.inputMouseButtons & SDL_BUTTON_RMASK) ? 1 : 0;
                case RETRO_DEVICE_ID_MOUSE_MIDDLE:
                    return (lr->core.inputMouseButtons & SDL_BUTTON_MMASK) ? 1 : 0;
                case RETRO_DEVICE_ID_MOUSE_BUTTON_4:
                    return (lr->core.inputMouseButtons & SDL_BUTTON_X1MASK) ? 1 : 0;
                case RETRO_DEVICE_ID_MOUSE_BUTTON_5:
                    return (lr->core.inputMouseButtons & SDL_BUTTON_X2MASK) ? 1 : 0;
                case RETRO_DEVICE_ID_MOUSE_WHEELUP:
                    return lr->core.inputWheelY > 0.0f ? 1 : 0;
                case RETRO_DEVICE_ID_MOUSE_WHEELDOWN:
                    return lr->core.inputWheelY < 0.0f ? 1 : 0;
                case RETRO_DEVICE_ID_MOUSE_HORIZ_WHEELUP:
                    return lr->core.inputWheelX > 0.0f ? 1 : 0;
                case RETRO_DEVICE_ID_MOUSE_HORIZ_WHEELDOWN:
                    return lr->core.inputWheelX < 0.0f ? 1 : 0;
            }
            return 0;
        }

        case RETRO_DEVICE_POINTER: {
            if (port != lr->mousePort || index > 0) return 0;

            switch (id) {
                case RETRO_DEVICE_ID_POINTER_X: {
                    int16_t x = 0;
                    SDL_Libretro_PointerCoords(lr, &x, NULL);
                    return x;
                }
                case RETRO_DEVICE_ID_POINTER_Y: {
                    int16_t y = 0;
                    SDL_Libretro_PointerCoords(lr, NULL, &y);
                    return y;
                }
                case RETRO_DEVICE_ID_POINTER_PRESSED:
                case RETRO_DEVICE_ID_POINTER_COUNT:
                    // A press only counts inside the game screen, so clicking
                    // the letterbox bars isn't a touch at the clamped edge.
                    if (!(lr->core.inputMouseButtons & SDL_BUTTON_LMASK)) return 0;
                    return SDL_Libretro_PointerCoords(lr, NULL, NULL) ? 1 : 0;
                case RETRO_DEVICE_ID_POINTER_IS_OFFSCREEN:
                    return SDL_Libretro_PointerCoords(lr, NULL, NULL) ? 0 : 1;
            }
            return 0;
        }

        case RETRO_DEVICE_LIGHTGUN: {
            if (port != lr->mousePort) return 0;
            switch (id) {
                // Aim maps through the render rect + rotation, like the pointer,
                // except that out-of-bounds is reported as -0x8000.
                case RETRO_DEVICE_ID_LIGHTGUN_SCREEN_X: {
                    int16_t x = 0;
                    return SDL_Libretro_PointerCoords(lr, &x, NULL) ? x : -0x8000;
                }
                case RETRO_DEVICE_ID_LIGHTGUN_SCREEN_Y: {
                    int16_t y = 0;
                    return SDL_Libretro_PointerCoords(lr, NULL, &y) ? y : -0x8000;
                }

                // The deprecated ids are relative, like the mouse.
                case RETRO_DEVICE_ID_LIGHTGUN_X:
                    return (int16_t)SDL_clamp(lr->core.inputMotionX, -32768.0f, 32767.0f);
                case RETRO_DEVICE_ID_LIGHTGUN_Y:
                    return (int16_t)SDL_clamp(lr->core.inputMotionY, -32768.0f, 32767.0f);
                case RETRO_DEVICE_ID_LIGHTGUN_IS_OFFSCREEN:
                    return SDL_Libretro_PointerCoords(lr, NULL, NULL) ? 0 : 1;

                // Buttons: mouse buttons drive trigger/reload/aux; keyboard maps
                // start/select and the d-pad.
                case RETRO_DEVICE_ID_LIGHTGUN_TRIGGER:
                    return (lr->core.inputMouseButtons & SDL_BUTTON_LMASK) ? 1 : 0;
                case RETRO_DEVICE_ID_LIGHTGUN_RELOAD: {
                    // Reload is conventionally an offscreen trigger pull, and is
                    // also exposed on the right mouse button.
                    SDL_MouseButtonFlags state = lr->core.inputMouseButtons;
                    if (state & SDL_BUTTON_RMASK) return 1;
                    if ((state & SDL_BUTTON_LMASK) && !SDL_Libretro_PointerCoords(lr, NULL, NULL)) return 1;
                    return 0;
                }
                case RETRO_DEVICE_ID_LIGHTGUN_AUX_A:
                    return (lr->core.inputMouseButtons & SDL_BUTTON_MMASK) ? 1 : 0;
                case RETRO_DEVICE_ID_LIGHTGUN_AUX_B:
                    return (lr->core.inputMouseButtons & SDL_BUTTON_X1MASK) ? 1 : 0;
                case RETRO_DEVICE_ID_LIGHTGUN_AUX_C:
                    return (lr->core.inputMouseButtons & SDL_BUTTON_X2MASK) ? 1 : 0;
                case RETRO_DEVICE_ID_LIGHTGUN_START:
                    return SDL_Libretro_IsKeyDown(SDL_SCANCODE_RETURN) ? 1 : 0;
                case RETRO_DEVICE_ID_LIGHTGUN_SELECT:
                    return SDL_Libretro_IsKeyDown(SDL_SCANCODE_RSHIFT) ? 1 : 0;
                case RETRO_DEVICE_ID_LIGHTGUN_DPAD_UP:
                    return SDL_Libretro_IsKeyDown(SDL_SCANCODE_UP) ? 1 : 0;
                case RETRO_DEVICE_ID_LIGHTGUN_DPAD_DOWN:
                    return SDL_Libretro_IsKeyDown(SDL_SCANCODE_DOWN) ? 1 : 0;
                case RETRO_DEVICE_ID_LIGHTGUN_DPAD_LEFT:
                    return SDL_Libretro_IsKeyDown(SDL_SCANCODE_LEFT) ? 1 : 0;
                case RETRO_DEVICE_ID_LIGHTGUN_DPAD_RIGHT:
                    return SDL_Libretro_IsKeyDown(SDL_SCANCODE_RIGHT) ? 1 : 0;
            }
            return 0;
        }

        default:
            return 0;
    }
}

/**
 * @internal
 * Open a gamepad and give it the first free port.
 *
 * Does nothing when the gamepad already has a port, so a repeated
 * SDL_EVENT_GAMEPAD_ADDED doesn't take a second one.
 */
static void SDL_Libretro_AddGamepad(SDL_Libretro* lr, SDL_JoystickID jid) {
    for (unsigned i = 0; i < SDL_LIBRETRO_MAX_USERS; i++) {
        if (lr->gamepads[i] && SDL_GetGamepadID(lr->gamepads[i]) == jid) return;
    }

    SDL_Gamepad* gp = SDL_OpenGamepad(jid);
    if (!gp) return;

    unsigned i = 0;
    for (; i < SDL_LIBRETRO_MAX_USERS; i++) {
        if (!lr->gamepads[i]) {
            lr->gamepads[i] = gp;
            const char* name = SDL_GetGamepadName(gp);
            if (i + 1 > lr->gamepadCount) lr->gamepadCount = i + 1;
            SDL_Log("[SDL_Libretro] Gamepad added: #%u %s", i + 1, name ? name : "");
            // The core may have enabled the port's sensors before this gamepad came.
            SDL_Libretro_UpdateSensor(lr, i, 0);
            SDL_Libretro_UpdateSensor(lr, i, 1);
            break;
        }
    }

    // Every port is taken, so don't keep the gamepad open.
    if (i == SDL_LIBRETRO_MAX_USERS) {
        const char* name = SDL_GetGamepadName(gp);
        SDL_Log("[SDL_Libretro] Gamepad ignored, no free port: %s", name ? name : "");
        SDL_CloseGamepad(gp);
    }
}

/**
 * @internal
 * Open the gamepads that are already connected.
 *
 * Their SDL_EVENT_GAMEPAD_ADDED may be gone by the time the context exists, or
 * never be forwarded to SDL_Libretro_HandleEvent(). Does nothing when the
 * gamepad subsystem isn't initialized.
 */
static void SDL_Libretro_ScanGamepads(SDL_Libretro* lr) {
    if (!SDL_WasInit(SDL_INIT_GAMEPAD)) return;

    int count = 0;
    SDL_JoystickID* ids = SDL_GetGamepads(&count);
    if (!ids) return;
    for (int i = 0; i < count; i++) {
        SDL_Libretro_AddGamepad(lr, ids[i]);
    }
    SDL_free(ids);
}

/**
 * Call this function within the SDL_PollEvent() loop to ensure libretro knows of important events.
 *
 * Tracks the mouse, opens and closes gamepads as they're connected, and
 * forwards keyboard events to cores that listen for them. Gamepads that were
 * already connected when the context was created are opened by
 * SDL_Libretro_Create(), as long as SDL_INIT_GAMEPAD was initialized first.
 *
 * @param lr the libretro context.
 * @param event the event to handle.
 */
void SDL_Libretro_HandleEvent(SDL_Libretro* lr, const SDL_Event* event) {
    if (!lr || !event) return;

    switch (event->type) {
        case SDL_EVENT_MOUSE_WHEEL: {
            // Accumulate wheel deltas; SDL_Libretro_InputPoll() snapshots and
            // clears them so each is reported for one frame.
            // A flipped wheel ("natural" scrolling) reports both axes inverted.
            float flip = (event->wheel.direction == SDL_MOUSEWHEEL_FLIPPED) ? -1.0f : 1.0f;
            lr->core.inputWheelAccumX += event->wheel.x * flip;
            lr->core.inputWheelAccumY += event->wheel.y * flip;
            break;
        }
        case SDL_EVENT_MOUSE_MOTION: {
            // Accumulate relative motion, which keeps flowing at the window
            // edges and in relative mouse mode; reported as MOUSE_X/Y.
            lr->core.inputMotionAccumX += event->motion.xrel;
            lr->core.inputMotionAccumY += event->motion.yrel;
            break;
        }
        case SDL_EVENT_GAMEPAD_ADDED: {
            SDL_Libretro_AddGamepad(lr, event->gdevice.which);
            break;
        }
        case SDL_EVENT_GAMEPAD_REMOVED: {
            SDL_JoystickID jid = event->gdevice.which;
            for (unsigned i = 0; i < SDL_LIBRETRO_MAX_USERS; i++) {
                if (lr->gamepads[i] && SDL_GetGamepadID(lr->gamepads[i]) == jid) {
                    const char* name = SDL_GetGamepadName(lr->gamepads[i]);
                    SDL_Log("[SDL_Libretro] Gamepad removed: #%u %s", i + 1, name ? name : "");
                    SDL_CloseGamepad(lr->gamepads[i]);
                    lr->gamepads[i] = NULL;
                    // Port 0 goes back to the device's own sensors.
                    SDL_Libretro_UpdateSensor(lr, i, 0);
                    SDL_Libretro_UpdateSensor(lr, i, 1);
                    // Recompute the gamepad count as the highest occupied port + 1.
                    lr->gamepadCount = 0;
                    for (unsigned j = 0; j < SDL_LIBRETRO_MAX_USERS; j++) {
                        if (lr->gamepads[j]) lr->gamepadCount = j + 1;
                    }
                    break;
                }
            }
            break;
        }
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP: {
            if (lr->core.keyboard_event) {
                bool down = (event->type == SDL_EVENT_KEY_DOWN);
                unsigned retrokey = SDL_Libretro_ScancodeToRetroKey(event->key.scancode);
                uint16_t modmask = SDL_Libretro_KeymodToRetroMod(event->key.mod);

                // Determine the character if one is available for the key event,
                // applying the modifiers so Shift+1 gives '!' rather than '1'.
                uint32_t character = 0;
                SDL_Keycode key = SDL_GetKeyFromScancode(event->key.scancode, event->key.mod, false);
                if (key >= 0x20 && key < 0x110000 &&
                    !(key & SDLK_SCANCODE_MASK)) {
                    character = (uint32_t)key;
                }

                lr->core.keyboard_event(down, retrokey, character, modmask);
            }
            break;
        }
        case SDL_EVENT_RENDER_DEVICE_RESET: {
            // The device reset invalidated every texture, so rebuild ours; the next frame fills it.
            if (lr->core.gameLoaded && lr->renderer && (!lr->window || event->render.windowID == SDL_GetWindowID(lr->window))) {
                SDL_Libretro_InitVideo(lr);
            }
            break;
        }
        default:
            break;
    }
}

/**
 * Assign a device type to a controller port.
 *
 * The device is passed to the core right away when one is loaded, and applied
 * again once a game finishes loading. Unloading the core resets every port
 * back to RETRO_DEVICE_JOYPAD.
 *
 * @param lr the libretro context.
 * @param port the controller port, at a max of SDL_LIBRETRO_MAX_USERS.
 * @param device the RETRO_DEVICE_* type, or a subclass from RETRO_DEVICE_SUBCLASS(), such as one reported by the core's controller info.
 * @returns true on success, false on an invalid context or port.
 *
 * @see SDL_Libretro_GetPortDevice()
 */
bool SDL_Libretro_SetPortDevice(SDL_Libretro* lr, unsigned port, unsigned device) {
    if (!lr || port >= SDL_LIBRETRO_MAX_USERS) return false;
    lr->core.portDeviceMap[port] = device;
    if (SDL_Libretro_IsCoreReady(lr)) {
        lr->core.symbols.retro_set_controller_port_device(port, device);
    }
    return true;
}

/**
 * Get the device type assigned to a controller port.
 *
 * Returns the RETRO_DEVICE_* type last set via SDL_Libretro_SetPortDevice().
 * Ports default to RETRO_DEVICE_JOYPAD, per libretro convention, until a
 * device is explicitly assigned. Invalid arguments return RETRO_DEVICE_NONE.
 *
 * @param lr the libretro context.
 * @param port the controller port, at a max of SDL_LIBRETRO_MAX_USERS.
 * @returns the assigned RETRO_DEVICE_* type, or RETRO_DEVICE_NONE on invalid arguments.
 *
 * @see SDL_LIBRETRO_MAX_USERS
 */
unsigned SDL_Libretro_GetPortDevice(const SDL_Libretro* lr, unsigned port) {
    if (!lr || port >= SDL_LIBRETRO_MAX_USERS) return RETRO_DEVICE_NONE;
    return lr->core.portDeviceMap[port];
}

/**
 * Maps a keyboard key to a RETRO_DEVICE_ID_JOYPAD_* button for Player 1
 * (controller port 0).
 *
 * The key works alongside any gamepad on that port. Invalid arguments are ignored.
 *
 * @param lr the libretro context.
 * @param retroButton the RETRO_DEVICE_ID_JOYPAD_* button to rebind, from RETRO_DEVICE_ID_JOYPAD_B to RETRO_DEVICE_ID_JOYPAD_R3.
 * @param scancode the physical key that presses it, or SDL_SCANCODE_UNKNOWN to unbind the button.
 *
 * @see SDL_Libretro_SetGamepadMapping()
 */
void SDL_Libretro_SetKeyboardMapping(SDL_Libretro* lr, int retroButton, SDL_Scancode scancode) {
    if (!lr || retroButton < 0 || retroButton > RETRO_DEVICE_ID_JOYPAD_R3) return;
    lr->keyboardPlayer1[retroButton] = scancode;
}

/**
 * Maps an SDL gamepad button to a RETRO_DEVICE_ID_JOYPAD_* button on the
 * given controller port. The L2/R2 trigger axes keep working alongside any
 * button bound to them.
 *
 * @param lr the libretro context.
 * @param port the controller port, at a max of SDL_LIBRETRO_MAX_USERS.
 * @param retroButton the RETRO_DEVICE_ID_JOYPAD_* button to rebind.
 * @param button the SDL button that presses it.
 */
void SDL_Libretro_SetGamepadMapping(SDL_Libretro* lr, unsigned port, int retroButton, SDL_GamepadButton button) {
    if (!lr || port >= SDL_LIBRETRO_MAX_USERS ||
        retroButton < 0 || retroButton > RETRO_DEVICE_ID_JOYPAD_R3) {
        return;
    }
    lr->gamepadButtons[port][retroButton] = button;
}

/**
 * Selects which analog stick, if any, also registers D-Pad presses on the
 * given controller port, alongside the physical D-Pad.
 *
 * @param lr the libretro context.
 * @param port the controller port, at a max of SDL_LIBRETRO_MAX_USERS.
 * @param stick the stick that drives the D-Pad, or
 *              SDL_LIBRETRO_ANALOG_TO_DIGITAL_NONE for the D-Pad alone.
 *
 * @see SDL_Libretro_GetAnalogToDigital()
 */
void SDL_Libretro_SetAnalogToDigital(SDL_Libretro* lr, unsigned port, SDL_LibretroAnalogToDigital stick) {
    if (!lr || port >= SDL_LIBRETRO_MAX_USERS ||
        (int)stick < 0 || (int)stick >= SDL_LIBRETRO_ANALOG_TO_DIGITAL_COUNT) {
        return;
    }
    lr->analogToDigital[port] = stick;
}

/**
 * Get the analog stick that also registers D-Pad presses on a controller
 * port. Invalid arguments return SDL_LIBRETRO_ANALOG_TO_DIGITAL_NONE.
 *
 * @param lr the libretro context.
 * @param port the controller port, at a max of SDL_LIBRETRO_MAX_USERS.
 * @returns the stick that drives the D-Pad, or SDL_LIBRETRO_ANALOG_TO_DIGITAL_NONE.
 *
 * @see SDL_Libretro_SetAnalogToDigital()
 */
SDL_LibretroAnalogToDigital SDL_Libretro_GetAnalogToDigital(const SDL_Libretro* lr, unsigned port) {
    if (!lr || port >= SDL_LIBRETRO_MAX_USERS) return SDL_LIBRETRO_ANALOG_TO_DIGITAL_NONE;
    return lr->analogToDigital[port];
}

/**
 * Selects the one controller port that the mouse drives. Only this port
 * answers RETRO_DEVICE_MOUSE, RETRO_DEVICE_POINTER and RETRO_DEVICE_LIGHTGUN,
 * so a single mouse doesn't act as every player at once. Defaults to port 0.
 *
 * @param lr the libretro context.
 * @param port the controller port, at a max of SDL_LIBRETRO_MAX_USERS.
 *
 * @see SDL_Libretro_GetMousePort()
 */
void SDL_Libretro_SetMousePort(SDL_Libretro* lr, unsigned port) {
    if (!lr || port >= SDL_LIBRETRO_MAX_USERS) return;
    lr->mousePort = port;
}

/**
 * Get the controller port that the mouse drives. NULL returns port 0.
 *
 * @param lr the libretro context.
 * @returns the controller port the mouse drives.
 *
 * @see SDL_Libretro_SetMousePort()
 */
unsigned SDL_Libretro_GetMousePort(const SDL_Libretro* lr) {
    return lr ? lr->mousePort : 0;
}

/**
 * Press or release a joypad button from code, such as from an on-screen
 * touch control.
 *
 * The button stays held until released with `pressed` set to false, and works
 * alongside the keyboard and gamepad. All virtual buttons are released when
 * the core is unloaded. Invalid arguments are ignored.
 *
 * @param lr the libretro context.
 * @param port the controller port, at a max of SDL_LIBRETRO_MAX_USERS.
 * @param button the RETRO_DEVICE_ID_JOYPAD_* button, below SDL_LIBRETRO_MAX_JOYPAD_BUTTONS.
 * @param pressed true to hold the button down, false to release it.
 */
void SDL_Libretro_SetVirtualButton(SDL_Libretro* lr, unsigned port, int button, bool pressed) {
    if (!lr || port >= SDL_LIBRETRO_MAX_USERS ||
        button < 0 || button >= SDL_LIBRETRO_MAX_JOYPAD_BUTTONS) {
        return;
    }
    lr->core.virtualJoypadState[port][button] = pressed;
}

// Input Descriptors

/**
 * Retrieve the number of input descriptors provided by a Libretro core.
 *
 * @param lr the libretro context.
 * @returns the number of descriptors, or 0 if the core is not ready or provided none.
 *
 * @see SDL_Libretro_GetInputDescriptor()
 */
unsigned SDL_Libretro_GetInputDescriptorCount(const SDL_Libretro* lr) {
    return SDL_Libretro_IsCoreReady(lr) ? lr->core.inputDescriptorsCount : 0;
}

/**
 * Retrieve an input descriptor by index.
 *
 * This function can be used to enumerate all available input descriptors by calling it with incrementing index values starting at 0 until no descriptor is returned or an error is indicated.
 *
 * @param lr The libretro context.
 * @param[in] index Zero-based index of the input descriptor to retrieve. The value should start at 0 and be incremented to enumerate successive descriptors.
 * @param[out] port Zero-based port number to query (e.g., controller port).
 * @param[out] device Device identifier within the port (if applicable).
 * @param[out] id The ID of the descriptor.
 * @param[out] description The description of the input device.
 *
 * @return true when a descriptor was written, or false when the core is not
 *         ready or index is out of range.
 *
 * @note The @p description string is owned by the libretro context; do not
 *       modify or free it. It stays valid until the core sets new descriptors
 *       or is unloaded.
 *
 * @see retro_input_descriptor
 */
bool SDL_Libretro_GetInputDescriptor(const SDL_Libretro* lr, unsigned index, unsigned* port, unsigned* device, unsigned* id, const char** description) {
    if (!SDL_Libretro_IsCoreReady(lr) || index >= lr->core.inputDescriptorsCount) return false;
    const struct retro_input_descriptor* d = &lr->core.inputDescriptors[index];
    if (port) *port = d->port;
    if (device) *device = d->device;
    if (id) *id = d->id;
    if (description) *description = d->description;
    return true;
}

// Sensors

static SDL_Sensor* SDL_Libretro_OpenSensorByType(SDL_SensorType type) {
    int count = 0;
    SDL_SensorID* sensors = SDL_GetSensors(&count);
    if (!sensors) return NULL;
    SDL_Sensor* result = NULL;
    for (int i = 0; i < count; i++) {
        if (SDL_GetSensorTypeForID(sensors[i]) == type) {
            result = SDL_OpenSensor(sensors[i]);
            break;
        }
    }
    SDL_free(sensors);
    return result;
}

/**
 * @internal
 * Turn on a sensor the core asked for: the port's own gamepad when it has one,
 * otherwise the device's sensor on port 0. A single device can't be every
 * player at once, so the other ports only get their gamepad's.
 *
 * @param index 0 for the accelerometer, 1 for the gyroscope.
 * @returns true when the core asked for the sensor and there is one to read.
 */
static bool SDL_Libretro_UpdateSensor(SDL_Libretro* lr, unsigned port, int index) {
    SDL_SensorType type = index == 0 ? SDL_SENSOR_ACCEL : SDL_SENSOR_GYRO;
    bool requested = lr->core.sensorRequested[port][index];
    bool onGamepad = requested && lr->gamepads[port] &&
        SDL_GamepadHasSensor(lr->gamepads[port], type) &&
        SDL_SetGamepadSensorEnabled(lr->gamepads[port], type, true);
    if (port != 0) return onGamepad;

    if (!requested || onGamepad) {
        if (lr->core.deviceSensors[index]) {
            SDL_CloseSensor(lr->core.deviceSensors[index]);
            lr->core.deviceSensors[index] = NULL;
        }
    }
    else if (!lr->core.deviceSensors[index]) {
        lr->core.deviceSensors[index] = SDL_Libretro_OpenSensorByType(type);
    }
    return onGamepad || lr->core.deviceSensors[index] != NULL;
}

/**
 * @internal
 * Turn off a sensor the core asked for. One it never asked for is left alone,
 * as the application may be using it.
 */
static void SDL_Libretro_DisableSensor(SDL_Libretro* lr, unsigned port, int index) {
    if (!lr->core.sensorRequested[port][index]) return;
    lr->core.sensorRequested[port][index] = false;
    if (lr->gamepads[port]) {
        SDL_SetGamepadSensorEnabled(lr->gamepads[port], index == 0 ? SDL_SENSOR_ACCEL : SDL_SENSOR_GYRO, false);
    }
    SDL_Libretro_UpdateSensor(lr, port, index);
}

static bool SDL_Libretro_SetSensorState(unsigned port, enum retro_sensor_action action, unsigned rate) {
    SDL_Libretro* lr = SDL_Libretro_active;
    if (!lr || port >= SDL_LIBRETRO_MAX_USERS) return false;
    (void)rate;

    switch (action) {
        case RETRO_SENSOR_ACCELEROMETER_ENABLE:
        case RETRO_SENSOR_GYROSCOPE_ENABLE: {
            // Remembered even when there is no sensor yet, for a gamepad that comes later.
            int index = action == RETRO_SENSOR_ACCELEROMETER_ENABLE ? 0 : 1;
            lr->core.sensorRequested[port][index] = true;
            return SDL_Libretro_UpdateSensor(lr, port, index);
        }
        case RETRO_SENSOR_ACCELEROMETER_DISABLE:
            SDL_Libretro_DisableSensor(lr, port, 0);
            return true;
        case RETRO_SENSOR_GYROSCOPE_DISABLE:
            SDL_Libretro_DisableSensor(lr, port, 1);
            return true;
        // SDL3 does not currently support luminance sensors.
        // case RETRO_SENSOR_ILLUMINANCE_ENABLE:
        // case RETRO_SENSOR_ILLUMINANCE_DISABLE:
        default:
            return false;
    }
}

static float SDL_Libretro_GetSensorInput(unsigned port, unsigned id) {
    SDL_Libretro* lr = SDL_Libretro_active;
    // Luminance: SDL3 does not currently support luminance sensors.
    if (!lr || port >= SDL_LIBRETRO_MAX_USERS || id > RETRO_SENSOR_GYROSCOPE_Z) return 0.0f;

    // The accelerometer's X, Y and Z ids come first, then the gyroscope's.
    int index = id < RETRO_SENSOR_GYROSCOPE_X ? 0 : 1;
    unsigned axis = id % 3;
    if (!lr->core.sensorRequested[port][index]) return 0.0f;

    SDL_SensorType type = index == 0 ? SDL_SENSOR_ACCEL : SDL_SENSOR_GYRO;
    float data[3];
    float value;
    if (port == 0 && lr->core.deviceSensors[index]) {
        // Only open while port 0's gamepad has no such sensor.
        if (!SDL_GetSensorData(lr->core.deviceSensors[index], data, 3)) return 0.0f;
        value = data[axis];
    }
    else if (lr->gamepads[port] && SDL_GetGamepadSensorData(lr->gamepads[port], type, data, 3)) {
        // SDL's gamepad Y points up out of the pad's face and Z at the player,
        // while libretro's Z is the one out of the face. Cores expect the
        // signs RetroArch gives them, so match those.
        const float remapped[3] = { data[0], index == 0 ? data[2] : -data[2], data[1] };
        value = remapped[axis];
    }
    else {
        return 0.0f;
    }

    // libretro's accelerometer is in g, SDL's in m/s^2. Both gyroscopes are in rad/s.
    return index == 0 ? value / SDL_STANDARD_GRAVITY : value;
}

static void SDL_Libretro_CloseSensors(SDL_Libretro* lr) {
    if (!lr) return;

    for (unsigned i = 0; i < SDL_LIBRETRO_MAX_USERS; i++) {
        SDL_Libretro_DisableSensor(lr, i, 0);
        SDL_Libretro_DisableSensor(lr, i, 1);
    }
}

#endif /* SDL_LIBRETRO_INPUT_IMPL_ONCE */
