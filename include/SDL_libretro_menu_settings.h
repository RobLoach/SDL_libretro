/**
 * SDL_libretro - menu settings
 *
 * The Settings page: UI scale and fonts, styles, the menu hotkey setters,
 * keeping settings in sync, and the Disks page. Included by
 * SDL_libretro_menu.h.
 *
 * @file SDL_libretro_menu_settings.h
 */

#if defined(SDL_LIBRETRO_MENU_IMPL_ONCE) && !defined(SDL_LIBRETRO_MENU_SETTINGS_IMPL_ONCE)
#define SDL_LIBRETRO_MENU_SETTINGS_IMPL_ONCE

/**
 * @internal
 * The automatic UI scale step for a window of the given logical width,
 * following raylib-libretro's resolution thresholds adapted to the 13px base
 * font.
 */
static float SDL_Libretro_MenuAutoScale(int width) {
    if (width >= 3840) {
        return 4.0f;
    }
    if (width >= 2560) {
        return 3.0f;
    }
    if (width >= 1280) {
        return 2.0f;
    }
    return 1.0f;
}

/**
 * @internal
 * The UI render scale for the current window: the UI scale (manual override
 * or resolution-based step) times the window's display scale.
 */
static float SDL_Libretro_MenuRenderScale(SDL_LibretroMenu* menu) {
    float displayScale = SDL_GetWindowDisplayScale(menu->lr->window);
    int scale = (displayScale > 0.0f) ? (int)(displayScale + 0.5f) : 1;
    if (scale < 1) {
        scale = 1;
    }
    int step;
    if (menu->uiScaleIndex > 0) {
        step = menu->uiScaleIndex;
    }
    else {
        int width = 0;
        int height = 0;
        SDL_GetWindowSize(menu->lr->window, &width, &height);
        step = (int)SDL_Libretro_MenuAutoScale(width);
    }
    return (float)(step * scale);
}

/**
 * @internal
 * Bakes the default font at the base pixel height and makes it the active
 * style font. The font is baked once at SDL_LIBRETRO_MENU_FONT_HEIGHT;
 * scaling is handled by SDL_SetRenderScale in the render path.
 */
static void SDL_Libretro_MenuBakeFont(SDL_LibretroMenu* menu) {
    if (menu->atlas != NULL) {
        nk_font_atlas_clear(menu->atlas);
        menu->atlas = NULL;
    }
    struct nk_sdl* sdl = (struct nk_sdl*)menu->ctx->userdata.ptr;
    struct nk_font_config fontConfig = nk_font_config(0);
    fontConfig.oversample_h = 1;
    fontConfig.oversample_v = 1;
    fontConfig.pixel_snap = nk_true;
    menu->atlas = nk_sdl_font_stash_begin(menu->ctx);
    struct nk_font* font = nk_font_atlas_add_default(menu->atlas, (float)SDL_LIBRETRO_MENU_FONT_HEIGHT, &fontConfig);

    int atlasWidth = 0, atlasHeight = 0;
    const void* fontImage = nk_font_atlas_bake(menu->atlas, &atlasWidth, &atlasHeight, NK_FONT_ATLAS_RGBA32);
    if (fontImage != NULL) {
        Uint8* texels = (Uint8*)fontImage;
        for (int i = 3; i < atlasWidth * atlasHeight * 4; i += 4) {
            texels[i] = texels[i] >= 128 ? 255 : 0;
        }
    }
    nk_sdl_device_upload_atlas(menu->ctx, fontImage, atlasWidth, atlasHeight);
    nk_font_atlas_end(menu->atlas, nk_handle_ptr(sdl->ogl.font_tex), &sdl->ogl.tex_null);
    if (sdl->ogl.font_tex != NULL) {
        SDL_SetTextureScaleMode(sdl->ogl.font_tex, SDL_SCALEMODE_NEAREST);
    }
    if (font != NULL) {
        nk_style_set_font(menu->ctx, &font->handle);
    }
}

/**
 * @internal
 */
static void SDL_Libretro_MenuUIScaleChanged(nk_console* widget, void* user_data) {
    (void)widget;
    SDL_LibretroMenu* menu = (SDL_LibretroMenu*)user_data;
    menu->settingsDirty = true;
}

