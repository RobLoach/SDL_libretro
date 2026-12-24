/**
 * SDL_libretro - content and game loading
 *
 * Finding cores for content, loading games from files, streams and
 * subsystems, the temp directory, and unloading. Included by
 * SDL_libretro_core.h.
 *
 * @file SDL_libretro_content.h
 */

#if defined(SDL_LIBRETRO_CORE_IMPL_ONCE) && !defined(SDL_LIBRETRO_CONTENT_IMPL_ONCE)
#define SDL_LIBRETRO_CONTENT_IMPL_ONCE

/**
 * @internal
 * The base name of a path: what follows its last '/' or '\\', whichever comes
 * last, or the whole path when it has no separator.
 */
static const char* SDL_Libretro_GetBaseName(const char* path) {
    const char* base = path;
    for (const char* p = path; *p; p++) {
        if (*p == '/' || *p == '\\') base = p + 1;
    }
    return base;
}

/**
 * Copy the file name portion of a path into a caller-provided buffer.
 *
 * The leading directory components and (optionally) the trailing extension are stripped. Useful for deriving save/state file names from a content path.
 *
 * @param dst the destination buffer to fill (always null-terminated).
 * @param dstSize the size of `dst` in bytes.
 * @param path the source path, may be NULL.
 * @param withExtension if true, keep the file extension; if false, strip it.
 * @returns the length of the resulting string in `dst`, excluding the null terminator (0 on invalid arguments). Truncation is not reported.
 */
size_t SDL_Libretro_GetFileName(char* dst, size_t dstSize, const char* path, bool withExtension) {
    if (!dst || dstSize == 0) return 0;
    dst[0] = '\0';
    if (!path) return 0;

    // Skip past the last path separator to the base name.
    const char* base = SDL_Libretro_GetBaseName(path);
    size_t len = SDL_strlen(base);

    // Find the extension in the source, so a truncated copy can't lose the wrong part.
    if (!withExtension) {
        const char* dot = SDL_strrchr(base, '.');
        if (dot) len = (size_t)(dot - base);
    }

    if (len >= dstSize) len = dstSize - 1;
    SDL_memcpy(dst, base, len);
    dst[len] = '\0';

    return len;
}

/**
 * @internal
 * The extension of a path, without the dot ("" if none). Only the base name
 * is searched, so a dot in a directory name is not an extension.
 */
static const char* SDL_Libretro_GetExtension(const char* path) {
    const char* dot = SDL_strrchr(SDL_Libretro_GetBaseName(path), '.');
    return dot ? dot + 1 : "";
}

/**
 * @internal
 * Whether a folder in `path` is named in the "|"-separated `pipeList`:
 * "roms/Nintendo - Game Boy/Europe/tetris.gb" checks "roms", "Nintendo -
 * Game Boy" and "Europe".
 */
static bool SDL_Libretro_FolderInList(const char* path, const char* pipeList) {
    if (!path || !pipeList) return false;
    const char* start = path;
    for (const char* p = path; *p; p++) {
        if (*p != '/' && *p != '\\') continue;
        char folder[SDL_LIBRETRO_MAX_PATH];
        size_t len = (size_t)(p - start);
        if (len > 0 && len < sizeof(folder)) {
            SDL_memcpy(folder, start, len);
            folder[len] = '\0';
            if (SDL_Libretro_ExtensionInList(folder, pipeList)) return true;
        }
        start = p + 1;
    }
    return false;
}

/**
 * Build a path in the save directory for the currently loaded content.
 *
 * The content name defaults to the core's name once a core is loaded, so this also works before a game is loaded and for cores running without content.
 *
 * Produces "<saveDirectory>/<contentName><extension>" (or just "<contentName><extension>" when no save directory is set). Handy for deriving SRAM (".srm"), RTC (".rtc"), or save-state (".state") file names without hardcoding them.
 *
 * The content name is the content file's base name; for content loaded out of an archive it's the archive's, so each archive keeps its own saves.
 *
 * @param lr the libretro context.
 * @param extension the extension to append, including the dot (NULL or "" for none).
 * @param dst the destination buffer (always null-terminated when dstSize > 0).
 * @param dstSize the size of `dst` in bytes.
 * @returns the length of the resulting string, or 0 if no core is loaded, on invalid arguments, or when the path does not fit in `dst` (`dst` is then empty); call SDL_GetError() for more information on the latter.
 */
size_t SDL_Libretro_GetSavePath(const SDL_Libretro* lr, const char* extension, char* dst, size_t dstSize) {
    if (!dst || dstSize == 0) return 0;
    dst[0] = '\0';
    if (!lr || lr->core.contentName[0] == '\0') return 0;

    if (!extension) {
        extension = "";
    }

    int len;
    if (lr->saveDirectory[0] != '\0') {
        len = SDL_snprintf(dst, dstSize, "%s/%s%s", lr->saveDirectory, lr->core.contentName, extension);
    }
    else {
        len = SDL_snprintf(dst, dstSize, "%s%s", lr->core.contentName, extension);
    }

    // A truncated path would name the wrong file, so fail instead.
    if (len < 0 || (size_t)len >= dstSize) {
        dst[0] = '\0';
        SDL_SetError("[SDL_Libretro] Save path is too long");
        return 0;
    }

    return (size_t)len;
}

/**
 * @internal
 * Free the stored content-info overrides, including the deep-copied extension strings, and reset the count.
 */
static void SDL_Libretro_FreeContentInfoOverrides(SDL_Libretro* lr) {
    if (lr->core.contentInfoOverrides) {
        for (unsigned i = 0; i < lr->core.contentInfoOverrideCount; i++) {
            SDL_free((void*)lr->core.contentInfoOverrides[i].extensions);
        }
        SDL_free(lr->core.contentInfoOverrides);
        lr->core.contentInfoOverrides = NULL;
    }
    lr->core.contentInfoOverrideCount = 0;
}

/**
 * Frees the loaded subsystem data.
 */
static void SDL_Libretro_FreeSubsystems(SDL_Libretro* lr) {
    if (!lr || !lr->core.subsystems) return;
    for (unsigned i = 0; i < lr->core.subsystemCount; i++) {
        // Subsystem Data
        SDL_free((void*)lr->core.subsystems[i].desc);
        SDL_free((void*)lr->core.subsystems[i].ident);

        // Roms
        if (lr->core.subsystems[i].roms) {
            for (unsigned r = 0; r < lr->core.subsystems[i].num_roms; r++) {
                SDL_free((void*)lr->core.subsystems[i].roms[r].desc);
                SDL_free((void*)lr->core.subsystems[i].roms[r].valid_extensions);

                // Rom Memory
                if (lr->core.subsystems[i].roms[r].memory) {
                    for (unsigned m = 0; m < lr->core.subsystems[i].roms[r].num_memory; m++) {
                        SDL_free((void*)lr->core.subsystems[i].roms[r].memory[m].extension);
                    }
                    SDL_free((void*)lr->core.subsystems[i].roms[r].memory);
                }
            }
            SDL_free((void*)lr->core.subsystems[i].roms);
        }
    }
    SDL_free(lr->core.subsystems);
    lr->core.subsystems = NULL;
    lr->core.subsystemCount = 0;
}

