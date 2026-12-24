/**
 * SDL_libretro - menu actions
 *
 * The main page's actions: Resume, Load Game, the save states, Screenshot and
 * Reset. Included
 * by SDL_libretro_menu.h.
 *
 * @file SDL_libretro_menu_actions.h
 */

#if defined(SDL_LIBRETRO_MENU_IMPL_ONCE) && !defined(SDL_LIBRETRO_MENU_ACTIONS_IMPL_ONCE)
#define SDL_LIBRETRO_MENU_ACTIONS_IMPL_ONCE

/**
 * @internal
 * Closes the menu when a game is available to resume.
 *
 * Also used as the BACK handler of the top level menu.
 */
static void SDL_Libretro_MenuResumeClicked(SDL_LibretroMenu* menu, void* userdata) {
    (void)userdata;
    if (SDL_Libretro_IsGameReady(menu->lr)) {
        SDL_Libretro_SetMenuOpen(menu, false);
    }
}

/**
 * @internal
 * BACK on the top level acts like Resume.
 */
static void SDL_Libretro_MenuBackClicked(nk_console* widget, void* user_data) {
    (void)widget;
    SDL_Libretro_MenuResumeClicked((SDL_LibretroMenu*)user_data, NULL);
}

/**
 * @internal
 * Platform-specific menu behavior, defined natively further below, or for the
 * web by SDL_libretro_menu_emscripten.h.
 */
static void SDL_Libretro_MenuGameLoadAttempted(SDL_LibretroMenu* menu, const char* path, bool loaded);
static void SDL_Libretro_MenuUpdateLoadGameFilter(SDL_LibretroMenu* menu);
static void SDL_Libretro_MenuSetBrowseDirectory(SDL_LibretroMenu* menu);

/**
 * @internal
 * Load the given game, closing the menu on success.
 */
static bool SDL_Libretro_MenuLoadGameNow(SDL_LibretroMenu* menu, const char* path) {
#if defined(SDL_LIBRETRO_ENABLE_PHYSFS) && !defined(SDL_LIBRETRO_DISABLE_PHYSFS)
    bool loaded = SDL_Libretro_PhysFS_LoadGame(menu->lr, path);
#else
    bool loaded = SDL_Libretro_LoadGame(menu->lr, path);
#endif
    SDL_Libretro_MenuGameLoadAttempted(menu, path, loaded);
    if (loaded) {
        // The load path already pushed SDL_EVENT_LIBRETRO_GAME_LOADED.
        SDL_Libretro_SetMenuOpen(menu, false);
    }
    else {
        SDL_Log("Failed to load game: %s", SDL_GetError());
        nk_console_show_message(menu->console, "Failed to load game");
    }
    return loaded;
}

/**
 * @internal
 * Fill coreChoices with the scanned cores that best fit the path (see
 * SDL_Libretro_FindCoresForContent()). For an archive, that's by the content
 * a load would pick from it.
 *
 * @return The number of candidates collected.
 */
static int SDL_Libretro_MenuCollectCoreCandidates(SDL_LibretroMenu* menu, const char* path) {
    SDL_Libretro* lr = menu->lr;
    menu->coreChoicesCount = 0;

    const SDL_Libretro_CoreInfo** grown = (const SDL_Libretro_CoreInfo**)SDL_realloc(
        (void*)menu->coreChoices, (lr->coreLibraryCount + 1) * sizeof(const SDL_Libretro_CoreInfo*));
    if (grown == NULL) {
        return 0;
    }
    menu->coreChoices = grown;

    const char* contentPath = path;
    const char* archivePath = NULL;
#if defined(SDL_LIBRETRO_ENABLE_PHYSFS) && !defined(SDL_LIBRETRO_DISABLE_PHYSFS)
    char inner[SDL_LIBRETRO_MAX_PATH];
    if (SDL_Libretro_PhysFS_PeekContent(lr, path, "", inner, sizeof(inner))) {
        contentPath = inner;
        archivePath = path;
    }
#endif
    SDL_Libretro_FindCoresForContent(lr, contentPath, archivePath, menu->coreChoices, &menu->coreChoicesCount);
    return menu->coreChoicesCount;
}

/**
 * @internal
 * Whether the loaded core takes the content at path by its valid extensions.
 * A core that lists none takes anything. For an archive, that's by the
 * content a load would pick from it.
 */
