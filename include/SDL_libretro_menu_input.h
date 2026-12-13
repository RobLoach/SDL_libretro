/**
 * SDL_libretro - menu controls and hotkeys
 *
 * The Controls pages, keyboard and gamepad remapping, and the menu hotkeys
 * and their settings. Included by SDL_libretro_menu.h.
 *
 * @file SDL_libretro_menu_input.h
 */

#if defined(SDL_LIBRETRO_MENU_IMPL_ONCE) && !defined(SDL_LIBRETRO_MENU_INPUT_IMPL_ONCE)
#define SDL_LIBRETRO_MENU_INPUT_IMPL_ONCE

/**
 * @internal
 * The NK_CONSOLE_KEY_* rune for an SDL scancode, to show the current binding
 * in a key-capture widget. NK_CONSOLE_KEY_NONE when the key has no rune; it
 * can still be rebound, just not displayed.
 */
static nk_rune SDL_Libretro_MenuRuneFromScancode(SDL_Scancode scancode) {
    for (size_t i = 0; i < SDL_arraysize(SDL_Libretro_MenuKeyRunes); i++) {
        if (SDL_Libretro_MenuKeyRunes[i].scancode == scancode) {
            return SDL_Libretro_MenuKeyRunes[i].rune;
        }
    }
    SDL_Keycode key = SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, false);
    if (key >= 32 && key < 127) {
        return (nk_rune)key;
    }
    return NK_CONSOLE_KEY_NONE;
}

/**
 * @internal
 * The SDL scancode for a captured NK_CONSOLE_KEY_* rune, or
 * SDL_SCANCODE_UNKNOWN when it has no equivalent.
 */
static SDL_Scancode SDL_Libretro_MenuScancodeFromRune(nk_rune rune) {
    for (size_t i = 0; i < SDL_arraysize(SDL_Libretro_MenuKeyRunes); i++) {
        if (SDL_Libretro_MenuKeyRunes[i].rune == rune) {
            return SDL_Libretro_MenuKeyRunes[i].scancode;
        }
    }
    if (rune >= 'A' && rune <= 'Z') {
        rune += 'a' - 'A';
    }
    if (rune >= 32 && rune < 127) {
        return SDL_GetScancodeFromKey((SDL_Keycode)rune, NULL);
    }
    return SDL_SCANCODE_UNKNOWN;
}

/**
 * @internal
 * Refresh the Keyboard page's captured runes from the live mapping.
 */
static void SDL_Libretro_MenuSyncKeyBinds(SDL_LibretroMenu* menu) {
    for (int i = 0; i < SDL_LIBRETRO_MAX_JOYPAD_BUTTONS; i++) {
        menu->keyBinds[i].rune = SDL_Libretro_MenuRuneFromScancode(menu->lr->keyboardPlayer1[i]);
    }
}

/**
 * @internal
 * Apply a captured key to the player 1 keyboard mapping. Captures without an
 * SDL equivalent (including a timed-out prompt) revert to the current
 * binding.
 */
static void SDL_Libretro_MenuKeyBindChanged(nk_console* widget, void* user_data) {
    (void)widget;
    SDL_LibretroMenuKeyBind* bind = (SDL_LibretroMenuKeyBind*)user_data;
    SDL_LibretroMenu* menu = bind->menu;
    SDL_Scancode scancode = SDL_Libretro_MenuScancodeFromRune(bind->rune);
    if (scancode == SDL_SCANCODE_UNKNOWN) {
        bind->rune = SDL_Libretro_MenuRuneFromScancode(menu->lr->keyboardPlayer1[bind->button]);
        return;
    }
    SDL_Libretro_SetKeyboardMapping(menu->lr, bind->button, scancode);
    menu->settingsDirty = true;
}

/**
 * @internal
 * The nk_gamepad button whose SDL equivalent is the given button, for
 * showing the current binding in a capture widget. NK_GAMEPAD_BUTTON_INVALID
 * when nk_gamepad has no equivalent (e.g. the trigger paddle defaults).
 */
static enum nk_gamepad_button SDL_Libretro_MenuNkButtonFromSDL(SDL_GamepadButton button) {
    // The nk_gamepad buttons without an SDL equivalent would match INVALID.
    if (button == SDL_GAMEPAD_BUTTON_INVALID) {
        return NK_GAMEPAD_BUTTON_INVALID;
    }
    for (int i = NK_GAMEPAD_BUTTON_FIRST; i <= NK_GAMEPAD_BUTTON_R3; i++) {
        if (nk_gamepad_sdl3_map_button(i) == button) {
            return (enum nk_gamepad_button)i;
        }
    }
    return NK_GAMEPAD_BUTTON_INVALID;
}

/**
 * @internal
 * Refresh every Gamepad page's captured buttons and analog-to-digital
 * choices from the live per-port state.
 */