/**
 * Frees the retained input descriptors, including the deep-copied description strings.
 */
static void SDL_Libretro_FreeInputDescriptors(SDL_Libretro* lr) {
    if (!lr || !lr->core.inputDescriptors) return;
    for (unsigned i = 0; i < lr->core.inputDescriptorsCount; i++) {
        SDL_free((void*)lr->core.inputDescriptors[i].description);
    }
    SDL_free(lr->core.inputDescriptors);
    lr->core.inputDescriptors = NULL;
    lr->core.inputDescriptorsCount = 0;
}

/**
 * Frees the retained controller info, including the deep-copied type arrays and their strings.
 */
static void SDL_Libretro_FreeControllerInfo(SDL_Libretro* lr) {
    if (!lr || !lr->core.controllerInfo) return;
    for (unsigned i = 0; i < lr->core.controllerInfoCount; i++) {
        if (lr->core.controllerInfo[i].types) {
            for (unsigned t = 0; t < lr->core.controllerInfo[i].num_types; t++) {
                SDL_free((void*)lr->core.controllerInfo[i].types[t].desc);
            }
            SDL_free((void*)lr->core.controllerInfo[i].types);
        }
    }
    SDL_free(lr->core.controllerInfo);
    lr->core.controllerInfo = NULL;
    lr->core.controllerInfoCount = 0;
}

/**
 * Retrieves the given subsystem by subsystem ID.
 */
static const struct retro_subsystem_info* SDL_Libretro_GetSubsystemById(const SDL_Libretro* lr, unsigned subsystemId) {
    if (!lr) return NULL;
    for (unsigned i = 0; i < lr->core.subsystemCount; i++) {
        if (lr->core.subsystems[i].id == subsystemId) {
            return &lr->core.subsystems[i];
        }
    }
    return NULL;
}

/**
 * Retrieves the subsystem that matches either the ident, or description.
 */
static const struct retro_subsystem_info* SDL_Libretro_GetSubsystemByName(const SDL_Libretro* lr, const char* name) {
    if (!lr || !name) return NULL;
    for (unsigned i = 0; i < lr->core.subsystemCount; i++) {
        const struct retro_subsystem_info* subsys = &lr->core.subsystems[i];
        if ((subsys->ident && SDL_strcasecmp(subsys->ident, name) == 0) ||
            (subsys->desc && SDL_strcasecmp(subsys->desc, name) == 0)) {
            return subsys;
        }
    }
    return NULL;
}

/**
 * @internal
 * Gets the content-info override whose extension list matches `ext`.
 *
 * Cores register overrides via RETRO_ENVIRONMENT_SET_CONTENT_INFO_OVERRIDE to change need_fullpath / persistent_data for specific content extensions.
 *
 * @returns the matching override index, or -1 if none matches.
 */
static int SDL_Libretro_GetContentInfoOverride(const SDL_Libretro* lr, const char* ext) {
    if (!lr || !ext || ext[0] == '\0') return -1;
    for (unsigned i = 0; i < lr->core.contentInfoOverrideCount; i++) {
        if (SDL_Libretro_ExtensionInList(ext, lr->core.contentInfoOverrides[i].extensions)) {
            return (int)i;
        }
    }
    return -1;
}

/**
 * @internal
 * Whether the core needs the full content path (rather than a loaded data buffer) for the given extension. Defaults to the core's system-info value, overridden per-extension by RETRO_ENVIRONMENT_SET_CONTENT_INFO_OVERRIDE.
 */
static bool SDL_Libretro_ContentNeedsFullpath(const SDL_Libretro* lr, const char* ext) {
    int i = SDL_Libretro_GetContentInfoOverride(lr, ext);
    return i >= 0 ? lr->core.contentInfoOverrides[i].need_fullpath : lr->core.needFullpath;
}

/**
 * @internal
 * Whether the loaded content buffer must persist until the core is unloaded for the given extension. Only content-info overrides enable this; plain system info has no such concept, so it defaults to false.
 */
static bool SDL_Libretro_ContentPersistData(const SDL_Libretro* lr, const char* ext) {
    int i = SDL_Libretro_GetContentInfoOverride(lr, ext);
    return i >= 0 ? lr->core.contentInfoOverrides[i].persistent_data : false;
}

/**
 * @internal
 * Free the per-file subsystem GET_GAME_INFO_EXT entries.
 */
static void SDL_Libretro_FreeGameInfoExtArray(SDL_Libretro* lr) {
    for (unsigned i = 0; i < lr->core.gameInfoExtCount; i++) {
        struct retro_game_info_ext* entry = &lr->core.gameInfoExtArray[i];
        SDL_free((void*)entry->full_path);
        SDL_free((void*)entry->dir);
        SDL_free((void*)entry->name);
        SDL_free((void*)entry->ext);
    }
    SDL_free(lr->core.gameInfoExtArray);
    lr->core.gameInfoExtArray = NULL;
    lr->core.gameInfoExtCount = 0;
}

/**
 * @internal
 * Fill a GET_GAME_INFO_EXT entry's path, directory, base name and lower-case extension from a content path. The strings are allocated, and freed by SDL_Libretro_FreeGameInfoExtArray().
 */
static void SDL_Libretro_FillGameInfoExt(struct retro_game_info_ext* entry, const char* path) {
    if (!path) return;
    entry->full_path = SDL_strdup(path);

    char buffer[SDL_LIBRETRO_MAX_PATH];
    SDL_Libretro_GetFileName(buffer, sizeof(buffer), path, false);
    entry->name = SDL_strdup(buffer);

    SDL_Libretro_GetFileName(buffer, sizeof(buffer), path, true);
    const char* dot = SDL_strrchr(buffer, '.');
    char* ext = SDL_strdup(dot ? dot + 1 : "");
    if (ext) {
        for (char* c = ext; *c; c++) *c = (char)SDL_tolower((unsigned char)*c);
    }
    entry->ext = ext;

    SDL_strlcpy(buffer, path, sizeof(buffer));
    char* base = (char*)SDL_Libretro_GetBaseName(buffer);
    if (base > buffer)
        base[-1] = '\0';
    else
        buffer[0] = '\0';
    entry->dir = SDL_strdup(buffer);
}

/**
 * @internal
 * Reset the loaded-content identity to the no-content state.
 *
 * Clear the content path/dir/ext, restore the content name to the core's library-name default (so GetSavePath keeps working), free any persistent content buffer, and invalidate gameInfoExt.
 */