static bool SDL_Libretro_MenuCoreAcceptsContent(SDL_LibretroMenu* menu, const char* path) {
    SDL_Libretro* lr = menu->lr;
    if (!SDL_Libretro_IsCoreReady(lr)) {
        return false;
    }
    const char* validExts = lr->core.validExtensions;
    if (validExts[0] == '\0' || SDL_Libretro_ExtensionInList(SDL_Libretro_GetExtension(path), validExts)) {
        return true;
    }
#if defined(SDL_LIBRETRO_ENABLE_PHYSFS) && !defined(SDL_LIBRETRO_DISABLE_PHYSFS)
    if (lr->core.blockExtract && SDL_Libretro_PhysFS_IsArchive(path)) {
        return true;
    }
    char inner[SDL_LIBRETRO_MAX_PATH];
    return SDL_Libretro_PhysFS_PeekContent(lr, path, validExts, inner, sizeof(inner));
#else
    return false;
#endif
}

/**
 * @internal
 * Load the game waiting in loadGamePath, deferring to the "Select Core"
 * picker when more than one scanned core matches.
 */
static void SDL_Libretro_MenuLoadPendingGame(SDL_LibretroMenu* menu) {
    if (menu->loadGamePath[0] == '\0') {
        return;
    }

    // More than one core can open this file: let the user pick. The current
    // core keeps running until a choice is made. Open the menu so the picker is
    // visible even when the load was triggered from outside it (e.g. a drop
    // while a game is running); a no-op when the menu is already open.
    int candidates = SDL_Libretro_MenuCollectCoreCandidates(menu, menu->loadGamePath);
    if (candidates > 1) {
        SDL_strlcpy(menu->pendingGamePath, menu->loadGamePath, sizeof(menu->pendingGamePath));
        menu->corePickerPending = true;
        menu->loadGamePath[0] = '\0';
        SDL_Libretro_SetMenuOpen(menu, true);
        return;
    }

    // No scanned core fits, so only the loaded core could open it. When it
    // can't either, say so and leave the running game alone: in the menu
    // when it's open, otherwise on screen over the game.
    if (candidates == 0 && !SDL_Libretro_MenuCoreAcceptsContent(menu, menu->loadGamePath)) {
        char fileName[128];
        char message[192];
        SDL_Libretro_GetFileName(fileName, sizeof(fileName), menu->loadGamePath, true);
        SDL_snprintf(message, sizeof(message), "No core can load %s", fileName);
        SDL_Log("%s", message);
        if (SDL_Libretro_IsMenuOpen(menu)) {
            nk_console_show_message(menu->console, message);
        }
        else {
            SDL_Libretro_SetMessage(menu->lr, message, 3.0);
        }
        menu->loadGamePath[0] = '\0';
        return;
    }

    // Drop the previous core so the loader picks the right one for the
    // content, unless it's the only one that can.
    if (candidates > 0) {
        SDL_Libretro_UnloadCore(menu->lr);
    }
    SDL_Libretro_MenuLoadGameNow(menu, menu->loadGamePath);
    menu->loadGamePath[0] = '\0';
}

/**
 * Load a game through the menu, showing the "Select Core" picker when more
 * than one scanned core matches. Use for external triggers like drag & drop.
 *
 * @param menu the menu, from SDL_Libretro_CreateMenu().
 * @param path the content path to load.
 */
void SDL_Libretro_MenuLoadGame(SDL_LibretroMenu* menu, const char* path) {
    if (menu == NULL || path == NULL || path[0] == '\0') {
        return;
    }
    SDL_strlcpy(menu->loadGamePath, path, sizeof(menu->loadGamePath));
    SDL_Libretro_MenuLoadPendingGame(menu);
}

/**
 * @internal
 * Save (or load) the state file of the loaded content, for the menu's Save
 * State and Load State entries and hotkeys.
 *
 * @returns true when the state was saved or loaded.
 */
static bool SDL_Libretro_MenuStateFile(SDL_LibretroMenu* menu, bool save) {
    char savePath[SDL_LIBRETRO_MAX_PATH];
    // Loading falls back to the legacy name a zip-loaded game used to save under.
    size_t length = save ? SDL_Libretro_GetSavePath(menu->lr, ".state", savePath, sizeof(savePath))
                         : SDL_Libretro_GetSaveLoadPath(menu->lr, ".state", savePath, sizeof(savePath));
    if (length == 0) {
        return false;
    }
    return save ? SDL_Libretro_SaveState(menu->lr, savePath) : SDL_Libretro_LoadState(menu->lr, savePath);
}