static void SDL_Libretro_MenuSyncPadBinds(SDL_LibretroMenu* menu) {
    for (unsigned port = 0; port < SDL_LIBRETRO_MAX_USERS; port++) {
        SDL_LibretroMenuPadPort* padPort = &menu->padPorts[port];
        padPort->analogIndex = (int)menu->lr->analogToDigital[port];
        for (int i = 0; i < SDL_LIBRETRO_MAX_JOYPAD_BUTTONS; i++) {
            padPort->binds[i].captured = SDL_Libretro_MenuNkButtonFromSDL(menu->lr->gamepadButtons[port][i]);
        }
    }
}

/**
 * @internal
 * Apply a captured gamepad button to its port's mapping; captures without an
 * SDL equivalent (including a timed-out prompt) revert to the current
 * binding.
 */
static void SDL_Libretro_MenuPadBindChanged(nk_console* widget, void* user_data) {
    (void)widget;
    SDL_LibretroMenuPadBind* bind = (SDL_LibretroMenuPadBind*)user_data;
    SDL_LibretroMenu* menu = bind->menu;
    SDL_GamepadButton button = nk_gamepad_sdl3_map_button((int)bind->captured);
    if (button == SDL_GAMEPAD_BUTTON_INVALID) {
        bind->captured = SDL_Libretro_MenuNkButtonFromSDL(menu->lr->gamepadButtons[bind->port][bind->button]);
        return;
    }
    SDL_Libretro_SetGamepadMapping(menu->lr, bind->port, bind->button, button);
    menu->settingsDirty = true;
}

/**
 * @internal
 * Apply the Analog to Digital combobox choice to its port.
 */
static void SDL_Libretro_MenuAnalogToDigitalChanged(nk_console* widget, void* user_data) {
    (void)widget;
    SDL_LibretroMenuPadPort* padPort = (SDL_LibretroMenuPadPort*)user_data;
    SDL_Libretro_SetAnalogToDigital(padPort->menu->lr, padPort->port, (SDL_LibretroAnalogToDigital)padPort->analogIndex);
    padPort->menu->settingsDirty = true;
}

/**
 * @internal
 * Populate the "Gamepad" submenu with one page per player, titled with the
 * connected gamepad's name, holding that port's button bindings and its
 * Analog to Digital stick choice. Rebuilt when the menu opens so the names
 * stay current.
 */
static void SDL_Libretro_MenuBuildGamepads(SDL_LibretroMenu* menu) {
    if (menu->gamepadButton == NULL) {
        return;
    }
    SDL_Libretro* lr = menu->lr;

    SDL_Libretro_MenuGuardActiveParent(menu, menu->gamepadButton);
    nk_console_free_children(menu->gamepadButton);

    SDL_Libretro_MenuSyncPadBinds(menu);
    for (unsigned port = 0; port < SDL_LIBRETRO_MAX_USERS; port++) {
        SDL_LibretroMenuPadPort* padPort = &menu->padPorts[port];
        padPort->menu = menu;
        padPort->port = port;

        const char* name = lr->gamepads[port] != NULL ? SDL_GetGamepadName(lr->gamepads[port]) : NULL;
        SDL_snprintf(padPort->label, sizeof(padPort->label), "%u. %s", port + 1, name != NULL ? name : "No Gamepad");
        nk_console* player = SDL_Libretro_MenuAddSubmenu(menu->gamepadButton, padPort->label, NK_SYMBOL_TRIANGLE_RIGHT);
        nk_console_set_tooltip(player, "Gamepad buttons for this player's retro controller; the triggers stay analog");

        nk_console_set_tooltip(
            SDL_Libretro_MenuOnChanged(nk_console_combobox(player, "Analog to Digital", "None|Left|Right", '|', &padPort->analogIndex), &SDL_Libretro_MenuAnalogToDigitalChanged, padPort),
            "The chosen analog stick also presses the D-Pad directions");

        for (int i = 0; i < SDL_LIBRETRO_MAX_JOYPAD_BUTTONS; i++) {
            padPort->binds[i].menu = menu;
            padPort->binds[i].port = port;
            padPort->binds[i].button = i;
            SDL_Libretro_MenuOnChanged(
                nk_console_input_gamepad(player, SDL_Libretro_JoypadButtonNames[i], -1, NULL, &padPort->binds[i].captured),
                &SDL_Libretro_MenuPadBindChanged,
                &padPort->binds[i]);
        }
        SDL_Libretro_MenuAddBackButton(player);
    }
    SDL_Libretro_MenuAddBackButton(menu->gamepadButton);
}

/**
 * @internal
 * Each hotkey's Hot Keys page label, config key suffix (hotkey_<id>) and
 * default bindings, in SDL_LibretroMenuHotkey order. The default keys are
 * the ones the SDL_libretro app used before they could be rebound.
 */