static void SDL_Libretro_ResetContentState(SDL_Libretro* lr) {
    lr->core.contentPath[0] = '\0';
    lr->core.contentDir[0] = '\0';
    lr->core.contentExt[0] = '\0';
    SDL_strlcpy(lr->core.contentName, lr->core.libraryName, sizeof(lr->core.contentName));

    // Remove the file SDL_Libretro_LoadGame_IO() spilled for a need_fullpath core.
    if (lr->core.contentTempPath[0] != '\0') {
        SDL_RemovePath(lr->core.contentTempPath);
        lr->core.contentTempPath[0] = '\0';
    }

    // Remove an archive extracted for a need_fullpath core, with everything in it.
    if (lr->core.contentTempDir[0] != '\0') {
        SDL_Libretro_RemoveTree(lr->core.contentTempDir);
        lr->core.contentTempDir[0] = '\0';
    }

    if (lr->core.gameInfoExt.persistent_data) {
        SDL_free((void*)lr->core.gameInfoExt.data);
    }
    SDL_memset(&lr->core.gameInfoExt, 0, sizeof(lr->core.gameInfoExt));
    SDL_Libretro_FreeGameInfoExtArray(lr);

    // Images kept by SDL_Libretro_AddDiskImage() and _IO() belong to the game.
    SDL_Libretro_FreeDiskImages(lr);

    // Restart the frame-time clock, so the first tick of new content reports the core's reference.
    lr->core.runloop_frame_time_last = 0;

    // The disk control interface is core-lifetime state (registered from
    // retro_set_environment/retro_init), so it's kept until SDL_Libretro_UnloadCore().
}

/**
 * @internal
 * Clean up after the core rejected a game.
 *
 * SDL_Libretro_UnloadGame() does nothing without a loaded game, so what the
 * core set up while failing is dropped here: a shutdown request, the memory
 * map it registered, and the content identity.
 */
static void SDL_Libretro_ResetFailedLoad(SDL_Libretro* lr) {
    lr->core.shutdown = false;
    SDL_Libretro_FreeMemoryMap(lr);
    SDL_Libretro_ResetContentState(lr);
}

/**
 * @internal
 * Populate the content identity from a path.
 *
 * This will fill in the core's path, base name, lower-case ext, directory,
 * etc. It gets it from a content file path, and point gameInfoExt's
 * string fields at them.
 *
 * `path` is the file handed to the core (contentPath / full_path). The name,
 * directory and extension come from `identityPath` instead when it's not NULL,
 * so content spilled to a temp file keeps the name it was given.
 *
 * The name alone comes from `namePath` when that's not NULL. Content loaded
 * out of an archive is named after the archive, like RetroArch does, so two
 * archives holding a file of the same name don't share their save files.
 *
 * `archiveFile`, when not NULL, says the core is handed the bytes of a file
 * inside the archive on disk at `namePath`: it's that file's path inside the
 * archive, and must point into `path`. gameInfoExt then describes the archive
 * (file_in_archive, archive_path, archive_file, and the archive's directory).
 * Without it libretro wants gameInfoExt.name to be the content file's own base
 * name, whatever the content is named for save files.
 *
 * The caller must have cleared gameInfoExt beforehand and is responsible for
 * gameInfoExt.data / .size / .persistent_data.
 *
 * @returns the raw-case extension (a pointer into contentPath) for
 *          need_fullpath / persistent-data lookups.
 */
static const char* SDL_Libretro_SetContentIdentity(SDL_Libretro* lr, const char* path, const char* identityPath, const char* namePath, const char* archiveFile) {
    SDL_strlcpy(lr->core.contentPath, path, sizeof(lr->core.contentPath));
    if (!identityPath) identityPath = path;

    // Content base name (no extension) and lower-case extension.
    if (!namePath || SDL_Libretro_GetFileName(lr->core.contentName, sizeof(lr->core.contentName), namePath, false) == 0) {
        SDL_Libretro_GetFileName(lr->core.contentName, sizeof(lr->core.contentName), identityPath, false);
    }
    const char* ext = SDL_Libretro_GetContentExtension(lr);
    SDL_strlcpy(lr->core.contentExt, SDL_Libretro_GetExtension(identityPath), sizeof(lr->core.contentExt));
    for (char* c = lr->core.contentExt; *c; c++)
        *c = (char)SDL_tolower((unsigned char)*c);

    // Directory containing the content file, or the archive it's in.
    SDL_strlcpy(lr->core.contentDir, archiveFile ? namePath : identityPath, sizeof(lr->core.contentDir));
    char* base = (char*)SDL_Libretro_GetBaseName(lr->core.contentDir);
    if (base > lr->core.contentDir)
        base[-1] = '\0';
    else
        lr->core.contentDir[0] = '\0';

    // Initial gameInfoExt.
    lr->core.gameInfoExt.full_path = lr->core.contentPath;
    lr->core.gameInfoExt.dir = lr->core.contentDir;
    lr->core.gameInfoExt.name = lr->core.contentName;
    lr->core.gameInfoExt.ext = lr->core.contentExt;
    if (archiveFile) {
        SDL_strlcpy(lr->core.contentArchive, namePath, sizeof(lr->core.contentArchive));
        lr->core.gameInfoExt.file_in_archive = true;
        lr->core.gameInfoExt.archive_path = lr->core.contentArchive;
        lr->core.gameInfoExt.archive_file = lr->core.contentPath + (archiveFile - path);
    }
    else if (namePath) {
        SDL_Libretro_GetFileName(lr->core.contentFileName, sizeof(lr->core.contentFileName), identityPath, false);
        lr->core.gameInfoExt.name = lr->core.contentFileName;
    }

    return ext;
}

/**
 * @internal
 * Whether a library core takes the archive at `archivePath` unextracted: it
 * lists the archive's extension and sets block_extract.
 */
static bool SDL_Libretro_CoreTakesArchive(const SDL_Libretro_CoreInfo* info, const char* archivePath) {
    return archivePath && info->block_extract &&
           SDL_Libretro_ExtensionInList(SDL_Libretro_GetExtension(archivePath), info->supported_extensions);
}

/**
 * @internal
 * How well a library core fits the content at `path`: 2 when it supports the
 * extension, plus 1 when its database names a folder the content is in
 * (No-Intro/Redump naming, like "Nintendo - Game Boy"). For content inside an
 * archive, the archive's folders count too, and so does the archive itself
 * for a core that takes it unextracted.
 */
static int SDL_Libretro_CoreMatchScore(const SDL_Libretro_CoreInfo* info, const char* path, const char* archivePath) {
    const char* extension = SDL_Libretro_GetExtension(path);
    bool byExtension = (extension[0] != '\0' && SDL_Libretro_ExtensionInList(extension, info->supported_extensions)) ||
                       SDL_Libretro_CoreTakesArchive(info, archivePath);
    bool byFolder = SDL_Libretro_FolderInList(path, info->database) || SDL_Libretro_FolderInList(archivePath, info->database);
    return (byExtension ? 2 : 0) + (byFolder ? 1 : 0);
}

/**
 * @internal
 * Fill `dst` with the library cores that fit the content, best first (see
 * SDL_Libretro_CoreMatchScore()). A folder match alone only counts when no
 * core supports the extension. Ties keep core library order.
 *
 * @param path the content path; for content inside an archive, its path there.
 * @param archivePath the OS path of the archive holding the content, or NULL.
 * @param dst receives pointers into the core library; room for coreLibraryCount.
 * @param bestCount receives how many cores share the best fit, or NULL.
 * @return the number of cores written to `dst`.
 */