#ifdef SDL_LIBRETRO_ENABLE_MENU_THEMES
/**
 * @internal
 * Keep the menu translucent over the game, once a scheme has been applied.
 */
static void SDL_Libretro_MenuKeepTranslucent(SDL_LibretroMenu* menu) {
    if (SDL_Libretro_MenuGetScheme(menu->style) != NULL) {
        menu->ctx->style.window.background.a = 235;
        menu->ctx->style.window.fixed_background.data.color.a = 235;
    }
}
#endif

/**
 * Applies a color theme to the menu.
 *
 * The choice is saved to the config with the other menu settings, and
 * restored by SDL_Libretro_CreateMenu(). The initial style is
 * SDL_LIBRETRO_MENU_DEFAULT_STYLE.
 *
 * Every style but SDL_LIBRETRO_MENU_STYLE_DARK needs
 * SDL_LIBRETRO_ENABLE_MENU_THEMES.
 *
 * @param menu the menu to style.
 * @param style the theme; must be below SDL_LIBRETRO_MENU_STYLE_COUNT.
 * @returns true on success, false when menu is NULL, or style is out of
 *          range or not compiled in.
 *
 * @see SDL_Libretro_GetMenuStyle()
 */
bool SDL_Libretro_SetMenuStyle(SDL_LibretroMenu* menu, SDL_LibretroMenuStyle style) {
    if (menu == NULL || menu->ctx == NULL || !SDL_Libretro_MenuHasStyle(style)) {
        return false;
    }

    // Reset to the Nuklear default first; the Dark style is exactly that.
    nk_style_default(menu->ctx);
#ifdef SDL_LIBRETRO_ENABLE_MENU_THEMES
    const tinted_scheme* scheme = SDL_Libretro_MenuGetScheme(style);
    if (scheme != NULL) {
        nuklear_tinted_set_scheme(menu->ctx, scheme);
    }
#endif

    menu->style = style;
    menu->styleIndex = (int)style;
    menu->settingsDirty = true;
#ifdef SDL_LIBRETRO_ENABLE_MENU_THEMES
    SDL_Libretro_MenuKeepTranslucent(menu);
#endif
    return true;
}

/**
 * Gets the menu's active color theme.
 *
 * @param menu the menu to query.
 * @returns the active style, or SDL_LIBRETRO_MENU_DEFAULT_STYLE when menu is
 *          NULL.
 *
 * @see SDL_Libretro_SetMenuStyle()
 */
SDL_LibretroMenuStyle SDL_Libretro_GetMenuStyle(const SDL_LibretroMenu* menu) {
    return menu != NULL ? menu->style : SDL_LIBRETRO_MENU_DEFAULT_STYLE;
}

/**
 * Binds a key to a menu hotkey.
 *
 * Any other hotkey on the same key is unbound. Letters match with or without
 * Shift. The binding is saved to the config with the other menu settings,
 * and can also be changed in Settings > Hot Keys > Keyboard.
 *
 * @param menu the menu to update.
 * @param hotkey the hotkey to bind; must be below SDL_LIBRETRO_MENU_HOTKEY_COUNT.
 * @param key the key to bind, or SDLK_UNKNOWN to unbind it.
 * @returns true on success, false when menu is NULL, hotkey is out of range,
 *          the Menu hotkey would be left with neither a key nor a gamepad
 *          button, or it would take a key the menu navigates with (the arrow
 *          keys, Enter, Escape and Shift); call SDL_GetError() for more
 *          information.
 *
 * @see SDL_Libretro_GetMenuHotkey()
 * @see SDL_Libretro_SetMenuHotkeyButton()
 */
bool SDL_Libretro_SetMenuHotkey(SDL_LibretroMenu* menu, SDL_LibretroMenuHotkey hotkey, SDL_Keycode key) {
    if (menu == NULL) {
        return SDL_InvalidParamError("menu");
    }
    if ((int)hotkey < 0 || hotkey >= SDL_LIBRETRO_MENU_HOTKEY_COUNT) {
        return SDL_InvalidParamError("hotkey");
    }
    return SDL_Libretro_MenuAssignHotkey(menu, hotkey, true, SDL_Libretro_MenuNormalizeKey(key), NK_GAMEPAD_BUTTON_INVALID, false);
}