static const struct {
    const char* name;
    const char* id;
    SDL_Keycode key;
    enum nk_gamepad_button gamepad;
} SDL_Libretro_MenuHotkeyInfo[] = {
    {"Menu", "menu", SDL_LIBRETRO_MENU_TOGGLE_KEY, NK_GAMEPAD_BUTTON_GUIDE},
    {"Fast Forward", "fastforward", SDLK_SPACE, NK_GAMEPAD_BUTTON_INVALID},
    {"Slow Motion", "slowmotion", SDLK_TAB, NK_GAMEPAD_BUTTON_INVALID},
    {"Rewind", "rewind", SDLK_BACKSPACE, NK_GAMEPAD_BUTTON_INVALID},
    {"Save State", "savestate", SDLK_F2, NK_GAMEPAD_BUTTON_INVALID},
    {"Load State", "loadstate", SDLK_F4, NK_GAMEPAD_BUTTON_INVALID},
    {"Screenshot", "screenshot", SDLK_F12, NK_GAMEPAD_BUTTON_INVALID},
    {"Volume Up", "volumeup", SDLK_EQUALS, NK_GAMEPAD_BUTTON_INVALID},
    {"Volume Down", "volumedown", SDLK_MINUS, NK_GAMEPAD_BUTTON_INVALID},
    {"Mute", "mute", SDLK_UNKNOWN, NK_GAMEPAD_BUTTON_INVALID},
    {"Fullscreen", "fullscreen", SDLK_F11, NK_GAMEPAD_BUTTON_INVALID},
    {"Reset", "reset", SDLK_UNKNOWN, NK_GAMEPAD_BUTTON_INVALID},
    {"Quit", "quit", SDLK_UNKNOWN, NK_GAMEPAD_BUTTON_INVALID},
};
SDL_COMPILE_TIME_ASSERT(SDL_Libretro_MenuHotkeyInfo, SDL_arraysize(SDL_Libretro_MenuHotkeyInfo) == SDL_LIBRETRO_MENU_HOTKEY_COUNT);

/**
 * @internal
 * Whether a hotkey exists on this platform. The web build has nothing to quit
 * to, so like the Quit menu entry, its Quit hotkey is left out.
 */
static bool SDL_Libretro_MenuHotkeyAvailable(int hotkey) {
#ifdef __EMSCRIPTEN__
    return hotkey != SDL_LIBRETRO_MENU_HOTKEY_QUIT;
#else
    (void)hotkey;
    return true;
#endif
}

/**
 * @internal
 * Ask the application to quit, for the Quit menu entry and hotkey.
 */
static void SDL_Libretro_MenuRequestQuit(void) {
    SDL_Event quit;
    SDL_zero(quit);
    quit.type = SDL_EVENT_QUIT;
    quit.quit.timestamp = SDL_GetTicksNS();
    SDL_PushEvent(&quit);
}

/**
 * @internal
 * Whether the menu itself uses a key to move around, confirm or go back. The
 * Menu hotkey stays live while the menu is open, so it can't take these.
 */
static bool SDL_Libretro_MenuIsNavigationKey(SDL_Keycode key) {
    switch (key) {
        case SDLK_UP:
        case SDLK_DOWN:
        case SDLK_LEFT:
        case SDLK_RIGHT:
        case SDLK_RETURN:
        case SDLK_KP_ENTER:
        case SDLK_ESCAPE:
            return true;
        default:
            return false;
    }
}

/**
 * @internal
 * A key as hotkeys compare it: letters lower case, so Shift doesn't matter.
 */
static SDL_Keycode SDL_Libretro_MenuNormalizeKey(SDL_Keycode key) {
    return (key >= 'A' && key <= 'Z') ? key + ('a' - 'A') : key;
}

/**
 * @internal
 * The NK_CONSOLE_KEY_* rune showing a hotkey's key in its capture widget.
 * Character keycodes are their character; NK_CONSOLE_KEY_NONE when the key
 * has no rune, which can still be bound, just not displayed.
 */
static nk_rune SDL_Libretro_MenuRuneFromKeycode(SDL_Keycode key) {
    if (key == SDLK_UNKNOWN) {
        return NK_CONSOLE_KEY_NONE;
    }
    if ((key & SDLK_SCANCODE_MASK) == 0) {
        return (nk_rune)key;
    }
    SDL_Scancode scancode = (SDL_Scancode)(key & ~SDLK_SCANCODE_MASK);
    for (size_t i = 0; i < SDL_arraysize(SDL_Libretro_MenuKeyRunes); i++) {
        if (SDL_Libretro_MenuKeyRunes[i].scancode == scancode) {
            return SDL_Libretro_MenuKeyRunes[i].rune;
        }
    }
    return NK_CONSOLE_KEY_NONE;
}

/**
 * @internal
 * The SDL keycode for a captured NK_CONSOLE_KEY_* rune, or SDLK_UNKNOWN when
 * it has no equivalent.
 */
static SDL_Keycode SDL_Libretro_MenuKeycodeFromRune(nk_rune rune) {
    if (rune == NK_CONSOLE_KEY_NONE) {
        return SDLK_UNKNOWN;
    }
    if (rune < NK_CONSOLE_KEY_SPECIAL) {
        return SDL_Libretro_MenuNormalizeKey((SDL_Keycode)rune);
    }
    for (size_t i = 0; i < SDL_arraysize(SDL_Libretro_MenuKeyRunes); i++) {
        if (SDL_Libretro_MenuKeyRunes[i].rune == rune) {
            return SDL_SCANCODE_TO_KEYCODE(SDL_Libretro_MenuKeyRunes[i].scancode);
        }
    }
    return SDLK_UNKNOWN;
}