static int SDL_Libretro_FindCoresForContent(const SDL_Libretro* lr, const char* path, const char* archivePath, const SDL_Libretro_CoreInfo** dst, int* bestCount) {
    int count = 0;
    if (bestCount) *bestCount = 0;
    for (int score = 3; score > 0 && !(score == 1 && count > 0); score--) {
        for (unsigned i = 0; i < lr->coreLibraryCount; i++) {
            if (SDL_Libretro_CoreMatchScore(&lr->coreLibrary[i], path, archivePath) == score) {
                dst[count++] = &lr->coreLibrary[i];
            }
        }
        if (bestCount && *bestCount == 0) *bestCount = count;
    }
    return count;
}

/**
 * Given a game path, load the core that supports it.
 *
 * Cores are tried in the order of SDL_Libretro_FindCoresForContent(): those
 * supporting the extension, ones whose database names a folder the content is
 * in (like "Nintendo - Game Boy") first, then the folder alone when no core
 * supports the extension. Ties go by core library order (sorted by core name,
 * then path; see SDL_Libretro_SetCoreDirectory()), and the first that loads
 * wins.
 *
 * @param gamePath the content path; for content inside an archive, its path there.
 * @param archivePath the OS path of the archive holding the content, or NULL.
 * @return the library entry of the loaded core, or NULL on failure.
 */
static const SDL_Libretro_CoreInfo* SDL_Libretro_LoadCoreForGame(SDL_Libretro* lr, const char* gamePath, const char* archivePath) {
    if (!lr || !gamePath) {
        SDL_SetError("[SDL_Libretro] No core loaded, and no content to pick one by");
        return NULL;
    }

    const SDL_Libretro_CoreInfo** cores = (const SDL_Libretro_CoreInfo**)SDL_malloc((lr->coreLibraryCount + 1) * sizeof(*cores));
    if (!cores) return NULL;
    int count = SDL_Libretro_FindCoresForContent(lr, gamePath, archivePath, cores, NULL);
    const SDL_Libretro_CoreInfo* loaded = NULL;
    for (int i = 0; !loaded && i < count; i++) {
        if (SDL_Libretro_LoadCore(lr, cores[i]->path)) {
            loaded = cores[i];
            lr->core.autoSelected = true;
        }
    }
    SDL_free((void*)cores);

    // When a core claimed the content but failed to load, its error says why.
    if (count == 0) {
        const char* extension = SDL_Libretro_GetExtension(gamePath);
        if (extension[0] == '\0') {
            SDL_SetError("[SDL_Libretro] Game path '%s' has no file extension", gamePath);
        }
        else {
            SDL_SetError("[SDL_Libretro] No core found for extension '%s'", extension);
        }
    }
    return loaded;
}

/**
 * @internal
 * Wire the core's audio/video/input callbacks.
 *
 * The symbols must be loaded prior.
 */
static void SDL_Libretro_SetCoreCallbacks(SDL_Libretro* lr) {
    if (!lr) return;
    if (lr->core.symbols.retro_set_video_refresh) lr->core.symbols.retro_set_video_refresh(SDL_Libretro_VideoRefresh);
    if (lr->core.symbols.retro_set_audio_sample) lr->core.symbols.retro_set_audio_sample(SDL_Libretro_AudioSample);
    if (lr->core.symbols.retro_set_audio_sample_batch) lr->core.symbols.retro_set_audio_sample_batch(SDL_Libretro_AudioSampleBatch);
    if (lr->core.symbols.retro_set_input_poll) lr->core.symbols.retro_set_input_poll(SDL_Libretro_InputPoll);
    if (lr->core.symbols.retro_set_input_state) lr->core.symbols.retro_set_input_state(SDL_Libretro_InputState);
}

/**
 * Once the core is loaded, we can finalize loading.
 *
 * Set up the Audio Video information, initialize it if available, and
 * allocate the rewind buffer.
 */
static bool SDL_Libretro_FinishGameLoad(SDL_Libretro* lr) {
    lr->core.gameLoaded = true;
    lr->core.frameRun = false;

    // Mouse motion from before the game was loaded isn't meant for it.
    SDL_Libretro_ResetMouseAccumulators(lr);

    // Re-apply the app's port devices; cores expect them after retro_load_game().
    for (unsigned port = 0; port < SDL_LIBRETRO_MAX_USERS; port++) {
        if (lr->core.portDeviceMap[port] != RETRO_DEVICE_JOYPAD) {
            lr->core.symbols.retro_set_controller_port_device(port, lr->core.portDeviceMap[port]);
        }
    }

    // Restore the game's battery save before it first runs.
    SDL_Libretro_AutoLoadSRAM(lr);

    // Grab the Audio/Video data.
    struct retro_system_av_info avInfo = {0};
    lr->core.symbols.retro_get_system_av_info(&avInfo);
    lr->core.width = avInfo.geometry.base_width;
    lr->core.height = avInfo.geometry.base_height;
    lr->core.reportedWidth = lr->core.width;
    lr->core.reportedHeight = lr->core.height;
    lr->core.fps = avInfo.timing.fps;
    lr->core.sampleRate = avInfo.timing.sample_rate;
    lr->core.aspectRatio = avInfo.geometry.aspect_ratio;

    // Failed video initialization should not fail loading the game. Video is
    // deferred until a renderer is set via SDL_Libretro_SetRenderer().
    if (lr->renderer && !SDL_Libretro_InitVideo(lr)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_VIDEO, "[SDL_Libretro] Video failed to initialize: %s", SDL_GetError());
    }

    // A missing device shouldn't stop the game from running; it plays silently
    // until the game is loaded again.
    if (!SDL_Libretro_InitAudio(lr)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_AUDIO, "[SDL_Libretro] Audio failed to initialize: %s", SDL_GetError());
    }

    SDL_Log("[SDL_Libretro] Game loaded: %s [%ux%u @ %.2ffps]", lr->core.contentName, lr->core.width, lr->core.height, lr->core.fps);

    // Allocate the rewind buffer now that the serialize size is known. A core
    // that doesn't report one yet gets it on a later capture instead.
    if (lr->rewindEnabled && !lr->rewindReference && SDL_Libretro_GetStateSize(lr) > 0) {
        SDL_Libretro_RewindAllocate(lr);
    }

    SDL_Libretro_PushEvent(lr, SDL_EVENT_LIBRETRO_GAME_LOADED, lr->core.contentName);

    return true;
}

/**
 * @internal
 * Whether the content at `path` exists, as the core would see it.
 */
static bool SDL_Libretro_ContentExists(const SDL_Libretro* lr, const char* path) {
    // Look through the VFS the core will use, which also sees PhysFS mounts.
    if (lr->vfs_interface.stat) {
        return (lr->vfs_interface.stat(path, NULL) & RETRO_VFS_STAT_IS_VALID) != 0;
    }
    return SDL_GetPathInfo(path, NULL);
}

/**
 * @internal
 * Shared tail of SDL_Libretro_LoadGame() and SDL_Libretro_LoadGame_IO().
 *
 * Takes ownership of `fileData` (content bytes already read from an IOStream;
 * NULL to read them from `gamePath` when the core wants a data buffer). The
 * content identity (name, dir, ext) comes from `identityPath` when it's not
 * NULL, otherwise from `gamePath`; `namePath`, when not NULL, overrides just
 * the name, and `archiveFile` marks content inside an archive on disk (see
 * SDL_Libretro_SetContentIdentity()). The core must already be loaded.
 */