/**
 * @internal
 */
static void SDL_Libretro_MenuSaveStateClicked(SDL_LibretroMenu* menu, void* userdata) {
    (void)userdata;
    if (SDL_Libretro_MenuStateFile(menu, true)) {
        nk_console_show_message(menu->console, "State saved");
    }
    else {
        nk_console_show_message(menu->console, "Save State failed");
    }
}

/**
 * @internal
 */
static void SDL_Libretro_MenuLoadStateClicked(SDL_LibretroMenu* menu, void* userdata) {
    (void)userdata;
    if (SDL_Libretro_MenuStateFile(menu, false)) {
        SDL_Libretro_SetMenuOpen(menu, false);
    }
    else {
        nk_console_show_message(menu->console, "Load State failed");
    }
}

/**
 * @internal
 * Save a screenshot for the menu's Screenshot entry and hotkey. A NULL path
 * picks a file that doesn't exist yet:
 * "<saveDirectory>/<contentName>-<YYYYMMDD>-<HHMMSS>.png", with "-<n>" added
 * when that second already has one. "screenshot" stands in for the content
 * name when a core runs without content.
 *
 * @returns true when the screenshot was saved.
 */
static bool SDL_Libretro_MenuSaveScreenshot(const SDL_Libretro* lr, const char* path) {
    char stem[SDL_LIBRETRO_MAX_PATH];
    char unique[SDL_LIBRETRO_MAX_PATH];
    if (path == NULL) {
        SDL_Time now = 0;
        SDL_DateTime date;
        SDL_zero(date);
        if (SDL_GetCurrentTime(&now)) {
            SDL_TimeToDateTime(now, &date, true);
        }
        SDL_snprintf(stem, sizeof(stem), "%s%s%s-%04d%02d%02d-%02d%02d%02d",
            lr->saveDirectory, lr->saveDirectory[0] != '\0' ? "/" : "",
            lr->core.contentName[0] != '\0' ? lr->core.contentName : "screenshot",
            date.year, date.month, date.day, date.hour, date.minute, date.second);
        int length = SDL_snprintf(unique, sizeof(unique), "%s.png", stem);
        for (int i = 1; length < (int)sizeof(unique) && SDL_GetPathInfo(unique, NULL); i++) {
            length = SDL_snprintf(unique, sizeof(unique), "%s-%d.png", stem, i);
        }
        if (length >= (int)sizeof(unique)) {
            SDL_Log("Failed to save screenshot: the path is too long");
            return false;
        }
        path = unique;
    }
    if (!SDL_Libretro_SaveScreenshot(lr, path)) {
        SDL_Log("Failed to save screenshot: %s", SDL_GetError());
        return false;
    }
    return true;
}

/**
 * A ready-made menu callback that saves a PNG screenshot of the current
 * frame, reporting the result in the menu.
 *
 * Pass it to SDL_Libretro_AddMenuButton(). The menu's own Screenshot entry
 * and the Screenshot hotkey save to the same place.
 *
 * @param menu the menu the callback fired for. NULL is ignored.
 * @param userdata the destination path as a const char*, or NULL for
 *                 "<content name>-<YYYYMMDD>-<HHMMSS>.png" in the save
 *                 directory, which never overwrites an earlier screenshot.
 *
 * @see SDL_Libretro_AddMenuButton()
 */
void SDL_Libretro_MenuScreenshotClicked(SDL_LibretroMenu* menu, void* userdata) {
    if (menu == NULL) {
        return;
    }
    nk_console_show_message(menu->console, SDL_Libretro_MenuSaveScreenshot(menu->lr, (const char*)userdata) ? "Screenshot saved" : "Screenshot failed");
}

/**
 * @internal
 */
static void SDL_Libretro_MenuResetClicked(SDL_LibretroMenu* menu, void* userdata) {
    (void)userdata;
    if (SDL_Libretro_Reset(menu->lr)) {
        SDL_Libretro_SetMenuOpen(menu, false);
    }
}

#endif /* SDL_LIBRETRO_MENU_ACTIONS_IMPL_ONCE */