/**
 * @internal
 * Restore every hotkey's default bindings.
 */
static void SDL_Libretro_MenuResetHotkeys(SDL_LibretroMenu* menu) {
    for (int i = 0; i < SDL_LIBRETRO_MENU_HOTKEY_COUNT; i++) {
        SDL_LibretroMenuHotkeyBind* bind = &menu->hotkeys[i];
        bind->menu = menu;
        bind->hotkey = (SDL_LibretroMenuHotkey)i;
        bind->key = SDL_Libretro_MenuHotkeyInfo[i].key;
        bind->gamepad = SDL_Libretro_MenuHotkeyInfo[i].gamepad;
    }
}

/**
 * @internal
 * Refresh the Hot Keys page's captured values from the bindings.
 */
static void SDL_Libretro_MenuSyncHotkeyBinds(SDL_LibretroMenu* menu) {
    for (int i = 0; i < SDL_LIBRETRO_MENU_HOTKEY_COUNT; i++) {
        menu->hotkeys[i].rune = SDL_Libretro_MenuRuneFromKeycode(menu->hotkeys[i].key);
        menu->hotkeys[i].captured = menu->hotkeys[i].gamepad;
    }
}

/**
 * @internal
 * Bind a key (isKey) or gamepad button to a hotkey, or unbind it with
 * SDLK_UNKNOWN or NK_GAMEPAD_BUTTON_INVALID. Any other hotkey on the same key
 * or button is unbound, like raylib-libretro's LibretroMenuHotkeyChanged(),
 * with a message in the menu when notify is set and that leaves the other
 * hotkey with no binding at all. A change that would leave
 * the Menu hotkey with neither a key nor a button is refused, so the menu
 * stays reachable.
 *
 * @returns true when the binding changed.
 */
static bool SDL_Libretro_MenuAssignHotkey(SDL_LibretroMenu* menu, SDL_LibretroMenuHotkey hotkey, bool isKey, SDL_Keycode key, enum nk_gamepad_button gamepad, bool notify) {
    SDL_LibretroMenuHotkeyBind* binds = menu->hotkeys;

    // Where the Menu hotkey ends up, to refuse stranding the menu.
    SDL_LibretroMenuHotkeyBind* menuBind = &binds[SDL_LIBRETRO_MENU_HOTKEY_MENU];
    bool menuHasKey = menuBind->key != SDLK_UNKNOWN;
    bool menuHasButton = menuBind->gamepad != NK_GAMEPAD_BUTTON_INVALID;
    if (hotkey == SDL_LIBRETRO_MENU_HOTKEY_MENU) {
        menuHasKey = isKey ? key != SDLK_UNKNOWN : menuHasKey;
        menuHasButton = isKey ? menuHasButton : gamepad != NK_GAMEPAD_BUTTON_INVALID;
    }
    else if (isKey && key != SDLK_UNKNOWN && menuBind->key == key) {
        menuHasKey = false;
    }
    else if (!isKey && gamepad != NK_GAMEPAD_BUTTON_INVALID && menuBind->gamepad == gamepad) {
        menuHasButton = false;
    }
    if (!menuHasKey && !menuHasButton) {
        if (notify) {
            nk_console_show_message(menu->console, "The menu needs a key or button");
        }
        SDL_Libretro_MenuSyncHotkeyBinds(menu);
        return SDL_SetError("The Menu hotkey needs a key or button");
    }

    for (int i = 0; i < SDL_LIBRETRO_MENU_HOTKEY_COUNT; i++) {
        bool conflict = i != (int)hotkey &&
                        (isKey ? (key != SDLK_UNKNOWN && binds[i].key == key)
                               : (gamepad != NK_GAMEPAD_BUTTON_INVALID && binds[i].gamepad == gamepad));
        if (!conflict) {
            continue;
        }
        if (isKey) {
            binds[i].key = SDLK_UNKNOWN;
        }
        else {
            binds[i].gamepad = NK_GAMEPAD_BUTTON_INVALID;
        }
        // Only a hotkey left with neither a key nor a button is unbound.
        if (notify && binds[i].key == SDLK_UNKNOWN && binds[i].gamepad == NK_GAMEPAD_BUTTON_INVALID) {
            char message[64];
            SDL_snprintf(message, sizeof(message), "%s has been unbound", SDL_Libretro_MenuHotkeyInfo[i].name);
            nk_console_show_message(menu->console, message);
        }
    }

    if (isKey) {
        binds[hotkey].key = key;
    }
    else {
        binds[hotkey].gamepad = gamepad;
    }
    SDL_Libretro_MenuSyncHotkeyBinds(menu);
    menu->settingsDirty = true;
    return true;
}

/**
 * @internal
 * Apply a hotkey's captured key. An empty capture (a timed-out prompt)
 * unbinds it; a key without an SDL equivalent reverts, and so does a key the
 * menu navigates with when it's captured for the Menu hotkey.
 *
 * A character key is captured while it's still down, so the key is noted for
 * SDL_Libretro_HandleMenuEvent() to keep its release from running the hotkey
 * it was just bound to.
 */