static bool SDL_Libretro_LoadGameCommon(SDL_Libretro* lr, const char* gamePath, const char* identityPath, const char* namePath, const char* archiveFile, void* fileData, size_t fileSize) {
    // Check what can be checked before unloading anything, so a request that's
    // bound to fail leaves the running game alone.

    // A core that didn't opt into no-content (SET_SUPPORT_NO_GAME) can't run without a game.
    if (!gamePath && SDL_Libretro_IsGameRequired(lr)) {
        SDL_free(fileData);
        SDL_SetError("[SDL_Libretro] This core requires content");
        return false;
    }

    // The content has to be there: read the bytes for cores that want them,
    // or make sure the file exists for cores that want its path.
    if (gamePath && !fileData) {
        if (!SDL_Libretro_ContentNeedsFullpath(lr, SDL_Libretro_GetExtension(identityPath ? identityPath : gamePath))) {
            fileData = SDL_LoadFile(gamePath, &fileSize);
            if (!fileData) {
                SDL_SetError("[SDL_Libretro] Failed to load game file '%s'", gamePath);
                return false;
            }
        }
        else if (!SDL_Libretro_ContentExists(lr, gamePath)) {
            SDL_SetError("[SDL_Libretro] Game file '%s' not found", gamePath);
            return false;
        }
    }

    // Switching content: unload any game that's already running first.
    SDL_Libretro_UnloadGame(lr);

    struct retro_game_info gameInfo = {0};
    bool persistData = false;

    // Cleared here so a no-content load leaves GET_GAME_INFO_EXT invalid.
    SDL_memset(&lr->core.gameInfoExt, 0, sizeof(lr->core.gameInfoExt));

    if (gamePath) {
        const char* ext = SDL_Libretro_SetContentIdentity(lr, gamePath, identityPath, namePath, archiveFile);

        bool needFullpath = SDL_Libretro_ContentNeedsFullpath(lr, ext);
        persistData = SDL_Libretro_ContentPersistData(lr, ext);

        gameInfo.path = lr->core.contentPath;

        if (!needFullpath) {
            if (!fileData) {
                fileData = SDL_LoadFile(gamePath, &fileSize);
                if (!fileData) {
                    SDL_SetError("[SDL_Libretro] Failed to load game file '%s'", gamePath);
                    SDL_Libretro_ResetContentState(lr);
                    return false;
                }
            }
            gameInfo.data = fileData;
            gameInfo.size = fileSize;
        }
        else if (fileData) {
            // The core wants a path, not bytes; drop a pre-read buffer.
            SDL_free(fileData);
            fileData = NULL;
        }

        // The string fields are set above; fill in the content buffer.
        lr->core.gameInfoExt.data = gameInfo.data;
        lr->core.gameInfoExt.size = gameInfo.size;
        lr->core.gameInfoExt.persistent_data = persistData;
    }
    else if (fileData) {
        SDL_free(fileData);
        fileData = NULL;
    }

    SDL_Libretro_SetCoreCallbacks(lr);

    bool result = lr->core.symbols.retro_load_game(gamePath ? &gameInfo : NULL);

    // The gameInfoExt.data owns the content buffer. Persistent content keeps it until unload, otherwise the data is only valid for the duration of the load, so free it now and clear the (now dangling) pointer.
    if (fileData && !(persistData && result)) {
        SDL_free(fileData);
        lr->core.gameInfoExt.data = NULL;
        lr->core.gameInfoExt.size = 0;
    }

    if (!result) {
        SDL_Libretro_ResetFailedLoad(lr);
        SDL_SetError("[SDL_Libretro] Core failed to load the game");
        return false;
    }

    SDL_Libretro_FinishGameLoad(lr);
    return true;
}

/**
 * @internal
 * Unload a core that was auto-selected for earlier content when it doesn't
 * fit the new content, so the load that follows picks one again.
 *
 * The core goes only when SDL_Libretro_LoadCoreForGame() loaded it, it
 * doesn't list the content's extension, and the library's first choice for
 * the content is another core. A core the application loaded with
 * SDL_Libretro_LoadCore() is always kept.
 *
 * Only the public loaders call this, before they choose a core. The loads the
 * archive loader makes for content it picked a core for never come here.
 */
static void SDL_Libretro_DropStaleAutoCore(SDL_Libretro* lr, const char* gamePath) {
    if (!lr->core.autoSelected || SDL_Libretro_ExtensionInList(SDL_Libretro_GetExtension(gamePath), lr->core.validExtensions)) {
        return;
    }

    const SDL_Libretro_CoreInfo** cores = (const SDL_Libretro_CoreInfo**)SDL_malloc((lr->coreLibraryCount + 1) * sizeof(*cores));
    if (!cores) return;
    int count = SDL_Libretro_FindCoresForContent(lr, gamePath, NULL, cores, NULL);
    bool other = count > 0 && SDL_strcmp(cores[0]->path, lr->core.corePath) != 0;
    SDL_free((void*)cores);

    if (other) {
        SDL_Libretro_UnloadCore(lr);
    }
}

/**
 * Plain file loader: load a game straight from an OS path, no archive handling.
 *
 * This is the non-dispatching core of SDL_Libretro_LoadGame(). The archive
 * loader (SDL_Libretro_PhysFS_LoadGame) falls back here rather than into the
 * public entry point, so archive routing can never recurse.
 */
static bool SDL_Libretro_LoadGameFile(SDL_Libretro* lr, const char* gamePath) {
    // Try to find what can be loaded with it.
    if (!SDL_Libretro_IsCoreReady(lr) && !SDL_Libretro_LoadCoreForGame(lr, gamePath, NULL)) {
        return false;
    }

    return SDL_Libretro_LoadGameCommon(lr, gamePath, NULL, NULL, NULL, NULL, 0);
}

/**
 * Loads a game at the given path.
 *
 * When SDL_LIBRETRO_ENABLE_PHYSFS is enabled, a `.zip` path is routed through
 * SDL_Libretro_PhysFS_LoadGame() automatically.
 *
 * Pass a NULL gamePath to start the loaded core without content. This only
 * works for cores that report RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME (see
 * SDL_Libretro_IsGameRequired()); otherwise it fails and SDL_GetError() says
 * the core requires content. A core must already be loaded, as there is no
 * extension to pick one by.
 *
 * When no core is loaded, one is picked from the core library by the content
 * (see SDL_Libretro_FindCoresForContent()) and loaded first. A core picked
 * that way is swapped for another when later content has an extension it
 * doesn't list and the library has a core for it. A core loaded with
 * SDL_Libretro_LoadCore() is never swapped: it's handed whatever content it's
 * given. Content inside an archive always goes to the core that's loaded.
 *
 * @param lr the libretro context.
 * @param gamePath the path of the content to load, or NULL for no content.
 * @returns true when the game is running; call SDL_GetError() for more information on failure.
 *
 * @see SDL_Libretro_IsGameRequired()
 * @see SDL_Libretro_UnloadGame()
 * @see SDL_Libretro_SetRenderer()
 * @see SDL_Libretro_PhysFS_LoadGame()
 */