/**
 * Gets the key bound to a menu hotkey.
 *
 * @param menu the menu to query.
 * @param hotkey the hotkey to query.
 * @returns the bound key, or SDLK_UNKNOWN when it's unbound, menu is NULL or
 *          hotkey is out of range.
 *
 * @see SDL_Libretro_SetMenuHotkey()
 */
SDL_Keycode SDL_Libretro_GetMenuHotkey(const SDL_LibretroMenu* menu, SDL_LibretroMenuHotkey hotkey) {
    if (menu == NULL || (int)hotkey < 0 || hotkey >= SDL_LIBRETRO_MENU_HOTKEY_COUNT) {
        return SDLK_UNKNOWN;
    }
    return menu->hotkeys[hotkey].key;
}

/**
 * Binds a gamepad button, on any gamepad, to a menu hotkey.
 *
 * Any other hotkey on the same button is unbound. Gamepad hotkeys still
 * press their button on the retro controller too. The binding is saved to
 * the config with the other menu settings, and can also be changed in
 * Settings > Hot Keys > Gamepad.
 *
 * @param menu the menu to update.
 * @param hotkey the hotkey to bind; must be below SDL_LIBRETRO_MENU_HOTKEY_COUNT.
 * @param button the button to bind, or SDL_GAMEPAD_BUTTON_INVALID to unbind it.
 * @returns true on success, false when menu is NULL, hotkey is out of range,
 *          the button can't be bound, or the Menu hotkey would be left with
 *          neither a key nor a gamepad button; call SDL_GetError() for more
 *          information.
 *
 * @see SDL_Libretro_GetMenuHotkeyButton()
 * @see SDL_Libretro_SetMenuHotkey()
 */
bool SDL_Libretro_SetMenuHotkeyButton(SDL_LibretroMenu* menu, SDL_LibretroMenuHotkey hotkey, SDL_GamepadButton button) {
    if (menu == NULL) {
        return SDL_InvalidParamError("menu");
    }
    if ((int)hotkey < 0 || hotkey >= SDL_LIBRETRO_MENU_HOTKEY_COUNT) {
        return SDL_InvalidParamError("hotkey");
    }
    enum nk_gamepad_button nkButton = SDL_Libretro_MenuNkButtonFromSDL(button);
    if (button != SDL_GAMEPAD_BUTTON_INVALID && nkButton == NK_GAMEPAD_BUTTON_INVALID) {
        return SDL_SetError("Gamepad button %d can't be a hotkey", (int)button);
    }
    return SDL_Libretro_MenuAssignHotkey(menu, hotkey, false, SDLK_UNKNOWN, nkButton, false);
}

/**
 * Gets the gamepad button bound to a menu hotkey.
 *
 * @param menu the menu to query.
 * @param hotkey the hotkey to query.
 * @returns the bound button, or SDL_GAMEPAD_BUTTON_INVALID when it's unbound,
 *          menu is NULL or hotkey is out of range.
 *
 * @see SDL_Libretro_SetMenuHotkeyButton()
 */
SDL_GamepadButton SDL_Libretro_GetMenuHotkeyButton(const SDL_LibretroMenu* menu, SDL_LibretroMenuHotkey hotkey) {
    if (menu == NULL || (int)hotkey < 0 || hotkey >= SDL_LIBRETRO_MENU_HOTKEY_COUNT || menu->hotkeys[hotkey].gamepad == NK_GAMEPAD_BUTTON_INVALID) {
        return SDL_GAMEPAD_BUTTON_INVALID;
    }
    return nk_gamepad_sdl3_map_button((int)menu->hotkeys[hotkey].gamepad);
}