static void SDL_Libretro_MenuHotkeyKeyChanged(nk_console* widget, void* user_data) {
    (void)widget;
    SDL_LibretroMenuHotkeyBind* bind = (SDL_LibretroMenuHotkeyBind*)user_data;
    SDL_Keycode key = SDL_Libretro_MenuKeycodeFromRune(bind->rune);
    if (key == SDLK_UNKNOWN && bind->rune != NK_CONSOLE_KEY_NONE) {
        SDL_Libretro_MenuSyncHotkeyBinds(bind->menu);
        return;
    }
    bind->menu->capturedKey = key;
    if (bind->hotkey == SDL_LIBRETRO_MENU_HOTKEY_MENU && SDL_Libretro_MenuIsNavigationKey(key)) {
        nk_console_show_message(bind->menu->console, "The menu uses that key to navigate");
        SDL_Libretro_MenuSyncHotkeyBinds(bind->menu);
        return;
    }
    SDL_Libretro_MenuAssignHotkey(bind->menu, bind->hotkey, true, key, NK_GAMEPAD_BUTTON_INVALID, true);
}

/**
 * @internal
 * Apply a hotkey's captured gamepad button. An empty capture (a timed-out
 * prompt) unbinds it; a button without an SDL equivalent reverts.
 */
static void SDL_Libretro_MenuHotkeyButtonChanged(nk_console* widget, void* user_data) {
    (void)widget;
    SDL_LibretroMenuHotkeyBind* bind = (SDL_LibretroMenuHotkeyBind*)user_data;
    if (bind->captured != NK_GAMEPAD_BUTTON_INVALID && nk_gamepad_sdl3_map_button((int)bind->captured) == SDL_GAMEPAD_BUTTON_INVALID) {
        SDL_Libretro_MenuSyncHotkeyBinds(bind->menu);
        return;
    }
    SDL_Libretro_MenuAssignHotkey(bind->menu, bind->hotkey, false, SDLK_UNKNOWN, bind->captured, true);
}

/**
 * @internal
 * A capture prompt that times out clears its value without a CHANGED event,
 * so apply any capture widget that no longer matches its binding.
 */
static void SDL_Libretro_MenuApplyHotkeyTimeouts(SDL_LibretroMenu* menu) {
    for (int i = 0; i < SDL_LIBRETRO_MENU_HOTKEY_COUNT; i++) {
        SDL_LibretroMenuHotkeyBind* bind = &menu->hotkeys[i];
        if (bind->rune != SDL_Libretro_MenuRuneFromKeycode(bind->key)) {
            SDL_Libretro_MenuHotkeyKeyChanged(NULL, bind);
        }
        else if (bind->captured != bind->gamepad) {
            SDL_Libretro_MenuHotkeyButtonChanged(NULL, bind);
        }
    }
}

/**
 * @internal
 * Disable the Hot Keys page's Keyboard and Gamepad submenus while the
 * hotkeys are disabled.
 */
static void SDL_Libretro_MenuSyncHotkeysDisabled(SDL_LibretroMenu* menu) {
    nk_console_set_disabled(menu->hotkeysKeyboardButton, menu->hotkeysDisabled);
    nk_console_set_disabled(menu->hotkeysGamepadButton, menu->hotkeysDisabled);
}

/**
 * @internal
 */
static void SDL_Libretro_MenuHotkeysDisabledChanged(SDL_LibretroMenu* menu, void* userdata) {
    (void)userdata;
    menu->settingsDirty = true;
    SDL_Libretro_MenuSyncHotkeysDisabled(menu);
}

/**
 * @internal
 * The hotkey whose key or gamepad button the event presses or releases, or
 * SDL_LIBRETRO_MENU_HOTKEY_COUNT when it's none of them.
 */
static SDL_LibretroMenuHotkey SDL_Libretro_MenuFindHotkey(const SDL_LibretroMenu* menu, const SDL_Event* event, bool* pressed) {
    if (event->type == SDL_EVENT_KEY_DOWN || event->type == SDL_EVENT_KEY_UP) {
        SDL_Keycode key = SDL_Libretro_MenuNormalizeKey(event->key.key);
        *pressed = event->type == SDL_EVENT_KEY_DOWN;
        for (int i = 0; key != SDLK_UNKNOWN && i < SDL_LIBRETRO_MENU_HOTKEY_COUNT; i++) {
            if (menu->hotkeys[i].key == key) {
                return (SDL_LibretroMenuHotkey)i;
            }
        }
    }
    else if (event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || event->type == SDL_EVENT_GAMEPAD_BUTTON_UP) {
        *pressed = event->type == SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        for (int i = 0; i < SDL_LIBRETRO_MENU_HOTKEY_COUNT; i++) {
            enum nk_gamepad_button button = menu->hotkeys[i].gamepad;
            if (button != NK_GAMEPAD_BUTTON_INVALID && nk_gamepad_sdl3_map_button((int)button) == (SDL_GamepadButton)event->gbutton.button) {
                return (SDL_LibretroMenuHotkey)i;
            }
        }
    }
    return SDL_LIBRETRO_MENU_HOTKEY_COUNT;
}