#if defined(SDL_LIBRETRO_ENABLE_PHYSFS) && !defined(SDL_LIBRETRO_DISABLE_PHYSFS)
// Defined in SDL_libretro_physfs.h.
static bool SDL_Libretro_PhysFS_IsArchive(const char* path);
#endif

bool SDL_Libretro_LoadGame(SDL_Libretro* lr, const char* gamePath) {
    if (!lr) return false;

#if defined(SDL_LIBRETRO_ENABLE_PHYSFS) && !defined(SDL_LIBRETRO_DISABLE_PHYSFS)
    // Route archives through the PhysFS loader. It only ever falls back to
    // SDL_Libretro_LoadGameFile(), never this dispatcher, so there is no loop.
    if (SDL_Libretro_PhysFS_IsArchive(gamePath)) {
        return SDL_Libretro_PhysFS_LoadGame(lr, gamePath);
    }
#endif

    // A core picked for earlier content makes way for one that fits this
    // content. Content that isn't there keeps it, so the failing load leaves
    // the running game alone.
    if (gamePath && SDL_Libretro_ContentExists(lr, gamePath)) {
        SDL_Libretro_DropStaleAutoCore(lr, gamePath);
    }

    return SDL_Libretro_LoadGameFile(lr, gamePath);
}

/**
 * @internal
 * Get the frontend's temp directory, creating it if needed.
 *
 * It's "<save directory>/tmp/", falling back to "<pref path>/tmp/", then
 * "<base path>/tmp/".
 *
 * @returns true when the directory exists, with its path in `dir`.
 */
static bool SDL_Libretro_GetTempDirectory(SDL_Libretro* lr, char* dir, size_t dirSize) {
    const char* saveDir = SDL_Libretro_GetSaveDirectory(lr);
    if (saveDir && saveDir[0]) {
        SDL_snprintf(dir, dirSize, "%s/tmp/", saveDir);
    }
    else if (SDL_Libretro_GetPrefDirectory(dir, dirSize)) {
        SDL_strlcat(dir, "/tmp/", dirSize);
    }
    else {
        const char* base = SDL_GetBasePath();
        SDL_snprintf(dir, dirSize, "%stmp/", base ? base : "./");
    }
    if (!SDL_CreateDirectory(dir)) {
        return SDL_SetError("[SDL_Libretro] Failed to create temp directory '%s': %s", dir, SDL_GetError());
    }
    return true;
}

/**
 * @internal
 * SDL_EnumerateDirectory() callback for SDL_Libretro_RemoveTree().
 */
static SDL_EnumerationResult SDLCALL SDL_Libretro_RemoveTreeEntry(void* userdata, const char* dirname, const char* fname) {
    (void)userdata;
    char path[SDL_LIBRETRO_MAX_PATH];
    size_t len = SDL_strlen(dirname);
    bool slash = len > 0 && (dirname[len - 1] == '/' || dirname[len - 1] == '\\');
    SDL_snprintf(path, sizeof(path), "%s%s%s", dirname, slash ? "" : "/", fname);
    SDL_PathInfo info;
    if (SDL_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_DIRECTORY) {
        SDL_EnumerateDirectory(path, SDL_Libretro_RemoveTreeEntry, NULL);
    }
    SDL_RemovePath(path);
    return SDL_ENUM_CONTINUE;
}

/**
 * @internal
 * Remove a directory and everything in it.
 */
static void SDL_Libretro_RemoveTree(const char* path) {
    SDL_EnumerateDirectory(path, SDL_Libretro_RemoveTreeEntry, NULL);
    SDL_RemovePath(path);
}

/**
 * @internal
 * Spill a stream to a new file in the frontend's temp directory.
 *
 * The temp directory comes from SDL_Libretro_GetTempDirectory(). The file keeps
 * the file name of `path` (uniquified with a "-<n>" suffix if it's taken), so
 * cores that look at the name or extension see the original. The caller owns
 * the file and must remove it once it's no longer needed.
 *
 * @param lr the libretro context.
 * @param src the stream to read.
 * @param path the path the content is known by; only its file name is used.
 * @param closeio if true, close `src` before returning, even on failure.
 * @param tempPath receives the path of the written file.
 * @param tempPathSize the size of `tempPath` in bytes.
 * @returns true when the file was written.
 */
static bool SDL_Libretro_SpillToTempFile(SDL_Libretro* lr, SDL_IOStream* src, const char* path, bool closeio, char* tempPath, size_t tempPathSize) {
    // Read the content first, so the stream is handled on every path.
    size_t fileSize = 0;
    void* fileData = SDL_LoadFile_IO(src, &fileSize, closeio);
    if (!fileData) return false;

    char name[SDL_LIBRETRO_MAX_PATH];
    if (!path || SDL_Libretro_GetFileName(name, sizeof(name), path, true) == 0) {
        SDL_strlcpy(name, "content.bin", sizeof(name));
    }

    // Pick the temp directory and make sure it exists.
    char dir[SDL_LIBRETRO_MAX_PATH];
    if (!SDL_Libretro_GetTempDirectory(lr, dir, sizeof(dir))) {
        SDL_free(fileData);
        return false;
    }

    // Find a file name in the directory that doesn't exist yet.
    SDL_snprintf(tempPath, tempPathSize, "%s%s", dir, name);
    const char* dot = SDL_strrchr(name, '.');
    int stemLen = dot ? (int)(dot - name) : (int)SDL_strlen(name);
    for (int attempt = 1; SDL_GetPathInfo(tempPath, NULL); attempt++) {
        if (attempt > 99) {
            SDL_SetError("[SDL_Libretro] Could not find a free file name for '%s' in '%s'", name, dir);
            SDL_free(fileData);
            return false;
        }
        SDL_snprintf(tempPath, tempPathSize, "%s%.*s-%d%s", dir, stemLen, name, attempt, dot ? dot : "");
    }

    bool saved = SDL_SaveFile(tempPath, fileData, fileSize);
    SDL_free(fileData);
    if (!saved) {
        SDL_SetError("[SDL_Libretro] Failed to save content to '%s'", tempPath);
        return false;
    }
    return true;
}

/**
 * @internal
 * SDL_Libretro_LoadGame_IO() with the core already settled: loads one for
 * `path` only when there is none. The archive loader comes in here.
 */
