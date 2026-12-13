/**
 * SDL_libretro - menu cores
 *
 * The Select Core picker, and the About page listing the available cores.
 * Included by SDL_libretro_menu.h.
 *
 * @file SDL_libretro_menu_cores.h
 */

#if defined(SDL_LIBRETRO_MENU_IMPL_ONCE) && !defined(SDL_LIBRETRO_MENU_CORES_IMPL_ONCE)
#define SDL_LIBRETRO_MENU_CORES_IMPL_ONCE

/**
 * @internal
 * A core was chosen in the "Select Core" picker: load it, then the game.
 */
static void SDL_Libretro_MenuCoreChoiceClicked(SDL_LibretroMenu* menu, void* userdata) {
    const SDL_Libretro_CoreInfo* info = (const SDL_Libretro_CoreInfo*)userdata;

    // Check what can be checked before unloading anything, so a choice that's
    // bound to fail leaves the running game alone.
    if (!SDL_Libretro_MenuCoreInstalled(info)) {
        SDL_Log("Core library not found: %s", info->path);
        nk_console_show_message(menu->console, "Core not found");
        return;
    }
    if (!SDL_Libretro_ContentExists(menu->lr, menu->pendingGamePath)) {
        SDL_Libretro_MenuShowLoadError(menu, "File not found: %s", menu->pendingGamePath);
        return;
    }

    // The loaded core stays when it's the one chosen.
    if (!SDL_Libretro_MenuCoreIsLoaded(menu, info)) {
        SDL_Libretro_UnloadCore(menu->lr);
        if (!SDL_Libretro_LoadCore(menu->lr, info->path)) {
            SDL_Log("Failed to load core: %s", SDL_GetError());
            nk_console_show_message(menu->console, "Failed to load core");
            return;
        }
    }
    if (SDL_Libretro_MenuLoadGameNow(menu, menu->pendingGamePath)) {
        // Leave the picker so the next open starts at the top level.
        nk_console_set_active_parent(menu->console);
        menu->pendingGamePath[0] = '\0';
    }
}

/**
 * @internal
 * Populate the "Select Core" picker with the collected candidates and make
 * it the active menu level.
 */
static void SDL_Libretro_MenuBuildCorePicker(SDL_LibretroMenu* menu) {
    if (menu->corePickerButton == NULL) {
        return;
    }
    nk_console_free_children(menu->corePickerButton);

    // Explain the choice: several scanned cores can open this content.
    nk_console_label(menu->corePickerButton, "Select which core to use to load the game:");

    for (int i = 0; i < menu->coreChoicesCount; i++) {
        SDL_Libretro_MenuAddButton(menu, menu->corePickerButton, menu->coreChoices[i]->corename,
            NK_SYMBOL_NONE, &SDL_Libretro_MenuCoreChoiceClicked, (void*)menu->coreChoices[i]);
    }

    // Backing out cancels and returns to the top level.
    SDL_Libretro_MenuAddBackButton(menu->corePickerButton);

    nk_console_set_active_parent(menu->corePickerButton);
}

/**
 * @internal
 * Frees an About line along with its label.
 */
static void SDL_Libretro_MenuAboutLineFree(nk_console* widget, void* user_data) {
    (void)widget;
    SDL_free(user_data);
}

/**
 * @internal
 * Add a label with a formatted line to the About page. The label owns the
 * text, which lasts until the page's next rebuild.
 */
static void SDL_Libretro_MenuAboutLine(SDL_LibretroMenu* menu, const char* format, ...) {
    char* line = NULL;
    va_list args;
    va_start(args, format);
    int written = SDL_vasprintf(&line, format, args);
    va_end(args);
    if (written < 0) {
        return;
    }
    nk_console_add_event_handler(nk_console_label(menu->aboutButton, line), NK_CONSOLE_EVENT_DESTROYED, NULL, line, &SDL_Libretro_MenuAboutLineFree);
}

/**
 * @internal
 * Rebuild the About page from the current frontend, core and content state,
 * adding only the lines that apply, then the cores available to load.
 */