/**
 * @internal
 * How long the Save State, Load State and Screenshot hotkeys show their
 * result on screen, in seconds.
 */
#define SDL_LIBRETRO_MENU_HOTKEY_MESSAGE_SECONDS 3.0

/**
 * @internal
 * Build the Screenshot hotkey's destination, a file that doesn't exist yet:
 * "<saveDirectory>/<contentName>-<YYYYMMDD>-<HHMMSS>.png", with "-<n>" added
 * when that second already has one. "screenshot" stands in for the content
 * name when a core runs without content.
 *
 * @returns true when dst holds the path.
 */
static bool SDL_Libretro_MenuScreenshotPath(const SDL_Libretro* lr, char* dst, size_t dstSize) {
    char base[SDL_LIBRETRO_MAX_PATH];
    if (SDL_Libretro_GetSavePath(lr, NULL, base, sizeof(base)) == 0) {
        SDL_snprintf(base, sizeof(base), "%s%sscreenshot", lr->saveDirectory, lr->saveDirectory[0] != '\0' ? "/" : "");
    }
    SDL_Time now = 0;
    SDL_DateTime date;
    SDL_zero(date);
    if (SDL_GetCurrentTime(&now)) {
        SDL_TimeToDateTime(now, &date, true);
    }
    for (int i = 0; i < 1000; i++) {
        char number[8] = "";
        if (i > 0) {
            SDL_snprintf(number, sizeof(number), "-%d", i);
        }
        int length = SDL_snprintf(dst, dstSize, "%s-%04d%02d%02d-%02d%02d%02d%s.png", base, date.year, date.month, date.day, date.hour, date.minute, date.second, number);
        if (length < 0 || (size_t)length >= dstSize) {
            return SDL_SetError("The screenshot path is too long");
        }
        if (!SDL_GetPathInfo(dst, NULL)) {
            return true;
        }
    }
    return SDL_SetError("Too many screenshots this second");
}

/**
 * @internal
 * Toggle the menu for the Menu hotkey. With nothing to resume the menu stays
 * open, as with Resume: SDL_Libretro_UpdateMenu() would only reopen it.
 */
static void SDL_Libretro_MenuHotkeyToggle(SDL_LibretroMenu* menu) {
    if (menu->open && !SDL_Libretro_IsGameReady(menu->lr)) {
        return;
    }
    SDL_Libretro_ToggleMenu(menu);
}

/**
 * @internal
 * Run a hotkey on its press or release. Fast Forward, Slow Motion and Rewind
 * set the speed while held; the rest act on release. Save State, Load State
 * and Screenshot report their result with SDL_Libretro_SetMessage().
 */
static void SDL_Libretro_MenuRunHotkey(SDL_LibretroMenu* menu, SDL_LibretroMenuHotkey hotkey, bool pressed) {
    SDL_Libretro* lr = menu->lr;
    if (!SDL_Libretro_MenuHotkeyAvailable((int)hotkey)) {
        return;
    }
    float heldSpeed = 0.0f;
    switch (hotkey) {
        case SDL_LIBRETRO_MENU_HOTKEY_FAST_FORWARD: heldSpeed = 2.0f; break;
        case SDL_LIBRETRO_MENU_HOTKEY_SLOW_MOTION: heldSpeed = 0.5f; break;
        case SDL_LIBRETRO_MENU_HOTKEY_REWIND:
            // Without rewind, a negative speed would clamp to 0 and pause.
            // A release still ends a hold from before rewind was turned off.
            if (pressed && !SDL_Libretro_GetRewindEnabled(lr)) return;
            heldSpeed = -1.0f;
            break;
        default: break;
    }
    if (heldSpeed != 0.0f) {
        if (pressed) {
            if (menu->heldHotkey == SDL_LIBRETRO_MENU_HOTKEY_COUNT) {
                menu->heldSpeed = SDL_Libretro_GetSpeed(lr);
            }
            SDL_Libretro_SetSpeed(lr, heldSpeed);
            menu->heldHotkey = hotkey;
        }
        else if (menu->heldHotkey == hotkey) {
            SDL_Libretro_SetSpeed(lr, menu->heldSpeed);
            menu->heldHotkey = SDL_LIBRETRO_MENU_HOTKEY_COUNT;
        }
        return;
    }
    if (pressed) {
        return;
    }

    // The hotkeys run with the menu closed, so results show as on-screen
    // messages rather than in the menu.
    char path[SDL_LIBRETRO_MAX_PATH];
    switch (hotkey) {
        case SDL_LIBRETRO_MENU_HOTKEY_MENU:
            SDL_Libretro_MenuHotkeyToggle(menu);
            break;
        case SDL_LIBRETRO_MENU_HOTKEY_SAVE_STATE:
            SDL_Libretro_SetMessage(lr, SDL_Libretro_MenuStateFile(menu, true) ? "State saved" : "Save State failed", SDL_LIBRETRO_MENU_HOTKEY_MESSAGE_SECONDS);
            break;
        case SDL_LIBRETRO_MENU_HOTKEY_LOAD_STATE:
            SDL_Libretro_SetMessage(lr, SDL_Libretro_MenuStateFile(menu, false) ? "State loaded" : "Load State failed", SDL_LIBRETRO_MENU_HOTKEY_MESSAGE_SECONDS);
            break;
        case SDL_LIBRETRO_MENU_HOTKEY_SCREENSHOT:
            if (SDL_Libretro_MenuScreenshotPath(lr, path, sizeof(path)) && SDL_Libretro_SaveScreenshot(lr, path)) {
                SDL_Libretro_SetMessage(lr, "Screenshot saved", SDL_LIBRETRO_MENU_HOTKEY_MESSAGE_SECONDS);
            }
            else {
                SDL_Log("Failed to save screenshot: %s", SDL_GetError());
                SDL_Libretro_SetMessage(lr, "Screenshot failed", SDL_LIBRETRO_MENU_HOTKEY_MESSAGE_SECONDS);
            }
            break;
        case SDL_LIBRETRO_MENU_HOTKEY_VOLUME_UP:
            SDL_Libretro_MenuStepVolume(menu, 0.1f);
            break;
        case SDL_LIBRETRO_MENU_HOTKEY_VOLUME_DOWN:
            SDL_Libretro_MenuStepVolume(menu, -0.1f);
            break;
        case SDL_LIBRETRO_MENU_HOTKEY_MUTE:
            menu->muteChecked = (nk_bool)!menu->muteChecked;
            SDL_Libretro_MenuMuteChanged(menu, NULL);
            break;
        case SDL_LIBRETRO_MENU_HOTKEY_FULLSCREEN:
            menu->fullscreenChecked = (nk_bool)((SDL_GetWindowFlags(lr->window) & SDL_WINDOW_FULLSCREEN) == 0);
            SDL_Libretro_MenuFullscreenChanged(menu, NULL);
            break;
        case SDL_LIBRETRO_MENU_HOTKEY_RESET:
            SDL_Libretro_Reset(lr);
            break;
        case SDL_LIBRETRO_MENU_HOTKEY_QUIT:
            SDL_Libretro_MenuRequestQuit();
            break;
        default:
            break;
    }
}