static bool SDL_Libretro_LoadGameStream(SDL_Libretro* lr, SDL_IOStream* src, const char* path, bool closeio) {
    // Try to find what can be loaded with it.
    if (!SDL_Libretro_IsCoreReady(lr) && !SDL_Libretro_LoadCoreForGame(lr, path, NULL)) {
        if (closeio) SDL_CloseIO(src);
        return false;
    }

    // The raw-case extension drives the need_fullpath resolution.
    if (!SDL_Libretro_ContentNeedsFullpath(lr, SDL_Libretro_GetExtension(path))) {
        // Byte-oriented content: hand the stream contents to the core.
        size_t fileSize = 0;
        void* fileData = SDL_LoadFile_IO(src, &fileSize, closeio);
        if (!fileData) return false;
        return SDL_Libretro_LoadGameCommon(lr, path, NULL, NULL, NULL, fileData, fileSize);
    }

    // The core wants a real file: spill the stream to the temp directory and
    // load from there. The content keeps the identity of `path`, so save files
    // are named after it rather than the temp file.
    char tempPath[SDL_LIBRETRO_MAX_PATH];
    if (!SDL_Libretro_SpillToTempFile(lr, src, path, closeio, tempPath, sizeof(tempPath))) {
        return false;
    }

    // Reloading the running content spills beside its own temp file. Now that
    // the spill can't fail anymore, unload the game and take over its name, as
    // cores can name their own files after it.
    char name[SDL_LIBRETRO_MAX_PATH];
    char previousPath[SDL_LIBRETRO_MAX_PATH];
    SDL_strlcpy(previousPath, lr->core.contentTempPath, sizeof(previousPath));
    if (previousPath[0] != '\0' && SDL_Libretro_GetFileName(name, sizeof(name), path, true) > 0) {
        const char* previousName = SDL_strrchr(previousPath, '/');
        if (SDL_strcmp(previousName ? previousName + 1 : previousPath, name) == 0) {
            SDL_Libretro_UnloadGame(lr);
            if (!SDL_GetPathInfo(previousPath, NULL) && SDL_RenamePath(tempPath, previousPath)) {
                SDL_strlcpy(tempPath, previousPath, sizeof(tempPath));
            }
        }
    }

    // The temp path is recorded only after the load, so the UnloadGame inside
    // SDL_Libretro_LoadGameCommon() doesn't remove the file it's about to use.
    bool result = SDL_Libretro_LoadGameCommon(lr, tempPath, path, NULL, NULL, NULL, 0);
    if (result) {
        SDL_strlcpy(lr->core.contentTempPath, tempPath, sizeof(lr->core.contentTempPath));
    }
    else {
        SDL_RemovePath(tempPath);
    }
    return result;
}

/**
 * Loads a game from an SDL_IOStream.
 *
 * Stream content into memory, and hand it to the core. The `path` only
 * provides the content identity (name, extension, save path, etc). When
 * the core requires a full path (need_fullpath), the stream is saved to a
 * temp directory ("<save directory>/tmp") and loaded from there, while the
 * content keeps the identity of `path`. The file is removed when the game
 * unloads.
 *
 * Archives aren't routed through PhysFS here, so a .zip is handed to the core
 * as-is. Use SDL_Libretro_PhysFS_LoadGame_IO() to load content from inside one.
 *
 * The core is picked by `path`, as in SDL_Libretro_LoadGame().
 *
 * @param lr the libretro context.
 * @param src the stream to read the content from.
 * @param path the path the content is known by. Could be a virtual path
 * if the loading from an archive.
 * @param closeio if true, close `src` before returning, even on failure.
 * @returns true when the game is running; call SDL_GetError() for more information on failure.
 *
 * @see SDL_Libretro_LoadGame()
 * @see SDL_Libretro_PhysFS_LoadGame_IO()
 */
bool SDL_Libretro_LoadGame_IO(SDL_Libretro* lr, SDL_IOStream* src, const char* path, bool closeio) {
    if (!lr || !src || !path) {
        if (src && closeio) SDL_CloseIO(src);
        return SDL_InvalidParamError("src, path");
    }

    // A core picked for earlier content makes way for one that fits this content.
    SDL_Libretro_DropStaleAutoCore(lr, path);

    return SDL_Libretro_LoadGameStream(lr, src, path, closeio);
}

/**
 * Load multi-ROM subsystem content by its numeric subsystem id.
 *
 * Equivalent to SDL_Libretro_LoadGameSpecial() but selects the subsystem by the
 * id the core assigned it rather than by ident or description.
 *
 * @param lr the libretro instance.
 * @param subsystemId the id of the subsystem to load.
 * @param paths the content file paths, one per ROM the subsystem expects.
 * @param numPaths the number of entries in `paths`; must be greater than 0.
 * @returns true on success; false if the id is unknown, the arguments are
 *          invalid, the paths don't match the ROMs the subsystem expects, a
 *          file fails to load, or the core rejects the content. Only a
 *          rejection by the core unloads the game that was running.
 *
 * @see SDL_Libretro_LoadGameSpecial
 */
bool SDL_Libretro_LoadGameSpecialById(SDL_Libretro* lr, unsigned subsystemId, const char** paths, unsigned numPaths) {
    if (!SDL_Libretro_IsCoreReady(lr) || !paths || numPaths == 0) {
        SDL_SetError("[SDL_Libretro] Invalid arguments for LoadGameSpecial");
        return false;
    }

    // Find the subsystem info to determine per-ROM need_fullpath.
    const struct retro_subsystem_info* subsys = SDL_Libretro_GetSubsystemById(lr, subsystemId);
    if (!subsys) {
        SDL_SetError("[SDL_Libretro] Unknown subsystem id %u", subsystemId);
        return false;
    }

    // The paths must fit the ROMs the subsystem declares, with every required
    // one given, or the core only rejects them with no hint why.
    unsigned requiredCount = 0;
    bool missingRequired = false;
    for (unsigned i = 0; i < subsys->num_roms; i++) {
        if (subsys->roms[i].required) {
            requiredCount++;
            missingRequired = missingRequired || i >= numPaths || !paths[i];
        }
    }
    if (numPaths > subsys->num_roms || missingRequired) {
        SDL_SetError("[SDL_Libretro] Subsystem '%s' expects %u ROM(s) (%u required), got %u", subsys->desc ? subsys->desc : (subsys->ident ? subsys->ident : ""), subsys->num_roms, requiredCount, numPaths);
        return false;
    }

    // Build the game info with the given data. The files are read before the
    // running game is unloaded, so a missing one leaves it running.
    struct retro_game_info* gameInfos = (struct retro_game_info*)SDL_calloc(numPaths, sizeof(struct retro_game_info));
    void** fileBuffers = (void**)SDL_calloc(numPaths, sizeof(void*));
    // Allocated up front too, so running out of memory leaves the running game alone.
    struct retro_game_info_ext* extArray = (struct retro_game_info_ext*)SDL_calloc(numPaths, sizeof(struct retro_game_info_ext));
    if (!gameInfos || !fileBuffers || !extArray) {
        SDL_free(gameInfos);
        SDL_free(fileBuffers);
        SDL_free(extArray);
        SDL_SetError("[SDL_Libretro] Allocation failed");
        return false;
    }

    for (unsigned i = 0; i < numPaths; i++) {
        if (!paths[i]) continue;
        gameInfos[i].path = paths[i];

        bool needFullpath = lr->core.needFullpath;
        if (i < subsys->num_roms) {
            needFullpath = subsys->roms[i].need_fullpath;
        }

        if (!needFullpath) {
            size_t fileSize = 0;
            fileBuffers[i] = SDL_LoadFile(paths[i], &fileSize);
            if (!fileBuffers[i]) {
                SDL_SetError("[SDL_Libretro] Failed to load file '%s'", paths[i]);
                for (unsigned j = 0; j < i; j++) SDL_free(fileBuffers[j]);
                SDL_free(fileBuffers);
                SDL_free(gameInfos);
                SDL_free(extArray);
                return false;
            }
            gameInfos[i].data = fileBuffers[i];
            gameInfos[i].size = fileSize;
        }
        else if (!SDL_Libretro_ContentExists(lr, paths[i])) {
            SDL_SetError("[SDL_Libretro] File '%s' not found", paths[i]);
            for (unsigned j = 0; j < i; j++) SDL_free(fileBuffers[j]);
            SDL_free(fileBuffers);
            SDL_free(gameInfos);
            SDL_free(extArray);
            return false;
        }
    }

    SDL_Libretro_UnloadGame(lr);

    // Populate the game info from the primary path, so
    // GET_GAME_INFO_EXT is valid while loading the game.
    SDL_memset(&lr->core.gameInfoExt, 0, sizeof(lr->core.gameInfoExt));
    if (paths[0]) {
        SDL_Libretro_SetContentIdentity(lr, paths[0], NULL, NULL, NULL);
        lr->core.gameInfoExt.data = gameInfos[0].data;
        lr->core.gameInfoExt.size = gameInfos[0].size;
        lr->core.gameInfoExt.persistent_data = false;
    }
    else {
        SDL_strlcpy(lr->core.contentName, lr->core.libraryName, sizeof(lr->core.contentName));
    }

    // GET_GAME_INFO_EXT hands subsystem cores one entry per content file, in subsystem order. Files that weren't given keep a NULL full_path.
    SDL_Libretro_FreeGameInfoExtArray(lr);
    lr->core.gameInfoExtArray = extArray;
    lr->core.gameInfoExtCount = numPaths;
    for (unsigned i = 0; i < numPaths; i++) {
        SDL_Libretro_FillGameInfoExt(&lr->core.gameInfoExtArray[i], paths[i]);
        lr->core.gameInfoExtArray[i].data = gameInfos[i].data;
        lr->core.gameInfoExtArray[i].size = gameInfos[i].size;
        lr->core.gameInfoExtArray[i].persistent_data = false;
    }

    SDL_Libretro_SetCoreCallbacks(lr);

    bool result = lr->core.symbols.retro_load_game_special(subsystemId, gameInfos, numPaths);

    // The frontend owns the ROM buffers for the load only, free them
    // and drop gameInfoExt.
    for (unsigned i = 0; i < numPaths; i++) SDL_free(fileBuffers[i]);
    SDL_free(fileBuffers);
    SDL_free(gameInfos);
    lr->core.gameInfoExt.data = NULL;
    lr->core.gameInfoExt.size = 0;
    for (unsigned i = 0; i < lr->core.gameInfoExtCount; i++) {
        lr->core.gameInfoExtArray[i].data = NULL;
        lr->core.gameInfoExtArray[i].size = 0;
    }

    if (!result) {
        SDL_Libretro_ResetFailedLoad(lr);
        SDL_SetError("[SDL_Libretro] Core failed to load the special game");
        return false;
    }

    SDL_Libretro_FinishGameLoad(lr);
    return true;
}