/**
 * Turns the menu hotkeys on or off.
 *
 * While they're off, SDL_Libretro_HandleMenuEvent() passes every key and
 * button through, for cores that use them (some use the F keys), except the
 * Menu hotkey, which still toggles the menu. This is Settings > Hot Keys >
 * Disable Hotkeys, and is saved to the config with the other menu settings.
 * Hotkeys start enabled.
 *
 * @param menu the menu to update. NULL is ignored.
 * @param enabled true to run the hotkeys, false to pass them through.
 *
 * @see SDL_Libretro_GetMenuHotkeysEnabled()
 */
void SDL_Libretro_SetMenuHotkeysEnabled(SDL_LibretroMenu* menu, bool enabled) {
    if (menu != NULL) {
        menu->hotkeysDisabled = (nk_bool)!enabled;
        menu->settingsDirty = true;
        SDL_Libretro_MenuSyncHotkeysDisabled(menu);
    }
}

/**
 * Checks whether the menu hotkeys are enabled.
 *
 * @param menu the menu to query.
 * @returns true when the hotkeys run, false when they're disabled or menu is
 *          NULL.
 *
 * @see SDL_Libretro_SetMenuHotkeysEnabled()
 */
bool SDL_Libretro_GetMenuHotkeysEnabled(const SDL_LibretroMenu* menu) {
    return menu != NULL && !menu->hotkeysDisabled;
}

#ifdef SDL_LIBRETRO_ENABLE_MENU_THEMES
/**
 * @internal
 * The Theme widget has applied the chosen scheme, so keep the menu translucent
 * and save the choice.
 */
static void SDL_Libretro_MenuStyleChanged(nk_console* widget, void* user_data) {
    (void)widget;
    SDL_LibretroMenu* menu = (SDL_LibretroMenu*)user_data;
    menu->style = (SDL_LibretroMenuStyle)menu->styleIndex;
    menu->settingsDirty = true;
    SDL_Libretro_MenuKeepTranslucent(menu);
}
#endif

/**
 * @internal
 * Refresh the Settings widget state from the current context values.
 *
 * Runs at creation and every time the menu opens, so changes made outside
 * the menu (a hotkey volume change, an app fullscreen toggle) show up.
 */
static void SDL_Libretro_MenuSyncSettings(SDL_LibretroMenu* menu) {
    SDL_Libretro* lr = menu->lr;
    menu->volumePercent = (int)(SDL_Libretro_GetVolume(lr) * 100.0f + 0.5f);
    menu->fitModeIndex = (int)SDL_Libretro_GetFitMode(lr);
    menu->filterIndex = SDL_Libretro_GetScaleMode(lr) == SDL_SCALEMODE_LINEAR ? 1 : 0;
    menu->fullscreenChecked = (nk_bool)((SDL_GetWindowFlags(lr->window) & SDL_WINDOW_FULLSCREEN) != 0);
    int vsync = 0;
    SDL_GetRenderVSync(lr->renderer, &vsync);
    menu->vsyncChecked = (nk_bool)(vsync != 0);
    menu->rewindChecked = (nk_bool)SDL_Libretro_GetRewindEnabled(lr);
    // Clamped to the widget's range: nk_property clamps the bound value while
    // rendering, and the CHANGED writeback would shrink a larger app budget.
    size_t rewindLimitMB = SDL_Libretro_GetRewindMemoryLimit(lr) >> 20;
    menu->rewindBufferMB = rewindLimitMB > 1024 ? 1024 : (int)rewindLimitMB;
    // The closest interval at or below the app's, so an off-list one still shows.
    menu->sramAutoSaveIndex = 0;
    for (int i = 0; i < (int)SDL_arraysize(SDL_Libretro_MenuSRAMAutoSaveSeconds); i++) {
        if (SDL_Libretro_MenuSRAMAutoSaveSeconds[i] <= SDL_Libretro_GetSRAMAutoSaveInterval(lr)) {
            menu->sramAutoSaveIndex = i;
        }
    }
    menu->mousePortIndex = (int)SDL_Libretro_GetMousePort(lr);
    // The raw override, so a locale-detected language still shows as Auto.
    menu->languageIndex = lr->language >= 0 ? lr->language + 1 : 0;
}

/**
 * @internal
 * Swap to the radio-selected disk: eject, change the index, insert.
 */