/**
 * @internal
 * Build the "Hot Keys" submenu: Disable Hotkeys, then a "Keyboard" page with
 * a key capture widget per hotkey and a "Gamepad" page with a button capture
 * widget per hotkey. Both pages are disabled while the hotkeys are.
 */
static void SDL_Libretro_MenuBuildHotkeys(SDL_LibretroMenu* menu, nk_console* parent) {
    nk_console* page = SDL_Libretro_MenuAddSubmenu(parent, "Hot Keys", NK_SYMBOL_TRIANGLE_RIGHT);
    nk_console_set_tooltip(page, "Keys and gamepad buttons for frontend actions");
    SDL_Libretro_MenuSyncHotkeyBinds(menu);

    nk_console_set_tooltip(
        SDL_Libretro_MenuAddCheckbox(menu, page, "Disable Hotkeys", &menu->hotkeysDisabled, NULL, &SDL_Libretro_MenuHotkeysDisabledChanged, NULL),
        "Pass every key to the core; only the Menu hotkey stays live");

    nk_console* keyboard = SDL_Libretro_MenuAddSubmenu(page, "Keyboard", NK_SYMBOL_TRIANGLE_RIGHT);
    nk_console_set_tooltip(keyboard, "Keyboard keys for frontend actions");
    for (int i = 0; i < SDL_LIBRETRO_MENU_HOTKEY_COUNT; i++) {
        if (!SDL_Libretro_MenuHotkeyAvailable(i)) {
            continue;
        }
        nk_console_set_tooltip(
            SDL_Libretro_MenuOnChanged(nk_console_input_key(keyboard, SDL_Libretro_MenuHotkeyInfo[i].name, &menu->hotkeys[i].rune), &SDL_Libretro_MenuHotkeyKeyChanged, &menu->hotkeys[i]),
            "Let the prompt time out to unbind it");
    }
    SDL_Libretro_MenuAddBackButton(keyboard);

    nk_console* gamepad = SDL_Libretro_MenuAddSubmenu(page, "Gamepad", NK_SYMBOL_TRIANGLE_RIGHT);
    nk_console_set_tooltip(gamepad, "Gamepad buttons for frontend actions; they press the retro controller's buttons too");
    for (int i = 0; i < SDL_LIBRETRO_MENU_HOTKEY_COUNT; i++) {
        if (!SDL_Libretro_MenuHotkeyAvailable(i)) {
            continue;
        }
        nk_console_set_tooltip(
            SDL_Libretro_MenuOnChanged(nk_console_input_gamepad(gamepad, SDL_Libretro_MenuHotkeyInfo[i].name, -1, NULL, &menu->hotkeys[i].captured), &SDL_Libretro_MenuHotkeyButtonChanged, &menu->hotkeys[i]),
            "Let the prompt time out to unbind it");
    }
    SDL_Libretro_MenuAddBackButton(gamepad);
    SDL_Libretro_MenuAddBackButton(page);

    menu->hotkeysKeyboardButton = keyboard;
    menu->hotkeysGamepadButton = gamepad;
    SDL_Libretro_MenuSyncHotkeysDisabled(menu);
}