/**
 * Loads multi-ROM subsystem content (e.g. Super Game Boy, Sufami Turbo).
 *
 * The subsystem is chosen by matching `subsystem` against each registered
 * subsystem's ident or human-readable description. The `paths` map positionally
 * to that subsystem's ROMs; each ROM whose descriptor sets need_fullpath is
 * passed by path, otherwise the file is read into memory and handed to the core.
 *
 * @param lr the libretro instance.
 * @param subsystem the subsystem ident or description to load.
 * @param paths the content file paths, one per ROM the subsystem expects.
 * @param numPaths the number of entries in `paths`; must be greater than 0.
 * @returns true on success; false if the subsystem is unknown, the arguments
 *          are invalid, a file fails to load, or the core rejects the content.
 *
 * @see SDL_Libretro_LoadGameSpecialById
 */
bool SDL_Libretro_LoadGameSpecial(SDL_Libretro* lr, const char* subsystem, const char** paths, unsigned numPaths) {
    // Match by ident or human-readable description.
    const struct retro_subsystem_info* subsys = SDL_Libretro_GetSubsystemByName(lr, subsystem);
    if (!subsys) {
        SDL_SetError("[SDL_Libretro] Unknown subsystem '%s'", subsystem ? subsystem : "(null)");
        return false;
    }
    return SDL_Libretro_LoadGameSpecialById(lr, subsys->id, paths, numPaths);
}

/**
 * Unloads the actively loaded game.
 *
 * The core stays loaded.
 *
 * @param lr the libretro context. NULL, or no game loaded, is ignored.
 *
 * @see SDL_Libretro_UnloadCore()
 */
void SDL_Libretro_UnloadGame(SDL_Libretro* lr) {
    if (!lr || !lr->core.gameLoaded) return;

    // Keep the game's battery save while the core still has it.
    SDL_Libretro_AutoSaveSRAM(lr);
    // Persist the settings and core options while the game's still running.
    SDL_Libretro_SaveConfig(lr);

    // Unload the game before closing audio and video.
    lr->core.symbols.retro_unload_game();
    lr->core.gameLoaded = false;
    lr->core.frameRun = false;
    // The memory map points into the game's memory, which the core just freed.
    SDL_Libretro_FreeMemoryMap(lr);
    // A shutdown request was for the game that's now gone.
    lr->core.shutdown = false;
    SDL_Libretro_ResetContentState(lr);
    SDL_Libretro_StopRumble(lr);

    // Restart the run loop for the next game. Rewinding needs this game's
    // buffer, so it falls back to normal speed; pause and fast-forward stay.
    if (lr->core.speed < 0.0f) lr->core.speed = 1.0f;
    lr->core.lastTickNS = 0;
    lr->core.speedAccumulator = 0.0;
    lr->core.singleSampleCount = 0;

    SDL_Libretro_RewindFree(lr);
    SDL_Libretro_CloseAudio(lr);
    SDL_Libretro_CloseVideo(lr);
    SDL_Libretro_PhysFS_ClearMount(lr);
    SDL_Log("[SDL_Libretro] Game unloaded");

    SDL_Libretro_PushEvent(lr, SDL_EVENT_LIBRETRO_GAME_UNLOADED, NULL);
}

/**
 * Indicates whether a game is loaded and running.
 *
 * This is also true for a core started without content.
 *
 * @param lr the libretro context.
 * @returns true when a game is loaded, false otherwise or when lr is NULL.
 *
 * @see SDL_Libretro_LoadGame()
 * @see SDL_Libretro_IsCoreReady()
 */
bool SDL_Libretro_IsGameReady(const SDL_Libretro* lr) {
    return lr && lr->core.gameLoaded;
}

/**
 * Indicates whether the loaded core needs content to run.
 *
 * Cores opt into running without content with
 * RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME, after which SDL_Libretro_LoadGame()
 * accepts a NULL path. The core's own report is used rather than the
 * supports_no_game flag in its .info file.
 *
 * @param lr the libretro context.
 * @returns false when the loaded core can start without content, true otherwise (including when no core is loaded); false when lr is NULL.
 *
 * @see SDL_Libretro_LoadGame()
 */
bool SDL_Libretro_IsGameRequired(const SDL_Libretro* lr) {
    return lr && !lr->core.supportNoGame;
}

#endif /* SDL_LIBRETRO_CONTENT_IMPL_ONCE */