static void SDL_Libretro_MenuDiskClicked(nk_console* widget, void* user_data) {
    (void)widget;
    SDL_LibretroMenu* menu = (SDL_LibretroMenu*)user_data;
    SDL_Libretro* lr = menu->lr;
    if (menu->diskSelected < 0 || (unsigned)menu->diskSelected == SDL_Libretro_GetDiskIndex(lr)) {
        return;
    }
    bool changed = false;
    if (SDL_Libretro_EjectDisk(lr)) {
        changed = SDL_Libretro_SetDiskIndex(lr, (unsigned)menu->diskSelected);
        // Close the tray even when the index change failed.
        changed = SDL_Libretro_InsertDisk(lr) && changed;
    }
    if (changed) {
        nk_console_show_message(menu->console, "Disk changed");
    }
    else {
        nk_console_show_message(menu->console, "Disk change failed");
        menu->diskSelected = (int)SDL_Libretro_GetDiskIndex(lr);
    }
}

/**
 * @internal
 */
static void SDL_Libretro_MenuFreeDiskLabels(SDL_LibretroMenu* menu) {
    if (menu->diskLabels == NULL) {
        return;
    }
    for (unsigned i = 0; i < menu->builtDiskCount; i++) {
        SDL_free(menu->diskLabels[i]);
    }
    SDL_free(menu->diskLabels);
    menu->diskLabels = NULL;
}

/**
 * @internal
 * Rebuild the Disks submenu: one radio per disk in the core's disk control,
 * hidden unless the running game has disks to swap.
 */
static void SDL_Libretro_MenuBuildDisks(SDL_LibretroMenu* menu) {
    if (menu->disksButton == NULL) {
        return;
    }
    SDL_Libretro* lr = menu->lr;

    // Drop the previous widgets before the labels they point into.
    SDL_Libretro_MenuGuardActiveParent(menu, menu->disksButton);
    nk_console_free_children(menu->disksButton);
    SDL_Libretro_MenuFreeDiskLabels(menu);

    unsigned count = SDL_Libretro_GetDiskCount(lr);
    menu->builtDiskCount = count;
    if (count < 2) {
        // The page is going away; don't strand the user on an empty parent.
        if (nk_console_active_parent(menu->console) == menu->disksButton) {
            nk_console_set_active_parent(menu->console);
        }
        menu->disksButton->visible = nk_false;
        return;
    }

    menu->diskLabels = (char**)SDL_calloc(count, sizeof(char*));
    if (menu->diskLabels == NULL) {
        menu->disksButton->visible = nk_false;
        return;
    }

    menu->disksButton->visible = nk_true;
    menu->diskSelected = (int)SDL_Libretro_GetDiskIndex(lr);
    for (unsigned i = 0; i < count; i++) {
        char label[128];
        if (!SDL_Libretro_GetDiskLabel(lr, i, label, sizeof(label)) || label[0] == '\0') {
            SDL_snprintf(label, sizeof(label), "Disk %u", i + 1);
        }
        menu->diskLabels[i] = SDL_strdup(label);
        nk_console* radio = nk_console_radio(menu->disksButton, menu->diskLabels[i] != NULL ? menu->diskLabels[i] : "Disk", &menu->diskSelected);
        // Radios report a pick as CLICKED.
        nk_console_add_event_handler(radio, NK_CONSOLE_EVENT_CLICKED, &SDL_Libretro_MenuDiskClicked, menu, NULL);
    }
    SDL_Libretro_MenuAddBackButton(menu->disksButton);
}

/**
 * @internal
 * Build the Settings submenu; the widgets write into the fields that
 * SDL_Libretro_MenuSyncSettings() keeps current.
 */