/**
 * @internal
 * Restore the hotkey bindings from the config: hotkey_<id> holds the key
 * name and hotkey_<id>_gamepad the gamepad button name, empty when unbound.
 * Unreadable names keep the default. A key or button listed for several
 * hotkeys stays with the first of them in SDL_LibretroMenuHotkey order, the
 * one it ran before, and the others are unbound, so no two hotkeys share one.
 */
static void SDL_Libretro_MenuLoadHotkeys(SDL_LibretroMenu* menu) {
    SDL_ini* ini = menu->lr->ini;
    SDL_Libretro_MenuResetHotkeys(menu);
    if (ini == NULL) {
        return;
    }
    menu->hotkeysDisabled = (nk_bool)INI_GetBoolean(ini, NULL, "hotkeys_disabled", false);
    for (int i = 0; i < SDL_LIBRETRO_MENU_HOTKEY_COUNT; i++) {
        SDL_LibretroMenuHotkeyBind* bind = &menu->hotkeys[i];
        char name[64];
        SDL_snprintf(name, sizeof(name), "hotkey_%s", SDL_Libretro_MenuHotkeyInfo[i].id);
        if (INI_HasKey(ini, NULL, name)) {
            const char* value = INI_GetString(ini, NULL, name, "");
            SDL_Keycode key = SDL_Libretro_MenuNormalizeKey(SDL_GetKeyFromName(value));
            if (value[0] == '\0' || key != SDLK_UNKNOWN) {
                bind->key = key;
            }
        }
        SDL_snprintf(name, sizeof(name), "hotkey_%s_gamepad", SDL_Libretro_MenuHotkeyInfo[i].id);
        if (INI_HasKey(ini, NULL, name)) {
            const char* value = INI_GetString(ini, NULL, name, "");
            enum nk_gamepad_button button = SDL_Libretro_MenuNkButtonFromSDL(SDL_GetGamepadButtonFromString(value));
            if (value[0] == '\0' || button != NK_GAMEPAD_BUTTON_INVALID) {
                bind->gamepad = button;
            }
        }
    }
    // A hand-edited config can't put two hotkeys on one key or button. The
    // Menu hotkey comes first, so it never loses a binding here.
    for (int i = 0; i < SDL_LIBRETRO_MENU_HOTKEY_COUNT; i++) {
        for (int j = i + 1; j < SDL_LIBRETRO_MENU_HOTKEY_COUNT; j++) {
            if (menu->hotkeys[i].key != SDLK_UNKNOWN && menu->hotkeys[j].key == menu->hotkeys[i].key) {
                menu->hotkeys[j].key = SDLK_UNKNOWN;
            }
            if (menu->hotkeys[i].gamepad != NK_GAMEPAD_BUTTON_INVALID && menu->hotkeys[j].gamepad == menu->hotkeys[i].gamepad) {
                menu->hotkeys[j].gamepad = NK_GAMEPAD_BUTTON_INVALID;
            }
        }
    }
    // A hand-edited config can't lock the user out of the menu.
    SDL_LibretroMenuHotkeyBind* menuBind = &menu->hotkeys[SDL_LIBRETRO_MENU_HOTKEY_MENU];
    if (menuBind->key == SDLK_UNKNOWN && menuBind->gamepad == NK_GAMEPAD_BUTTON_INVALID) {
        menuBind->key = SDL_Libretro_MenuHotkeyInfo[SDL_LIBRETRO_MENU_HOTKEY_MENU].key;
        menuBind->gamepad = SDL_Libretro_MenuHotkeyInfo[SDL_LIBRETRO_MENU_HOTKEY_MENU].gamepad;
    }
}

/**
 * @internal
 * Write the hotkey bindings to the config.
 *
 * @see SDL_Libretro_MenuLoadHotkeys()
 */
static void SDL_Libretro_MenuSaveHotkeys(SDL_LibretroMenu* menu) {
    SDL_ini* ini = menu->lr->ini;
    INI_SetBoolean(ini, NULL, "hotkeys_disabled", menu->hotkeysDisabled == nk_true);
    for (int i = 0; i < SDL_LIBRETRO_MENU_HOTKEY_COUNT; i++) {
        const SDL_LibretroMenuHotkeyBind* bind = &menu->hotkeys[i];
        char name[64];
        SDL_snprintf(name, sizeof(name), "hotkey_%s", SDL_Libretro_MenuHotkeyInfo[i].id);
        INI_SetString(ini, NULL, name, bind->key != SDLK_UNKNOWN ? SDL_GetKeyName(bind->key) : "");
        SDL_snprintf(name, sizeof(name), "hotkey_%s_gamepad", SDL_Libretro_MenuHotkeyInfo[i].id);
        const char* button = bind->gamepad != NK_GAMEPAD_BUTTON_INVALID ? SDL_GetGamepadStringForButton(nk_gamepad_sdl3_map_button((int)bind->gamepad)) : NULL;
        INI_SetString(ini, NULL, name, button != NULL ? button : "");
    }
}

#endif /* SDL_LIBRETRO_MENU_INPUT_IMPL_ONCE */