static void SDL_Libretro_MenuBuildAbout(SDL_LibretroMenu* menu) {
    SDL_Libretro* lr = menu->lr;

    nk_console_free_children(menu->aboutButton);

    // Frontend
    const char* rendererName = SDL_GetRendererName(lr->renderer);
    SDL_Libretro_MenuAboutLine(menu, "Renderer: %s", rendererName != NULL ? rendererName : "Unknown");

    // Core
    if (SDL_Libretro_IsCoreReady(lr)) {
        SDL_Libretro_MenuAboutLine(menu, "Core: %s", SDL_Libretro_GetCoreName(lr));
        const char* coreVersion = SDL_Libretro_GetCoreVersion(lr);
        if (coreVersion[0] != '\0') {
            SDL_Libretro_MenuAboutLine(menu, "Core Version: %s", coreVersion);
        }
        const char* extensions = SDL_Libretro_GetValidExtensions(lr);
        SDL_Libretro_MenuAboutLine(menu, "Extensions: %s", extensions[0] != '\0' ? extensions : "(any)");
        SDL_Libretro_MenuAboutLine(menu, "Pixel Format: %s", SDL_Libretro_MenuPixelFormatName(lr->core.pixelFormat));
        if (lr->core.sampleRate > 0.0) {
            SDL_Libretro_MenuAboutLine(menu, "Sample Rate: %g Hz", lr->core.sampleRate);
        }
    }

    // Content
    if (SDL_Libretro_IsGameReady(lr)) {
        char contentName[128] = "";
        SDL_Libretro_GetFileName(contentName, sizeof(contentName), lr->core.contentPath, true);
        SDL_Libretro_MenuAboutLine(menu, "Content: %s", contentName[0] != '\0' ? contentName : "(none)");
        int width = 0;
        int height = 0;
        SDL_Libretro_GetSize(lr, &width, &height);
        SDL_Libretro_MenuAboutLine(menu, "Size: %dx%d @ %.2f FPS", width, height, SDL_Libretro_GetFPS(lr));
        int rotation = SDL_Libretro_GetRotation(lr);
        if (rotation != 0) {
            SDL_Libretro_MenuAboutLine(menu, "Aspect Ratio: %.3f (rotated %d)", SDL_Libretro_GetAspectRatio(lr), rotation * 90);
        }
        else {
            SDL_Libretro_MenuAboutLine(menu, "Aspect Ratio: %.3f", SDL_Libretro_GetAspectRatio(lr));
        }
    }

    // The cores in the core directory that can be loaded: a .info file
    // without its core library beside it doesn't count.
    unsigned availableCores = 0;
    for (unsigned i = 0; i < lr->coreLibraryCount; i++) {
        availableCores += SDL_Libretro_MenuCoreInstalled(&lr->coreLibrary[i]) ? 1 : 0;
    }
    SDL_Libretro_MenuAboutLine(menu, "Available Cores: %u", availableCores);
    for (unsigned i = 0; i < lr->coreLibraryCount; i++) {
        if (SDL_Libretro_MenuCoreInstalled(&lr->coreLibrary[i])) {
            SDL_Libretro_MenuAboutLine(menu, "  %s", lr->coreLibrary[i].corename);
        }
    }

    nk_console_label(menu->aboutButton, "https://github.com/RobLoach/SDL_libretro");
    SDL_Libretro_MenuAddBackButton(menu->aboutButton);
}

/**
 * @internal
 * Rebuilds the About page and enters it. A CLICKED handler suppresses the
 * button's default submenu navigation, so the handler navigates itself.
 */
static void SDL_Libretro_MenuAboutOpened(SDL_LibretroMenu* menu, void* userdata) {
    (void)userdata;
    SDL_Libretro_MenuBuildAbout(menu);
    nk_console_set_active_parent(menu->aboutButton);
}

#endif /* SDL_LIBRETRO_MENU_CORES_IMPL_ONCE */