static void SDL_Libretro_MenuBuildSettings(SDL_LibretroMenu* menu) {
    nk_console* settings = SDL_Libretro_MenuAddSubmenu(menu->console, "Settings", NK_SYMBOL_HAMBURGER);

    // General
    nk_console* general = SDL_Libretro_MenuAddSubmenu(settings, "General", NK_SYMBOL_TRIANGLE_RIGHT);
    SDL_Libretro_MenuSyncSettingsBuffers(menu);
    nk_console_set_tooltip(
        SDL_Libretro_MenuAddSettingTextedit(general, "Username", menu, menu->usernameBuffer, sizeof(menu->usernameBuffer)),
        "Reported to cores that ask for a username");

    // Rewind toggle, with its memory budget below it.
    nk_console_set_tooltip(
        SDL_Libretro_MenuAddCheckbox(menu, general, "Rewind", &menu->rewindChecked, NULL, &SDL_Libretro_MenuRewindChanged, NULL),
        "Capture state snapshots so gameplay can rewind");
    nk_console_set_tooltip(
        SDL_Libretro_MenuOnChanged(nk_console_property_int(general, "Rewind Buffer (MB)", 0, &menu->rewindBufferMB, 1024, 8, 1.0f), &SDL_Libretro_MenuRewindBufferChanged, menu),
        "Memory the rewind buffer may use; 0 for no limit");
    nk_console_set_tooltip(
        SDL_Libretro_MenuOnChanged(nk_console_combobox(general, "SRAM Auto-Save", "Off|15s|30s|1min|2min|5min|10min", '|', &menu->sramAutoSaveIndex), &SDL_Libretro_MenuSRAMAutoSaveChanged, menu),
        "How often changed battery saves are written while playing");
    nk_console_set_tooltip(
        SDL_Libretro_MenuOnChanged(nk_console_combobox(general, "Language", SDL_LIBRETRO_MENU_LANGUAGE_NAMES, '|', &menu->languageIndex), &SDL_Libretro_MenuLanguageChanged, menu),
        "Reported to cores; applies when the next core loads. Auto follows the system locale");
    SDL_Libretro_MenuAddBackButton(general);

    // Audio & Video
    nk_console* audioVideo = SDL_Libretro_MenuAddSubmenu(settings, "Audio & Video", NK_SYMBOL_TRIANGLE_RIGHT);

    SDL_Libretro_MenuOnChanged(nk_console_knob_int(audioVideo, "Volume", 0, &menu->volumePercent, 100, 5, 1.0f), &SDL_Libretro_MenuVolumeChanged, menu);
    nk_console_set_tooltip(
        SDL_Libretro_MenuAddCheckbox(menu, audioVideo, "Mute", &menu->muteChecked, NULL, &SDL_Libretro_MenuMuteChanged, NULL),
        "Silence the audio; unmuting restores the volume");
    SDL_Libretro_MenuAddCheckbox(menu, audioVideo, "Fullscreen", &menu->fullscreenChecked, NULL, &SDL_Libretro_MenuFullscreenChanged, NULL);
    SDL_Libretro_MenuAddCheckbox(menu, audioVideo, "VSync", &menu->vsyncChecked, NULL, &SDL_Libretro_MenuVSyncChanged, NULL);
    nk_console_set_tooltip(
        SDL_Libretro_MenuOnChanged(nk_console_combobox(audioVideo, "Filter", "Nearest|Linear", '|', &menu->filterIndex), &SDL_Libretro_MenuFilterChanged, menu),
        "Nearest keeps pixels sharp; Linear smooths the scaling");
    nk_console_set_tooltip(
        SDL_Libretro_MenuOnChanged(nk_console_combobox(audioVideo, "Fit Mode", "Aspect|Integer|Stretch", '|', &menu->fitModeIndex), &SDL_Libretro_MenuFitModeChanged, menu),
        "Aspect keeps the ratio; Integer locks whole-number scales; Stretch fills the window");
#ifdef SDL_LIBRETRO_ENABLE_MENU_THEMES
    // The widget applies the saved style again as it's created, so keep the
    // menu translucent after it.
    nk_console* theme = nk_console_theme(audioVideo, "Theme", SDL_Libretro_menuSchemes, SDL_LIBRETRO_MENU_STYLE_COUNT, &menu->styleIndex);
    if (theme != NULL) {
        SDL_Libretro_MenuOnChanged(theme, &SDL_Libretro_MenuStyleChanged, menu);
        SDL_Libretro_MenuKeepTranslucent(menu);
    }
#endif
    nk_console_set_tooltip(
        SDL_Libretro_MenuOnChanged(nk_console_combobox(audioVideo, "UI Scale", "Auto|1x|2x|3x|4x", '|', &menu->uiScaleIndex), &SDL_Libretro_MenuUIScaleChanged, menu),
        "Menu size; Auto picks one from the resolution");
    SDL_Libretro_MenuAddBackButton(audioVideo);

    // Core Options, populated lazily once a core registers options.
    menu->optionsButton = nk_console_button(settings, "Core Options");
    nk_console_button_set_symbol(menu->optionsButton, NK_SYMBOL_TRIANGLE_RIGHT);
    menu->optionsButton->visible = nk_false;

    // Controllers, populated lazily once a core registers controller info.
    menu->controllersButton = nk_console_button(settings, "Controllers");
    nk_console_button_set_symbol(menu->controllersButton, NK_SYMBOL_TRIANGLE_RIGHT);
    menu->controllersButton->visible = nk_false;

    // Keyboard bindings for player 1's virtual controller.
    nk_console* keyboard = SDL_Libretro_MenuAddSubmenu(settings, "Keyboard", NK_SYMBOL_TRIANGLE_RIGHT);
    nk_console_set_tooltip(keyboard, "Keyboard keys for Player 1's controller, and the mouse's port");
    SDL_Libretro_MenuSyncKeyBinds(menu);

    // The port the mouse, pointer and lightgun answer on.
    menu->mousePortList[0] = '\0';
    for (unsigned port = 0; port < SDL_LIBRETRO_MAX_USERS; port++) {
        char item[16];
        SDL_snprintf(item, sizeof(item), port == 0 ? "Port %u" : "|Port %u", port + 1);
        SDL_strlcat(menu->mousePortList, item, sizeof(menu->mousePortList));
    }
    nk_console_set_tooltip(
        SDL_Libretro_MenuOnChanged(nk_console_combobox(keyboard, "Mouse Port", menu->mousePortList, '|', &menu->mousePortIndex), &SDL_Libretro_MenuMousePortChanged, menu),
        "The controller port the mouse, pointer and lightgun drive");

    for (int i = 0; i < SDL_LIBRETRO_MAX_JOYPAD_BUTTONS; i++) {
        menu->keyBinds[i].menu = menu;
        menu->keyBinds[i].button = i;
        SDL_Libretro_MenuOnChanged(
            nk_console_input_key(keyboard, SDL_Libretro_JoypadButtonNames[i], &menu->keyBinds[i].rune),
            &SDL_Libretro_MenuKeyBindChanged,
            &menu->keyBinds[i]);
    }
    SDL_Libretro_MenuAddBackButton(keyboard);

    // Gamepad bindings and analog-to-digital, one page per player.
    menu->gamepadButton = nk_console_button(settings, "Gamepad");
    nk_console_button_set_symbol(menu->gamepadButton, NK_SYMBOL_TRIANGLE_RIGHT);
    nk_console_set_tooltip(menu->gamepadButton, "Per-player gamepad buttons for the retro controllers");
    SDL_Libretro_MenuBuildGamepads(menu);

    // Hot Keys for the frontend actions.
    SDL_Libretro_MenuBuildHotkeys(menu, settings);

    // Directories
    nk_console* directories = SDL_Libretro_MenuAddSubmenu(settings, "Directories", NK_SYMBOL_TRIANGLE_RIGHT);

    SDL_Libretro_MenuAddSettingDir(directories, "Cores", menu, menu->coreDirBuffer, sizeof(menu->coreDirBuffer));
    SDL_Libretro_MenuAddSettingDir(directories, "Saves", menu, menu->saveDirBuffer, sizeof(menu->saveDirBuffer));
    SDL_Libretro_MenuAddSettingDir(directories, "System", menu, menu->systemDirBuffer, sizeof(menu->systemDirBuffer));
    SDL_Libretro_MenuAddSettingDir(directories, "Content", menu, menu->browseDirBuffer, sizeof(menu->browseDirBuffer));
    SDL_Libretro_MenuAddBackButton(directories);

    SDL_Libretro_MenuAddBackButton(settings);
}

#endif /* SDL_LIBRETRO_MENU_SETTINGS_IMPL_ONCE */
