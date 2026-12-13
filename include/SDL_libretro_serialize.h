/**
 * SDL_libretro - save states, core memory (SRAM/RTC/...), and rewind
 *
 * @file SDL_libretro_serialize.h
 */

#if defined(SDL_LIBRETRO_IMPLEMENTATION) && !defined(SDL_LIBRETRO_SERIALIZE_IMPL_ONCE)
#define SDL_LIBRETRO_SERIALIZE_IMPL_ONCE

#ifdef __DOXYGEN
/**
 * Compile-time switch that enables the delta compression for the rewind buffer.
 *
 * Undefined by default, rewind stores each snapshot as a full serialized state, so capture is a single fixed-size copy and a step back is a single copy back. Define this before including the implementation to instead store an RLE-compressed XOR delta between consecutive states: a single full reference state is kept, each entry holds only the bytes that changed, and a step back XORs the delta into the reference to reconstruct the previous state.
 *
 * This trades CPU for memory. Deltas dramatically shrink the per-frame footprint when little changes frame to frame (so the frame-count and byte-budget limits buy a far longer rewind window), at the cost of an encode pass on every capture and a decode pass on every step. For multi-megabyte states (e.g. PSX) that extra scan is the dominant capture cost, so leave it off when memory is ample and capture latency matters.
 *
 * @see SDL_Libretro_SetRewindEnabled()
 * @see SDL_LIBRETRO_REWIND_DEFAULT_MAX_BYTES
 */
#define SDL_LIBRETRO_ENABLE_REWIND_DELTA
#endif


#ifndef SDL_LIBRETRO_REWIND_DEFAULT_MAX_BYTES
/**
 * Default ceiling on the encoded rewind history (delta data only), in bytes.
 *
 * Caps worst-case memory for cores with a large or incompressible serialize size, where the frame-count limit alone could otherwise grow the buffer to gigabytes. Override per build, or at runtime via SDL_Libretro_SetRewindMemoryLimit().
 */
#define SDL_LIBRETRO_REWIND_DEFAULT_MAX_BYTES ((size_t)256 * 1024 * 1024)
#endif

// Save Files

/**
 * @internal
 * Open a temporary file next to `file` to write a save into.
 *
 * Saves are written to "<file>.tmp" and only renamed over `file` by
 * SDL_Libretro_CommitSaveFile() once they're complete, so a failed save
 * leaves the previous one intact.
 *
 * @param file the save file that will be replaced.
 * @param tempPath receives the temporary file's path.
 * @param tempPathSize the size of `tempPath`.
 * @returns the stream to write to, or NULL with SDL_GetError() set.
 */
static SDL_IOStream* SDL_Libretro_OpenSaveFile(const char* file, char* tempPath, size_t tempPathSize) {
    if ((size_t)SDL_snprintf(tempPath, tempPathSize, "%s.tmp", file) >= tempPathSize) {
        SDL_SetError("[SDL_Libretro] Save path is too long: %s", file);
        return NULL;
    }
    return SDL_IOFromFile(tempPath, "wb");
}

/**
 * @internal
 * Close a stream from SDL_Libretro_OpenSaveFile() and, if everything was
 * written, move it into place over `file`. Otherwise the temporary file is
 * removed and `file` is left untouched.
 *
 * @param io the stream from SDL_Libretro_OpenSaveFile(); always closed.
 * @param written whether the whole save was written to `io`.
 * @param tempPath the temporary file's path.
 * @param file the save file to replace.
 * @returns true when `file` now holds the new save.
 */
static bool SDL_Libretro_CommitSaveFile(SDL_IOStream* io, bool written, const char* tempPath, const char* file) {
    // Writers like SDL_IOprintf() don't all report failures, but the stream
    // remembers them; and closing flushes, so a full disk can fail there too.
    bool ok = written && SDL_GetIOStatus(io) != SDL_IO_STATUS_ERROR;
    ok = SDL_CloseIO(io) && ok;
    if (ok && !SDL_RenamePath(tempPath, file)) {
        ok = false;
    }
    if (!ok) {
        SDL_RemovePath(tempPath);
    }
    return ok;
}

// Disk Control

/**
 * Returns the number of disk images available to the loaded core.
 *
 * @param lr The libretro instance.
 * @return The number of disk images, or 0 if disk control is not available.
 */
unsigned SDL_Libretro_GetDiskCount(const SDL_Libretro* lr) {
    if (!SDL_Libretro_IsGameReady(lr) || !lr->core.disk_control.get_num_images) return 0;
    return lr->core.disk_control.get_num_images();
}

/**
 * Returns the index of the currently inserted disk image.
 *
 * @param lr The libretro instance.
 * @return The current disk index, or 0 if disk control is not available.
 */
unsigned SDL_Libretro_GetDiskIndex(const SDL_Libretro* lr) {
    if (!SDL_Libretro_IsGameReady(lr) || !lr->core.disk_control.get_image_index) return 0;
    return lr->core.disk_control.get_image_index();
}

/**
 * Sets the disk image index to insert into the emulated drive.
 *
 * The disk tray must be ejected before calling this function.
 *
 * @param lr The libretro instance.
 * @param index The zero-based disk image index.
 * @return true on success, false if the core rejected the change or disk control is not available.
 */
bool SDL_Libretro_SetDiskIndex(SDL_Libretro* lr, unsigned index) {
    if (!SDL_Libretro_IsGameReady(lr) || !lr->core.disk_control.set_image_index) {
        SDL_SetError("[SDL_Libretro] Disk control not available");
        return false;
    }
    if (!lr->core.disk_control.get_eject_state || !lr->core.disk_control.get_eject_state()) {
        SDL_SetError("[SDL_Libretro] Disk tray must be ejected before changing index");
        return false;
    }
    return lr->core.disk_control.set_image_index(index);
}

/**
 * Ejects the disk tray, allowing the disk image to be changed.
 *
 * @param lr The libretro instance.
 * @return true on success, false on failure.
 */
bool SDL_Libretro_EjectDisk(SDL_Libretro* lr) {
    if (!SDL_Libretro_IsGameReady(lr) || !lr->core.disk_control.set_eject_state) {
        SDL_SetError("[SDL_Libretro] Disk control not available");
        return false;
    }
    return lr->core.disk_control.set_eject_state(true);
}

/**
 * Closes the disk tray after a disk change.
 *
 * @param lr The libretro instance.
 * @return true on success, false on failure.
 */
bool SDL_Libretro_InsertDisk(SDL_Libretro* lr) {
    if (!SDL_Libretro_IsGameReady(lr) || !lr->core.disk_control.set_eject_state) {
        SDL_SetError("[SDL_Libretro] Disk control not available");
        return false;
    }
    return lr->core.disk_control.set_eject_state(false);
}

/**
 * @internal
 * Free the disk images kept by SDL_Libretro_AddDiskImage() and
 * SDL_Libretro_AddDiskImage_IO().
 *
 * Removes any temp files and frees the buffers. Called when the game unloads,
 * after retro_unload_game(), so the core no longer references them.
 */
static void SDL_Libretro_FreeDiskImages(SDL_Libretro* lr) {
    if (!lr) return;
    for (unsigned i = 0; i < lr->core.diskImageCount; i++) {
        SDL_LibretroDiskImage* image = &lr->core.diskImages[i];
        if (image->temp && image->path) {
            SDL_RemovePath(image->path);
        }
        SDL_free(image->path);
        SDL_free(image->data);
    }
    SDL_free(lr->core.diskImages);
    lr->core.diskImages = NULL;
    lr->core.diskImageCount = 0;
}

/**
 * @internal
 * Validate the disk control state for adding an image.
 */
static bool SDL_Libretro_CanAddDiskImage(SDL_Libretro* lr) {
    if (!lr->core.disk_control.add_image_index || !lr->core.disk_control.replace_image_index || !lr->core.disk_control.get_num_images) {
        SDL_SetError("[SDL_Libretro] Disk control not available");
        return false;
    }
    if (!lr->core.disk_control.get_eject_state || !lr->core.disk_control.get_eject_state()) {
        SDL_SetError("[SDL_Libretro] Disk tray must be ejected before adding a disk image");
        return false;
    }
    return true;
}

/**
 * @internal
 * Append a disk slot and fill it with `info`.
 *
 * When the core rejects the image, the new slot is discarded again (a NULL
 * replace_image_index removes the index), so no empty slot is left behind.
 */
static bool SDL_Libretro_AppendDiskImage(SDL_Libretro* lr, const struct retro_game_info* info) {
    unsigned before = lr->core.disk_control.get_num_images();
    if (!lr->core.disk_control.add_image_index()) {
        SDL_SetError("[SDL_Libretro] Core rejected add_image_index");
        return false;
    }
    unsigned count = lr->core.disk_control.get_num_images();
    if (count == 0 || count <= before) {
        SDL_SetError("[SDL_Libretro] Core reported no new disk image after add");
        return false;
    }
    if (!lr->core.disk_control.replace_image_index(count - 1, info)) {
        lr->core.disk_control.replace_image_index(count - 1, NULL);
        SDL_SetError("[SDL_Libretro] Core rejected the disk image");
        return false;
    }
    return true;
}

/**
 * Appends a new disk image from a file path.
 *
 * The disk tray must be ejected before calling this function. Like
 * SDL_Libretro_LoadGame(), need_fullpath handling is picked by the path's
 * extension: a core that needs a full path gets just `path`, otherwise the
 * file is read and the core gets its bytes along with `path`. The buffer is
 * kept until the game unloads. If the core rejects the image, the slot added
 * for it is removed again.
 *
 * @param lr The libretro instance.
 * @param path File path to the disk image.
 * @return true on success, false on failure.
 *
 * @see SDL_Libretro_AddDiskImage_IO()
 */
bool SDL_Libretro_AddDiskImage(SDL_Libretro* lr, const char* path) {
    if (!SDL_Libretro_IsGameReady(lr) || !path) {
        SDL_SetError("[SDL_Libretro] Invalid AddDiskImage arguments");
        return false;
    }
    if (!SDL_Libretro_CanAddDiskImage(lr)) {
        return false;
    }
    if (!SDL_Libretro_ContentNeedsFullpath(lr, SDL_Libretro_GetExtension(path))) {
        // The core wants the bytes; the stream loader reads and keeps them.
        SDL_IOStream* src = SDL_IOFromFile(path, "rb");
        if (!src) {
            SDL_SetError("[SDL_Libretro] Failed to open disk image '%s'", path);
            return false;
        }
        return SDL_Libretro_AddDiskImage_IO(lr, src, path, true);
    }
    struct retro_game_info info;
    SDL_memset(&info, 0, sizeof(info));
    info.path = path;
    return SDL_Libretro_AppendDiskImage(lr, &info);
}

/**
 * Appends a new disk image from an SDL_IOStream.
 *
 * The disk tray must be ejected before calling this function. The `path` is
 * the path the image is known by (e.g. a virtual path inside an archive); it
 * picks need_fullpath handling by its extension and is passed to the core.
 * When the core needs a full path, the stream is spilled to the temp
 * directory and that file is passed instead. Otherwise the bytes are passed
 * along with `path`. Either way, the file or buffer is kept until the game
 * unloads. If the core rejects the image, the slot added for it is removed
 * again.
 *
 * @param lr The libretro instance.
 * @param src IOStream containing the disk image data.
 * @param path The path the disk image is known by.
 * @param closeio If true, close `src` before returning, even on failure.
 * @return true on success, false on failure.
 *
 * @see SDL_Libretro_LoadGame_IO()
 */
bool SDL_Libretro_AddDiskImage_IO(SDL_Libretro* lr, SDL_IOStream* src, const char* path, bool closeio) {
    if (!SDL_Libretro_IsGameReady(lr) || !src || !path) {
        SDL_SetError("[SDL_Libretro] Invalid AddDiskImage_IO arguments");
        if (closeio && src) SDL_CloseIO(src);
        return false;
    }
    if (!SDL_Libretro_CanAddDiskImage(lr)) {
        if (closeio) SDL_CloseIO(src);
        return false;
    }

    // Make room to keep the image alive until the game unloads.
    SDL_LibretroDiskImage* images = (SDL_LibretroDiskImage*)SDL_realloc(lr->core.diskImages, (lr->core.diskImageCount + 1) * sizeof(SDL_LibretroDiskImage));
    if (!images) {
        if (closeio) SDL_CloseIO(src);
        return false;
    }
    lr->core.diskImages = images;
    SDL_LibretroDiskImage image = {0};
    struct retro_game_info info;
    SDL_memset(&info, 0, sizeof(info));

    // Read or spill the image before mutating the core's disk list, so a
    // failed read does not leave an empty slot behind.
    if (SDL_Libretro_ContentNeedsFullpath(lr, SDL_Libretro_GetExtension(path))) {
        char tempPath[SDL_LIBRETRO_MAX_PATH];
        if (!SDL_Libretro_SpillToTempFile(lr, src, path, closeio, tempPath, sizeof(tempPath))) {
            return false;
        }
        image.temp = true;
        image.path = SDL_strdup(tempPath);
        if (!image.path) {
            SDL_RemovePath(tempPath);
            return false;
        }
    }
    else {
        image.data = SDL_LoadFile_IO(src, &info.size, closeio);
        if (!image.data) return false;
        image.path = SDL_strdup(path);
        if (!image.path) {
            SDL_free(image.data);
            return false;
        }
    }
    info.path = image.path;
    info.data = image.data;

    if (!SDL_Libretro_AppendDiskImage(lr, &info)) {
        if (image.temp) SDL_RemovePath(image.path);
        SDL_free(image.path);
        SDL_free(image.data);
        return false;
    }
    lr->core.diskImages[lr->core.diskImageCount++] = image;
    return true;
}

/**
 * Retrieves the human-readable label of a disk image.
 *
 * Requires a core that provides the extended disk control interface.
 *
 * @param lr The libretro instance.
 * @param index The zero-based disk image index.
 * @param label Buffer to receive the null-terminated label.
 * @param len Size of the label buffer in bytes.
 * @return true on success, false if labels are not available.
 */
bool SDL_Libretro_GetDiskLabel(const SDL_Libretro* lr, unsigned index, char* label, size_t len) {
    if (!SDL_Libretro_IsGameReady(lr) || !label || len == 0) {
        SDL_SetError("[SDL_Libretro] Invalid GetDiskLabel arguments");
        return false;
    }
    if (!lr->core.disk_control.get_image_label) {
        SDL_SetError("[SDL_Libretro] Disk labels not available");
        return false;
    }
    label[0] = '\0';
    return lr->core.disk_control.get_image_label(index, label, len);
}

/**
 * Sets the disk image to insert once content is loaded.
 *
 * This must be called before the game is loaded so the core can restore the
 * correct disk, like a M3U playlist, or a save state.
 *
 * @param lr The libretro instance.
 * @param index The zero-based disk image index.
 * @param path File path of the expected disk image, used by the core to verify the index.
 * @return true on success, false if the extended disk control interface is not available.
 */
bool SDL_Libretro_SetInitialDisk(SDL_Libretro* lr, unsigned index, const char* path) {
    if (!lr || !path) {
        SDL_SetError("[SDL_Libretro] Invalid SetInitialDisk arguments");
        return false;
    }
    if (!lr->core.disk_control.set_initial_image) {
        SDL_SetError("[SDL_Libretro] Disk control not available");
        return false;
    }
    return lr->core.disk_control.set_initial_image(index, path);
}

// Cheats

/**
 * Set a cheat code either enabled or disabled within the libretro context.
 *
 * Requires a loaded game. The code's format is specific to the core.
 *
 * @param lr the libretro context.
 * @param index the cheat slot to set.
 * @param enabled true to enable the cheat, false to disable it.
 * @param code the cheat code; must not be NULL.
 * @returns true if the cheat was passed to the core, false if no game is loaded or `code` is NULL.
 *
 * @see SDL_Libretro_ResetCheats()
 */
bool SDL_Libretro_SetCheat(SDL_Libretro* lr, unsigned index, bool enabled, const char* code) {
    if (!SDL_Libretro_IsGameReady(lr) || !code) {
        SDL_SetError("[SDL_Libretro] Invalid SetCheat arguments");
        return false;
    }
    lr->core.symbols.retro_cheat_set(index, enabled, code);
    return true;
}

/**
 * Clears all cheats that were set on the core.
 *
 * Does nothing when no game is loaded.
 *
 * @param lr the libretro context.
 *
 * @see SDL_Libretro_SetCheat()
 */
void SDL_Libretro_ResetCheats(SDL_Libretro* lr) {
    if (!SDL_Libretro_IsGameReady(lr)) return;
    lr->core.symbols.retro_cheat_reset();
}

// Save States

/**
 * @internal
 * Whether the core can save or load states yet.
 *
 * Cores that set RETRO_SERIALIZATION_QUIRK_MUST_INITIALIZE can't until they've run a frame.
 */
static bool SDL_Libretro_IsStateReady(const SDL_Libretro* lr) {
    if (!SDL_Libretro_IsGameReady(lr)) return false;
    return lr->core.frameRun || !(lr->core.serializationQuirks & RETRO_SERIALIZATION_QUIRK_MUST_INITIALIZE);
}

/**
 * Retrieves the size of serialized states.
 *
 * The core is asked each time, as the size may change mid-game
 * (RETRO_SERIALIZATION_QUIRK_CORE_VARIABLE_SIZE).
 *
 * @param lr the libretro context.
 * @returns the size in bytes of a save state, or 0 if no game is loaded, the core does not support save states, or it has yet to run a frame and set RETRO_SERIALIZATION_QUIRK_MUST_INITIALIZE.
 */
size_t SDL_Libretro_GetStateSize(const SDL_Libretro* lr) {
    if (!SDL_Libretro_IsStateReady(lr)) return 0;
    return lr->core.symbols.retro_serialize_size();
}

/**
 * Save the current libretro state to the given SDL_IOStream.
 *
 * @param lr the libretro context.
 * @param dst the destination stream.
 * @param closeio if true, close `dst` before returning (even on failure).
 * @returns true on success, false if no game is loaded, the core does not support save states or has yet to run a frame (RETRO_SERIALIZATION_QUIRK_MUST_INITIALIZE), or on a serialize or write error.
 *
 * @see SDL_Libretro_LoadState_IO()
 * @see SDL_Libretro_SaveState()
 */
bool SDL_Libretro_SaveState_IO(SDL_Libretro* lr, SDL_IOStream* dst, bool closeio) {
    bool ok = false;
    if (!SDL_Libretro_IsGameReady(lr) || !dst) {
        SDL_SetError("[SDL_Libretro] Invalid SaveState_IO arguments");
    }
    else if (!SDL_Libretro_IsStateReady(lr)) {
        SDL_SetError("[SDL_Libretro] Core must run a frame before saving state");
    }
    else {
        size_t size = lr->core.symbols.retro_serialize_size();
        if (size == 0) {
            SDL_SetError("[SDL_Libretro] Core does not support save states");
        }
        else {
            void* data = SDL_malloc(size);
            if (!data) {
                SDL_SetError("[SDL_Libretro] Failed to allocate save state buffer");
            }
            else {
                if (lr->core.symbols.retro_serialize(data, size)) {
                    // On a short write, SDL_WriteIO sets its own error.
                    ok = (SDL_WriteIO(dst, data, size) == size);
                }
                else {
                    SDL_SetError("[SDL_Libretro] Core failed to serialize state");
                }
                SDL_free(data);
            }
        }
    }
    if (closeio && dst) SDL_CloseIO(dst);
    return ok;
}

/**
 * Saves the current libretro state to a file.
 *
 * @param lr the libretro context.
 * @param file the destination file path.
 * @returns true on success, false on error.
 *
 * @see SDL_Libretro_SaveState_IO()
 * @see SDL_Libretro_LoadState()
 */
bool SDL_Libretro_SaveState(SDL_Libretro* lr, const char* file) {
    if (!SDL_Libretro_IsGameReady(lr) || !file) {
        SDL_SetError("[SDL_Libretro] Invalid SaveState arguments");
        return false;
    }

    char tempPath[SDL_LIBRETRO_MAX_PATH];
    SDL_IOStream* io = SDL_Libretro_OpenSaveFile(file, tempPath, sizeof(tempPath));
    if (!io) return false;
    return SDL_Libretro_CommitSaveFile(io, SDL_Libretro_SaveState_IO(lr, io, false), tempPath, file);
}

/**
 * Load a libretro state from the given SDL_IOStream.
 *
 * Reads the whole stream and hands it to the core. A successful load clears the
 * rewind history, since it can't be rewound across.
 *
 * @param lr the libretro context.
 * @param src the source stream.
 * @param closeio if true, close `src` before returning (even on failure).
 * @returns true on success, false if no game is loaded, the core has yet to run a frame (RETRO_SERIALIZATION_QUIRK_MUST_INITIALIZE), the stream is empty or unreadable, or the core rejected the state.
 *
 * @see SDL_Libretro_SaveState_IO()
 * @see SDL_Libretro_LoadState()
 */
bool SDL_Libretro_LoadState_IO(SDL_Libretro* lr, SDL_IOStream* src, bool closeio) {
    if (!SDL_Libretro_IsGameReady(lr) || !src) {
        SDL_SetError("[SDL_Libretro] Invalid LoadState_IO arguments");
        if (closeio && src) SDL_CloseIO(src);
        return false;
    }
    if (!SDL_Libretro_IsStateReady(lr)) {
        SDL_SetError("[SDL_Libretro] Core must run a frame before loading state");
        if (closeio) SDL_CloseIO(src);
        return false;
    }
    size_t size = 0;
    void* data = SDL_LoadFile_IO(src, &size, closeio);
    if (!data) return false;
    bool ok = false;
    if (size == 0) {
        SDL_SetError("[SDL_Libretro] Save state is empty");
    }
    else if (!lr->core.symbols.retro_unserialize(data, size)) {
        SDL_SetError("[SDL_Libretro] Core rejected save state");
    }
    else {
        ok = true;
    }
    SDL_free(data);
    // A load is a timeline discontinuity: drop rewind history so a subsequent rewind can't walk back across it into the pre-load timeline.
    if (ok && lr->rewindEnabled) SDL_Libretro_ClearRewind(lr);
    return ok;
}

/**
 * Loads the libretro state from the given file.
 *
 * @param lr the libretro context.
 * @param file the source file path.
 * @returns true on success, false on error.
 *
 * @see SDL_Libretro_LoadState_IO()
 * @see SDL_Libretro_SaveState()
 */
bool SDL_Libretro_LoadState(SDL_Libretro* lr, const char* file) {
    if (!SDL_Libretro_IsGameReady(lr) || !file) {
        SDL_SetError("[SDL_Libretro] Invalid LoadState arguments");
        return false;
    }
    SDL_IOStream* io = SDL_IOFromFile(file, "rb");
    if (!io) return false;
    return SDL_Libretro_LoadState_IO(lr, io, true);
}

// Memory

/**
 * Get a pointer to a core memory region and its size.
 *
 * Returns the core's live buffer for the given RETRO_MEMORY_* type. The pointer is owned by the core: do not free it, it stays valid until the core is unloaded, and writing through it pokes the running game directly. Must not be called concurrently with SDL_Libretro_Update().
 *
 * @param lr the libretro context.
 * @param memoryType one of the RETRO_MEMORY_* constants.
 * @param size receives the region size in bytes (set to 0 when unavailable), or NULL.
 * @returns the live region pointer, or NULL if the core exposes no such memory.
 *
 * @see SDL_Libretro_SetMemoryData()
 */
void* SDL_Libretro_GetMemoryData(const SDL_Libretro* lr, unsigned memoryType, size_t* size) {
    if (!SDL_Libretro_IsGameReady(lr) || !lr->core.symbols.retro_get_memory_data || !lr->core.symbols.retro_get_memory_size) {
        if (size) *size = 0;
        return NULL;
    }
    void* ptr = lr->core.symbols.retro_get_memory_data(memoryType);
    if (size) *size = lr->core.symbols.retro_get_memory_size(memoryType);
    return ptr;
}

/**
 * Overwrite a core memory region with caller-provided bytes.
 *
 * Copies up to the region's capacity; any extra bytes are ignored. Writes to the core's live memory, so it must not race SDL_Libretro_Update().
 *
 * @param lr the libretro context.
 * @param memoryType one of the RETRO_MEMORY_* constants.
 * @param data the source bytes.
 * @param size the number of bytes available in `data`.
 * @returns true on success, false on invalid arguments or if the core exposes no such memory.
 *
 * @see SDL_Libretro_GetMemoryData()
 */
bool SDL_Libretro_SetMemoryData(SDL_Libretro* lr, unsigned memoryType, const void* data, size_t size) {
    if (!lr || !data) {
        SDL_SetError("[SDL_Libretro] Invalid SetMemoryData arguments");
        return false;
    }
    size_t capacity = 0;
    void* dst = SDL_Libretro_GetMemoryData(lr, memoryType, &capacity);
    if (!dst || capacity == 0) {
        SDL_SetError("[SDL_Libretro] Memory type %u unavailable", memoryType);
        return false;
    }
    size_t copySize = size < capacity ? size : capacity;
    SDL_memcpy(dst, data, copySize);
    return true;
}

/**
 * @internal
 * Free the stored memory-map descriptors, including the deep-copied addrspace
 * label strings, and reset the count.
 */
static void SDL_Libretro_FreeMemoryMap(SDL_Libretro* lr) {
    if (!lr) return;
    if (lr->core.memoryMapDescriptors) {
        for (unsigned i = 0; i < lr->core.memoryMapDescriptorCount; i++) {
            SDL_free((void*)lr->core.memoryMapDescriptors[i].addrspace);
        }
        SDL_free(lr->core.memoryMapDescriptors);
        lr->core.memoryMapDescriptors = NULL;
    }
    lr->core.memoryMapDescriptorCount = 0;
}

/**
 * Get the number of memory-map descriptors the core has published.
 *
 * Cores describe their address space via RETRO_ENVIRONMENT_SET_MEMORY_MAPS for
 * the benefit of debuggers, cheat finders, and achievement runtimes. Returns 0
 * if the core published no map.
 *
 * @param lr the libretro context.
 * @returns the descriptor count.
 * @see SDL_Libretro_GetMemoryMapDescriptor()
 * @see RETRO_ENVIRONMENT_SET_MEMORY_MAPS
 */
unsigned SDL_Libretro_GetMemoryMapCount(const SDL_Libretro* lr) {
    return SDL_Libretro_IsGameReady(lr) ? lr->core.memoryMapDescriptorCount : 0;
}

/**
 * Retrieve one memory-map descriptor by index.
 *
 * Maps a region of the emulated address space onto a host pointer. To translate a guest address that falls in this descriptor to a host pointer:
 *
 *     host = (Uint8*)ptr + offset + ((guest & ~disconnect) - start)
 *
 * Any out-parameter may be NULL if not needed. The returned `ptr` and `addrspace` are owned by the context and remain valid until the game is unloaded; do not free them.
 *
 * @param lr the libretro context.
 * @param index the descriptor index, in [0, SDL_Libretro_GetMemoryMapCount()).
 * @param flags receives the RETRO_MEMDESC_* flag bits, or NULL.
 * @param ptr receives the host base pointer of the region, or NULL.
 * @param offset receives the offset from `ptr` to the region start, or NULL.
 * @param start receives the first emulated address mapped here, or NULL.
 * @param select receives the address-decode select mask, or NULL.
 * @param disconnect receives the disconnect (ignored-bits) mask, or NULL.
 * @param len receives the region length in bytes, or NULL.
 * @param addrspace receives the address-space label (may be NULL itself), or NULL.
 * @returns true on success, false if the index is out of range or no core is loaded.
 */
bool SDL_Libretro_GetMemoryMapDescriptor(const SDL_Libretro* lr, unsigned index, Uint64* flags, void** ptr, size_t* offset, size_t* start, size_t* select, size_t* disconnect, size_t* len, const char** addrspace) {
    if (!SDL_Libretro_IsGameReady(lr) || index >= lr->core.memoryMapDescriptorCount) {
        return false;
    }
    const struct retro_memory_descriptor* d = &lr->core.memoryMapDescriptors[index];
    if (flags) *flags = d->flags;
    if (ptr) *ptr = d->ptr;
    if (offset) *offset = d->offset;
    if (start) *start = d->start;
    if (select) *select = d->select;
    if (disconnect) *disconnect = d->disconnect;
    if (len) *len = d->len;
    if (addrspace) *addrspace = d->addrspace;
    return true;
}

/**
 * Translate an emulated (guest) address to a live host pointer via the memory map.
 *
 * Walks the descriptors published by the core (RETRO_ENVIRONMENT_SET_MEMORY_MAPS)
 * and returns a pointer into the core's live memory for `address`, so debuggers,
 * cheat finders, and RAM watchers don't have to reimplement the descriptor math.
 *
 * Resolves an address that lies within a descriptor's primary mapped range
 * (`[start, start + len)`, after folding out `disconnect` bits). Mirror/aliased
 * addresses that rely on a descriptor's `select` mask to wrap back into the
 * region may return NULL rather than a guess; the result is always either a
 * correct pointer or NULL, never a wrong one.
 *
 * @param lr the libretro context.
 * @param address the emulated address to resolve.
 * @param regionRemaining if non-NULL, receives the number of contiguous bytes
 *        from `address` to the end of the matched region (0 when unmatched).
 * @returns a host pointer into the core's live memory, or NULL if no descriptor
 *          maps the address (or no core/game/map is present). Do not free it.
 * @see SDL_Libretro_GetMemoryMapDescriptor()
 * @see RETRO_ENVIRONMENT_SET_MEMORY_MAPS
 */
void* SDL_Libretro_GetMapAddress(const SDL_Libretro* lr, size_t address, size_t* regionRemaining) {
    if (regionRemaining) *regionRemaining = 0;
    if (!SDL_Libretro_IsGameReady(lr)) return NULL;

    for (unsigned i = 0; i < lr->core.memoryMapDescriptorCount; i++) {
        const struct retro_memory_descriptor* d = &lr->core.memoryMapDescriptors[i];
        if (!d->ptr || d->len == 0) continue;

        // Does this descriptor's address space contain `address`?
        if (d->select != 0) {
            if (((address ^ d->start) & d->select) != 0) continue;
        }
        else if (address < d->start || (address - d->start) >= d->len) {
            continue;
        }

        // Fold out disconnected bits, then offset into the host buffer.
        size_t masked = address & ~d->disconnect;
        if (masked < d->start) continue;
        size_t within = masked - d->start;
        if (within >= d->len) continue;

        if (regionRemaining) *regionRemaining = d->len - within;
        return (Uint8*)d->ptr + d->offset + within;
    }
    return NULL;
}

/**
 * @internal
 * Human-readable name for a libretro memory type, used in log/error messages.
 */
static const char* SDL_Libretro_GetMemoryTypeName(unsigned memoryType) {
    switch (memoryType) {
        case RETRO_MEMORY_SAVE_RAM: return "SRAM";
        case RETRO_MEMORY_RTC: return "RTC";
        case RETRO_MEMORY_SYSTEM_RAM: return "system RAM";
        case RETRO_MEMORY_VIDEO_RAM: return "video RAM";
        default: return "memory";
    }
}

/**
 * Write a core memory region to a stream.
 *
 * Persists the live contents of the given libretro memory type (e.g. RETRO_MEMORY_SAVE_RAM for battery saves, RETRO_MEMORY_RTC for a real-time clock). A core that exposes no such region is treated as success with nothing written, so callers don't have to special-case it.
 *
 * @param lr the libretro context.
 * @param memoryType one of the RETRO_MEMORY_* constants.
 * @param dst the destination stream.
 * @param closeio if true, close `dst` before returning (even on failure).
 * @returns true on success (including "core has no such memory"), false on a write error or invalid arguments.
 */
bool SDL_Libretro_SaveMemory_IO(SDL_Libretro* lr, unsigned memoryType, SDL_IOStream* dst, bool closeio) {
    bool ok = false;
    if (!lr || !lr->core.gameLoaded || !dst) {
        SDL_SetError("[SDL_Libretro] Invalid SaveMemory_IO arguments");
    }
    else {
        size_t size = 0;
        void* mem = SDL_Libretro_GetMemoryData(lr, memoryType, &size);
        if (!mem || size == 0) {
            ok = true; // core has no such memory; nothing to save
        }
        else {
            ok = (SDL_WriteIO(dst, mem, size) == size);
        }
    }
    if (closeio && dst) SDL_CloseIO(dst);
    return ok;
}

/**
 * Write a core memory region to a file.
 *
 * Convenience wrapper over SDL_Libretro_SaveMemory_IO(). No file is created when
 * the core exposes no such memory region.
 *
 * @param lr the libretro context.
 * @param memoryType one of the RETRO_MEMORY_* constants.
 * @param file the destination file path.
 * @returns true on success, false on error.
 */
bool SDL_Libretro_SaveMemory(SDL_Libretro* lr, unsigned memoryType, const char* file) {
    if (!lr || !lr->core.gameLoaded || !file) {
        SDL_SetError("[SDL_Libretro] Invalid SaveMemory arguments");
        return false;
    }

    size_t size = 0;
    void* mem = SDL_Libretro_GetMemoryData(lr, memoryType, &size);
    // Nothing to save, so don't create an empty file.
    if (!mem || size == 0) return true;

    char tempPath[SDL_LIBRETRO_MAX_PATH];
    SDL_IOStream* io = SDL_Libretro_OpenSaveFile(file, tempPath, sizeof(tempPath));
    if (!io) return false;
    bool ok = SDL_Libretro_CommitSaveFile(io, SDL_Libretro_SaveMemory_IO(lr, memoryType, io, false), tempPath, file);
    if (ok) {
        SDL_Log("[SDL_Libretro] %s saved to %s (%zu bytes)", SDL_Libretro_GetMemoryTypeName(memoryType), file, size);
    }
    return ok;
}

/**
 * Load a core memory region from a stream.
 *
 * Copies stream contents into the live memory region for the given type. When
 * the stream and the region differ in size, only the overlapping bytes are
 * copied, so a save from a slightly different revision still loads what it can.
 *
 * @param lr the libretro context.
 * @param memoryType one of the RETRO_MEMORY_* constants.
 * @param src the source stream.
 * @param closeio if true, close `src` before returning (even on failure).
 * @returns true on success, false if the core exposes no such memory, on a read
 *          error, or on invalid arguments.
 */
bool SDL_Libretro_LoadMemory_IO(SDL_Libretro* lr, unsigned memoryType, SDL_IOStream* src, bool closeio) {
    if (!lr || !lr->core.gameLoaded || !src) {
        SDL_SetError("[SDL_Libretro] Invalid LoadMemory_IO arguments");
        if (closeio && src) SDL_CloseIO(src);
        return false;
    }

    // Bail before reading the stream when there's nowhere to put the data.
    size_t capacity = 0;
    if (!SDL_Libretro_GetMemoryData(lr, memoryType, &capacity) || capacity == 0) {
        SDL_SetError("[SDL_Libretro] Core has no %s", SDL_Libretro_GetMemoryTypeName(memoryType));
        if (closeio) SDL_CloseIO(src);
        return false;
    }

    size_t fileSize = 0;
    void* data = SDL_LoadFile_IO(src, &fileSize, closeio);
    if (!data) return false;

    // A size mismatch is the usual cause of a save that loads only partially.
    if (fileSize != capacity) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] %s size mismatch (file %zu bytes, region %zu bytes); loading %zu", SDL_Libretro_GetMemoryTypeName(memoryType), fileSize, capacity, fileSize < capacity ? fileSize : capacity);
    }

    // SetMemoryData clamps to the region capacity.
    bool ok = SDL_Libretro_SetMemoryData(lr, memoryType, data, fileSize);
    SDL_free(data);
    return ok;
}

/**
 * Load a core memory region from a file.
 *
 * Convenience wrapper over SDL_Libretro_LoadMemory_IO().
 *
 * @param lr the libretro context.
 * @param memoryType one of the RETRO_MEMORY_* constants.
 * @param file the source file path.
 * @returns true on success, false on error.
 */
bool SDL_Libretro_LoadMemory(SDL_Libretro* lr, unsigned memoryType, const char* file) {
    if (!lr || !lr->core.gameLoaded || !file) {
        SDL_SetError("[SDL_Libretro] Invalid LoadMemory arguments");
        return false;
    }
    SDL_IOStream* io = SDL_IOFromFile(file, "rb");
    if (!io) return false;
    bool ok = SDL_Libretro_LoadMemory_IO(lr, memoryType, io, true);
    if (ok) {
        SDL_Log("[SDL_Libretro] %s loaded from %s", SDL_Libretro_GetMemoryTypeName(memoryType), file);
    }
    return ok;
}

// SRAM convenience wrappers (RETRO_MEMORY_SAVE_RAM)

/**
 * Load and save the core's battery-backed save RAM along with the game.
 *
 * When enabled, SRAM is loaded from "<save directory>/<content name>.srm"
 * (see SDL_Libretro_GetSavePath()) once a game loads, before it first runs,
 * and written back there before the game unloads: from
 * SDL_Libretro_UnloadGame(), loading other content, unloading the core, or
 * SDL_Libretro_Destroy(). Disabled by default.
 *
 * @param lr the libretro context.
 * @param enabled true to load and save SRAM automatically.
 *
 * @see SDL_Libretro_GetSRAMAutoSave()
 * @see SDL_Libretro_SetSaveDirectory()
 */
void SDL_Libretro_SetSRAMAutoSave(SDL_Libretro* lr, bool enabled) {
    if (lr) lr->sramAutoSave = enabled;
}

/**
 * Check whether SRAM is loaded and saved along with the game.
 *
 * @param lr the libretro context.
 * @returns true when enabled with SDL_Libretro_SetSRAMAutoSave().
 *
 * @see SDL_Libretro_SetSRAMAutoSave()
 */
bool SDL_Libretro_GetSRAMAutoSave(const SDL_Libretro* lr) {
    return lr && lr->sramAutoSave;
}

/**
 * Also save SRAM every few seconds while the game runs, when it changed.
 *
 * Guards battery saves against a crash or power loss. Only applies while
 * SDL_Libretro_SetSRAMAutoSave() is enabled, and is checked from
 * SDL_Libretro_Update(). SRAM that hasn't changed since it was last loaded or
 * saved isn't rewritten. Disabled (0) by default.
 *
 * @param lr the libretro context.
 * @param seconds the seconds between saves, or 0 to only save when the game unloads.
 *
 * @see SDL_Libretro_GetSRAMAutoSaveInterval()
 * @see SDL_Libretro_SetSRAMAutoSave()
 */
void SDL_Libretro_SetSRAMAutoSaveInterval(SDL_Libretro* lr, unsigned seconds) {
    if (lr) lr->sramAutoSaveInterval = seconds;
}

/**
 * Get the seconds between SRAM auto-saves while the game runs.
 *
 * @param lr the libretro context.
 * @returns the interval set with SDL_Libretro_SetSRAMAutoSaveInterval(), or 0 when off.
 *
 * @see SDL_Libretro_SetSRAMAutoSaveInterval()
 */
unsigned SDL_Libretro_GetSRAMAutoSaveInterval(const SDL_Libretro* lr) {
    return lr ? lr->sramAutoSaveInterval : 0;
}

/**
 * @internal
 * CRC-32 of the core's SRAM, or 0 when it has none.
 */
static Uint32 SDL_Libretro_SRAMChecksum(SDL_Libretro* lr) {
    size_t size = 0;
    const void* sram = SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &size);
    return sram != NULL ? SDL_crc32(0, sram, size) : 0;
}

/**
 * @internal
 * Remember the SRAM as saved now, so the interval and change check start over.
 */
static void SDL_Libretro_MarkSRAMSaved(SDL_Libretro* lr) {
    lr->core.sramSavedNS = SDL_LIBRETRO_GET_TICKS_NS();
    lr->core.sramSavedCRC = SDL_Libretro_SRAMChecksum(lr);
}

/**
 * @internal
 * SDL_Libretro_GetSavePath() for a save file that's about to be read.
 *
 * Content out of an archive used to be named after the file inside it. When
 * there's no save under the archive's name but one under the inner file's,
 * that older path is returned, so saves made before the rename still load.
 */
static size_t SDL_Libretro_GetSaveLoadPath(const SDL_Libretro* lr, const char* extension, char* dst, size_t dstSize) {
    size_t length = SDL_Libretro_GetSavePath(lr, extension, dst, dstSize);
    char name[SDL_LIBRETRO_MAX_PATH];
    char legacy[SDL_LIBRETRO_MAX_PATH];
    if (length == 0 || SDL_GetPathInfo(dst, NULL) || SDL_Libretro_GetFileName(name, sizeof(name), lr->core.contentPath, false) == 0) {
        return length;
    }
    SDL_snprintf(legacy, sizeof(legacy), "%s%s%s%s", lr->saveDirectory, lr->saveDirectory[0] != '\0' ? "/" : "", name, extension);
    return SDL_GetPathInfo(legacy, NULL) ? SDL_strlcpy(dst, legacy, dstSize) : length;
}

/**
 * @internal
 * Load the game's SRAM file, if SRAM auto-save is on and there is one.
 */
static void SDL_Libretro_AutoLoadSRAM(SDL_Libretro* lr) {
    char path[SDL_LIBRETRO_MAX_PATH];
    if (!lr->sramAutoSave) return;
    if (SDL_Libretro_GetSaveLoadPath(lr, ".srm", path, sizeof(path)) != 0 && SDL_GetPathInfo(path, NULL) && !SDL_Libretro_LoadSRAM(lr, path)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Failed to load SRAM: %s", SDL_GetError());
    }
    SDL_Libretro_MarkSRAMSaved(lr);
}

/**
 * @internal
 * Save the game's SRAM file, if SRAM auto-save is on.
 */
static void SDL_Libretro_AutoSaveSRAM(SDL_Libretro* lr) {
    char path[SDL_LIBRETRO_MAX_PATH];
    if (!lr->sramAutoSave || !lr->core.gameLoaded || SDL_Libretro_GetSavePath(lr, ".srm", path, sizeof(path)) == 0) return;
    if (!SDL_Libretro_SaveSRAM(lr, path)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Failed to save SRAM: %s", SDL_GetError());
        return;
    }
    SDL_Libretro_MarkSRAMSaved(lr);
}

/**
 * @internal
 * Save the game's SRAM if SRAM auto-save is on and it changed since it was
 * last loaded or saved.
 */
static void SDL_Libretro_FlushSRAM(SDL_Libretro* lr) {
    if (!lr || !lr->sramAutoSave || !lr->core.gameLoaded) return;
    if (SDL_Libretro_SRAMChecksum(lr) == lr->core.sramSavedCRC) {
        lr->core.sramSavedNS = SDL_LIBRETRO_GET_TICKS_NS();
        return;
    }
    SDL_Libretro_AutoSaveSRAM(lr);
}

/**
 * @internal
 * Flush SRAM once the auto-save interval has passed; called every update.
 */
static void SDL_Libretro_TickSRAMAutoSave(SDL_Libretro* lr) {
    if (!lr->sramAutoSave || lr->sramAutoSaveInterval == 0) return;
    if (SDL_LIBRETRO_GET_TICKS_NS() - lr->core.sramSavedNS < SDL_SECONDS_TO_NS((Uint64)lr->sramAutoSaveInterval)) return;
    SDL_Libretro_FlushSRAM(lr);
}

/**
 * Write the core's battery-backed save RAM to a stream.
 *
 * Shorthand for SDL_Libretro_SaveMemory_IO() with RETRO_MEMORY_SAVE_RAM.
 *
 * @param lr the libretro context.
 * @param dst the destination stream.
 * @param closeio if true, close `dst` before returning (even on failure).
 * @returns true on success (including when the core has no save RAM), false on a write error or invalid arguments.
 *
 * @see SDL_Libretro_LoadSRAM_IO()
 */
bool SDL_Libretro_SaveSRAM_IO(SDL_Libretro* lr, SDL_IOStream* dst, bool closeio) {
    return SDL_Libretro_SaveMemory_IO(lr, RETRO_MEMORY_SAVE_RAM, dst, closeio);
}

/**
 * Saves the current SRAM to the given file.
 *
 * Shorthand for SDL_Libretro_SaveMemory() with RETRO_MEMORY_SAVE_RAM. No file is created when the core has no save RAM.
 *
 * @param lr the libretro context.
 * @param file the destination file path.
 * @returns true on success (including when the core has no save RAM), false on error.
 *
 * @see SDL_Libretro_LoadSRAM()
 */
bool SDL_Libretro_SaveSRAM(SDL_Libretro* lr, const char* file) {
    return SDL_Libretro_SaveMemory(lr, RETRO_MEMORY_SAVE_RAM, file);
}

/**
 * Load the core's battery-backed save RAM from a stream.
 *
 * Shorthand for SDL_Libretro_LoadMemory_IO() with RETRO_MEMORY_SAVE_RAM.
 *
 * @param lr the libretro context.
 * @param src the source stream.
 * @param closeio if true, close `src` before returning (even on failure).
 * @returns true on success, false if the core has no save RAM, on a read error, or on invalid arguments.
 *
 * @see SDL_Libretro_SaveSRAM_IO()
 */
bool SDL_Libretro_LoadSRAM_IO(SDL_Libretro* lr, SDL_IOStream* src, bool closeio) {
    return SDL_Libretro_LoadMemory_IO(lr, RETRO_MEMORY_SAVE_RAM, src, closeio);
}

/**
 * Loads the SRAM from the given file.
 *
 * Shorthand for SDL_Libretro_LoadMemory() with RETRO_MEMORY_SAVE_RAM.
 *
 * @param lr the libretro context.
 * @param file the source file path.
 * @returns true on success, false if the core has no save RAM or on error.
 *
 * @see SDL_Libretro_SaveSRAM()
 */
bool SDL_Libretro_LoadSRAM(SDL_Libretro* lr, const char* file) {
    return SDL_Libretro_LoadMemory(lr, RETRO_MEMORY_SAVE_RAM, file);
}

// Rewind

#ifdef SDL_LIBRETRO_ENABLE_REWIND_DELTA

/**
 * @internal
 * Worst-case encoded size of a delta over `len` bytes.
 *
 * Reached when every byte differs: the whole buffer becomes one literal run,
 * emitted in chunks of at most 128 bytes each prefixed by a one-byte header.
 * That is `len` data bytes plus ceil(len/128) headers; `len/128 + 1` is a tight
 * integer upper bound on the header count. Sizing the reusable encode scratch to
 * this lets the capture path encode in a single pass instead of a sizing pass
 * followed by a real one.
 *
 * @see SDL_LIBRETRO_ENABLE_REWIND_DELTA
 */
static size_t SDL_Libretro_RewindMaxEncodedSize(size_t len) {
    return len + (len / 128) + 1;
}

/**
 * @internal
 * Count the leading bytes that match between two buffers, scanning a machine word at a time and only dropping to a byte compare for the final partial word.
 *
 * The encoder spends most of its time skipping over the unchanged bulk of a serialized state; a per-byte compare there is the dominant capture cost for multi-megabyte cores. Comparing `sizeof(size_t)` bytes per step cuts that scan several-fold. This only accelerates *matching* runs: a whole-word inequality means "at least one byte differs", not "all differ", so the differing-byte scan in the literal path stays byte-wise. Endianness is irrelevant, it only asks whether the words are equal. SDL_memcpy is `memcpy`, so each fixed-size load lowers to a single (possibly unaligned) word read.
 *
 * @see SDL_Libretro_RewindEncodeDelta()
 */
static size_t SDL_Libretro_RewindMatchRun(const unsigned char* a, const unsigned char* b, size_t max) {
    size_t i = 0;
    for (; i + sizeof(size_t) <= max; i += sizeof(size_t)) {
        size_t wa, wb;
        SDL_memcpy(&wa, a + i, sizeof(size_t));
        SDL_memcpy(&wb, b + i, sizeof(size_t));
        if (wa != wb) break;
    }
    while (i < max && a[i] == b[i]) i++;
    return i;
}

/**
 * @internal
 * Rewind: delta-compressed circular buffer.
 *
 * Instead of storing full serialized states, each entry holds an RLE-compressed XOR delta between consecutive captures. A single full "reference" state is kept; on rewind the delta is XOR'd back to reconstruct the previous state.
 *
 * Encoding format (operates on the XOR of two serialized states):
 *   0x00 LL HH - skip (LL | HH<<8) unchanged bytes (extended, 1-65535)
 *   0x01-0x7F - skip 1-127 unchanged bytes (short)
 *   0x80-0xFF - (tag & 0x7F)+1 literal XOR bytes follow (1-128)
 *
 * A matching run between two changed regions shorter than kMinSkip is folded into the surrounding literal run (emitted as zero XOR bytes) instead of as a skip: breaking a literal costs a skip tag plus a fresh literal header, so a skip only pays for itself once the gap is at least that long. Skips of 128-254 bytes use two short codes (2 bytes) rather than the extended form (3 bytes).
 */
static size_t SDL_Libretro_RewindEncodeDelta(const unsigned char* cur, const unsigned char* ref, size_t len, unsigned char* out, size_t outCap) {
    // A matching gap shorter than this is cheaper to fold into a literal than to emit as a skip. A skip also forces a new literal header afterwards.
    const size_t kMinSkip = 3;

    size_t op = 0, i = 0;
    while (i < len) {
        if (cur[i] == ref[i]) {
            size_t run = SDL_Libretro_RewindMatchRun(cur + i, ref + i, len - i);
            i += run;
            while (run > 0) {
                if (run <= 127) {
                    if (out) {
                        if (op >= outCap) return 0;
                        out[op] = (unsigned char)run;
                    }
                    op++;
                    run = 0;
                }
                else if (run < 255) {
                    // Two short skips (2 bytes) beat one extended skip (3)
                    if (out) {
                        if (op >= outCap) return 0;
                        out[op] = 127;
                    }
                    op++;
                    run -= 127;
                }
                else {
                    size_t chunk = run > 65535 ? 65535 : run;
                    if (out) {
                        if (op + 3 > outCap) return 0;
                        out[op] = 0x00;
                        out[op + 1] = (unsigned char)(chunk & 0xFF);
                        out[op + 2] = (unsigned char)(chunk >> 8);
                    }
                    op += 3;
                    run -= chunk;
                }
            }
        }
        else {
            // Literal segment: a span of differing bytes that absorbs any matching gaps shorter than kMinSkip (folded as zero XOR bytes).
            size_t segStart = i;
            size_t segEnd = i;
            size_t j = i;
            for (;;) {
                while (j < len && cur[j] != ref[j]) j++;
                segEnd = j;
                if (j >= len) break;
                size_t gapStart = j;
                j += SDL_Libretro_RewindMatchRun(cur + j, ref + j, len - j);
                if ((j - gapStart) >= kMinSkip || j >= len) break;
            }
            i = segEnd;
            for (size_t pos = segStart; pos < segEnd;) {
                size_t chunk = segEnd - pos;
                if (chunk > 128) chunk = 128;
                if (out) {
                    if (op + 1 + chunk > outCap) return 0;
                    out[op] = (unsigned char)(0x80 | (chunk - 1));
                }
                op++;
                for (size_t k = pos; k < pos + chunk; k++) {
                    if (out) out[op] = cur[k] ^ ref[k];
                    op++;
                }
                pos += chunk;
            }
        }
    }
    return op;
}

/**
 * @internal
 * Apply an encoded XOR delta to the `state` in place, reconstructing the prior state.
 *
 * Walks the delta produced by SDL_Libretro_RewindEncodeDelta(): skip codes advance past unchanged bytes, literal codes XOR their bytes into `state`. Given the newer serialized state in `state`, this yields the older one.
 *
 * @returns true on success, false if the delta is malformed (a code runs past the
 *          end of the delta or `state`).
 */
static bool SDL_Libretro_RewindDecodeDelta(const unsigned char* delta, size_t deltaLen, unsigned char* state, size_t stateLen) {
    size_t dp = 0, sp = 0;
    while (dp < deltaLen && sp < stateLen) {
        unsigned char tag = delta[dp++];
        if (tag == 0x00) {
            if (dp + 2 > deltaLen) return false;
            size_t skip = delta[dp] | ((size_t)delta[dp + 1] << 8);
            dp += 2;
            sp += skip;
        }
        else if (tag <= 0x7F) {
            sp += tag;
        }
        else {
            size_t count = (tag & 0x7F) + 1;
            if (dp + count > deltaLen || sp + count > stateLen) return false;
            for (size_t j = 0; j < count; j++)
                state[sp++] ^= delta[dp++];
        }
    }
    return (sp <= stateLen);
}

#endif /* SDL_LIBRETRO_ENABLE_REWIND_DELTA */

/**
 * @internal
 * Allocate the rewind buffers for the loaded game's current serialize size.
 *
 * Leaves the rewind settings alone, so a failure can be retried later.
 *
 * @returns true on success, false when the core reports no state size or on allocation failure.
 */
static bool SDL_Libretro_RewindAllocate(SDL_Libretro* lr) {
    size_t slotSize = lr->core.symbols.retro_serialize_size();
    if (slotSize == 0) {
        SDL_SetError("[SDL_Libretro] Core does not support serialization");
        return false;
    }

    // Cores that flag their state as incomplete warn the frontend not to rely on it for frame-sensitive features (netplay, rerecording).
    if (lr->core.serializationQuirks & RETRO_SERIALIZATION_QUIRK_INCOMPLETE) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Core reports incomplete serialization, so rewind may be unreliable");
    }

    // Initialize the rewind slots.
    unsigned char* ref = (unsigned char*)SDL_calloc(1, slotSize);
    unsigned char* scratch = (unsigned char*)SDL_malloc(slotSize);
    SDL_LibretroRewindDelta* entries = (SDL_LibretroRewindDelta*)SDL_calloc(lr->rewindCapacity, sizeof(*entries));
    unsigned char* encScratch = NULL;
    bool ok = (ref && scratch && entries);
#ifdef SDL_LIBRETRO_ENABLE_REWIND_DELTA
    // Delta mode keeps a reusable worst-case-sized buffer for single-pass encoding. Full-state mode stores raw snapshots and needs none.
    encScratch = (unsigned char*)SDL_malloc(SDL_Libretro_RewindMaxEncodedSize(slotSize));
    ok = ok && (encScratch != NULL);
#endif
    if (!ok) {
        SDL_free(ref);
        SDL_free(scratch);
        SDL_free(encScratch);
        SDL_free(entries);
        SDL_SetError("[SDL_Libretro] Failed to allocate rewind buffers");
        return false;
    }

    // Set the initial state.
    lr->rewindReference = ref;
    lr->rewindScratch = scratch;
    lr->rewindEncodeScratch = encScratch; // NULL in full-state mode
    lr->rewindEntries = entries;
    lr->rewindSlotSize = slotSize;
    lr->rewindBytes = 0;
    lr->rewindHead = 0;
    lr->rewindCount = 0;
    lr->rewindFrameCounter = 0;
    lr->rewindHasReference = false;
    lr->rewindActive = false;
    return true;
}

/**
 * Enable or disable the rewind system.
 *
 * When enabled, a circular buffer of serialized core states is maintained so that setting a negative speed (via SDL_Libretro_SetSpeed()) rewinds gameplay. The buffer is allocated lazily once a game is loaded and the core's serialize size is known. The setting itself carries across games and cores: a core that reports no state size yet (see RETRO_SERIALIZATION_QUIRK_MUST_INITIALIZE) gets its buffer once it does.
 *
 * History is bounded by two independent limits: the snapshot count (`bufferFrames`) and the delta memory budget (see SDL_Libretro_SetRewindMemoryLimit(), which defaults to SDL_LIBRETRO_REWIND_DEFAULT_MAX_BYTES at context creation). Whichever is reached first caps the rewind depth. This call does not change the memory budget, a budget you set beforehand, including 0 (unbounded), is preserved.
 *
 * Enable `SDL_LIBRETRO_ENABLE_REWIND_DELTA` to use the XOR compression between frames to reduce memory at the expense of performance.
 *
 * @param lr the libretro context.
 * @param enabled true to enable, false to disable.
 * @param bufferFrames maximum number of state snapshots to keep (0 for a sensible default of 300, roughly 5 seconds at 60 fps).
 * @param captureInterval capture a snapshot every N frames (0 for the default of 1, i.e. every frame). Provide a larger number in order to allow a longer rewind duration.
 * @returns true on success, false on allocation failure or if the loaded game reports no state size. Rewind stays enabled either way, and the buffer is allocated once it can be.
 * @see SDL_Libretro_SetRewindMemoryLimit()
 */
bool SDL_Libretro_SetRewindEnabled(SDL_Libretro* lr, bool enabled, unsigned bufferFrames, unsigned captureInterval) {
    if (!lr) {
        return SDL_InvalidParamError("lr");
    }

    SDL_Libretro_RewindFree(lr);

    if (!enabled) {
        lr->rewindEnabled = false;
        // Without rewind a negative speed would leave the game stuck.
        if (lr->core.speed < 0.0f) {
            SDL_Libretro_SetSpeed(lr, 1.0f);
        }
        return true;
    }

    // Sane defaults.
    if (bufferFrames == 0) bufferFrames = 300;
    if (captureInterval == 0) captureInterval = 1;

    lr->rewindEnabled = true;
    lr->rewindCapacity = bufferFrames;
    lr->rewindCaptureInterval = captureInterval;

    // The serialize size is only defined while a game is loaded, and for
    // RETRO_SERIALIZATION_QUIRK_MUST_INITIALIZE cores once it has run a frame,
    // so the buffer waits until then.
    if (!SDL_Libretro_IsStateReady(lr)) {
        return true;
    }
    return SDL_Libretro_RewindAllocate(lr);
}

/**
 * Check whether the rewind system is enabled (independent of current direction).
 *
 * @param lr the libretro context.
 * @returns true if rewind capture is enabled.
 */
bool SDL_Libretro_GetRewindEnabled(const SDL_Libretro* lr) {
    return lr && lr->rewindEnabled;
}

/**
 * Calculates the amount of rewind time remaining in the buffer.
 *
 * @param lr the libretro context.
 * @returns seconds of gameplay that can still be rewound, or 0.0 if rewind is disabled or the buffer is empty.
 */
double SDL_Libretro_GetRewindRemaining(const SDL_Libretro* lr) {
    if (!lr || !lr->rewindEnabled || lr->rewindCount == 0) return 0.0;
    double fps = lr->core.fps > 0.0 ? lr->core.fps : 60.0;
    return (double)lr->rewindCount * (double)lr->rewindCaptureInterval / fps;
}

/**
 * Get the approximate memory currently held by the rewind buffer, in bytes.
 *
 * Includes the encoded delta history plus the fixed reference/scratch buffers and the entry table. Useful for debug overlays and tuning the memory limit.
 *
 * @param lr the libretro context.
 * @returns total bytes held by the rewind subsystem, or 0 if disabled.
 * @see SDL_Libretro_SetRewindMemoryLimit()
 */
size_t SDL_Libretro_GetRewindMemoryUsage(const SDL_Libretro* lr) {
    if (!lr || !lr->rewindEnabled) return 0;
    size_t total = lr->rewindBytes;
    if (lr->rewindReference) total += lr->rewindSlotSize;
    if (lr->rewindScratch) total += lr->rewindSlotSize;
    total += (size_t)lr->rewindCapacity * sizeof(SDL_LibretroRewindDelta);
    return total;
}

/**
 * Set the maximum number of bytes of encoded delta history to retain.
 *
 * When the stored history exceeds this budget the oldest snapshots are dropped until it fits (the most recent snapshot is always kept), trading rewind duration for bounded memory. Applies immediately. Pass 0 to remove the byte limit and rely solely on the frame-count capacity.
 *
 * The budget defaults to SDL_LIBRETRO_REWIND_DEFAULT_MAX_BYTES at context creation. Whatever value is set here, including 0 (unbounded), persists across SDL_Libretro_SetRewindEnabled() calls.
 *
 * @param lr the libretro context.
 * @param maxBytes the budget in bytes, or 0 for unbounded.
 * @see SDL_Libretro_SetRewindEnabled()
 */
void SDL_Libretro_SetRewindMemoryLimit(SDL_Libretro* lr, size_t maxBytes) {
    if (!lr) return;
    lr->rewindMaxBytes = maxBytes;
    SDL_Libretro_RewindEvictToBudget(lr);
}

/**
 * Get the current rewind memory budget in bytes (0 if unbounded).
 *
 * @param lr the libretro context.
 * @returns the byte budget, or 0 if unbounded.
 */
size_t SDL_Libretro_GetRewindMemoryLimit(const SDL_Libretro* lr) {
    return lr ? lr->rewindMaxBytes : 0;
}

/**
 * Set the rewind memory budget by target duration instead of raw bytes.
 *
 * Computes the worst-case bytes needed to retain `seconds` of rewindable gameplay and forwards it to SDL_Libretro_SetRewindMemoryLimit(). The estimate is the number of snapshots that span the duration (the core's frame rate divided by the capture interval, times `seconds`) multiplied by the per-snapshot state size. With delta compression enabled (SDL_LIBRETRO_ENABLE_REWIND_DELTA) snapshots usually store far less than the full state, so this is a conservative upper bound that will typically hold longer than requested.
 *
 * The snapshot count (`bufferFrames` in SDL_Libretro_SetRewindEnabled()) is an independent limit; if it is smaller than the duration requires, it, not the byte budget, will cap the achievable rewind depth.
 *
 * Requires the core's serialize size to be known, so a core must be loaded (or rewind already enabled with a game loaded). Roughly the inverse of SDL_Libretro_GetRewindRemaining().
 *
 * @param lr the libretro context.
 * @param seconds the desired rewind duration in seconds (must be positive).
 * @returns true on success, false if `lr` or `seconds` is invalid or the core's serialize size is not yet available.
 * @see SDL_Libretro_SetRewindEnabled()
 * @see SDL_Libretro_SetRewindMemoryLimit()
 * @see SDL_Libretro_GetRewindRemaining()
 */
bool SDL_Libretro_SetRewindMemoryDuration(SDL_Libretro* lr, double seconds) {
    if (!lr) {
        return SDL_InvalidParamError("lr");
    }
    if (!(seconds > 0.0)) {
        SDL_SetError("[SDL_Libretro] Rewind duration must be positive");
        return false;
    }

    // Per-snapshot worst-case size. Prefer the size the rewind buffer is already
    // using; otherwise query the core directly so this works before rewind is enabled.
    size_t slotSize = lr->rewindSlotSize;
    if (slotSize == 0 && SDL_Libretro_IsCoreReady(lr) && lr->core.symbols.retro_serialize_size) {
        slotSize = lr->core.symbols.retro_serialize_size();
    }
    if (slotSize == 0) {
        SDL_SetError("[SDL_Libretro] Rewind state size unknown; load a serializable core first");
        return false;
    }

    double fps = (lr->core.fps > 0.0) ? lr->core.fps : 60.0;
    unsigned interval = (lr->rewindCaptureInterval > 0) ? lr->rewindCaptureInterval : 1;

    // Number of snapshots that cover the requested span, rounded up so the budget
    // never falls short of the duration.
    double snapshots = (seconds * fps) / (double)interval;
    if (snapshots < 1.0) snapshots = 1.0;
    size_t snaps = (size_t)snapshots;
    if ((double)snaps < snapshots) snaps++;

    SDL_Libretro_SetRewindMemoryLimit(lr, snaps * slotSize);
    return true;
}

/**
 * @internal
 * Captures the current instance state into the rewind buffer.
 */
static void SDL_Libretro_RewindCapture(SDL_Libretro* lr) {
    if (!lr->rewindEnabled) return;

    // Some cores report no state size until they've run a frame
    // (RETRO_SERIALIZATION_QUIRK_MUST_INITIALIZE), so allocate once they do.
    if (!lr->rewindReference) {
        if (lr->core.symbols.retro_serialize_size() == 0 || !SDL_Libretro_RewindAllocate(lr)) return;
    }

    lr->rewindFrameCounter++;
    if (lr->rewindFrameCounter < lr->rewindCaptureInterval) return;
    lr->rewindFrameCounter = 0;

    // A core may change its serialize size mid-session
    // (RETRO_SERIALIZATION_QUIRK_CORE_VARIABLE_SIZE). The reference/scratch
    // buffers and every stored delta are sized to the old state, so resize the
    // working buffers and drop the now-incompatible history before continuing.
    // Without this, retro_serialize() into an undersized scratch fails and rewind
    // silently stops recording.
    size_t curSize = lr->core.symbols.retro_serialize_size();
    if (curSize == 0) return;
    if (curSize != lr->rewindSlotSize) {
        unsigned char* nref = (unsigned char*)SDL_calloc(1, curSize);
        unsigned char* nscr = (unsigned char*)SDL_malloc(curSize);
        unsigned char* nenc = NULL;
        bool ok = (nref && nscr);
#ifdef SDL_LIBRETRO_ENABLE_REWIND_DELTA
        nenc = (unsigned char*)SDL_malloc(SDL_Libretro_RewindMaxEncodedSize(curSize));
        ok = ok && (nenc != NULL);
#endif
        if (!ok) {
            SDL_free(nref);
            SDL_free(nscr);
            SDL_free(nenc);
            // Turn rewind off rather than retry the allocation on every capture.
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Failed to resize rewind buffers to %zu byte states, disabling rewind", curSize);
            SDL_Libretro_SetRewindEnabled(lr, false, 0, 0);
            return;
        }
        SDL_free(lr->rewindReference);
        SDL_free(lr->rewindScratch);
        SDL_free(lr->rewindEncodeScratch);
        lr->rewindReference = nref;
        lr->rewindScratch = nscr;
        lr->rewindEncodeScratch = nenc; // NULL in full-state mode
        lr->rewindSlotSize = curSize;
        SDL_Libretro_ClearRewind(lr);
    }

    if (!lr->core.symbols.retro_serialize(lr->rewindScratch, lr->rewindSlotSize)) return;

    if (!lr->rewindHasReference) {
        SDL_memcpy(lr->rewindReference, lr->rewindScratch, lr->rewindSlotSize);
        lr->rewindHasReference = true;
        return;
    }

    // Store the step needed to walk back to the previous state. Both modes keep
    // `reference` holding the newest state and the slot holding the previous one,
    // so the head always represents "now" and step-back semantics are identical.
    SDL_LibretroRewindDelta* slot = &lr->rewindEntries[lr->rewindHead];
#ifdef SDL_LIBRETRO_ENABLE_REWIND_DELTA
    // Delta mode: encode the change between the new state (scratch) and the
    // previous one (reference) once into the reusable worst-case-sized buffer,
    // then copy just the produced bytes into the slot. The old approach ran the
    // encoder twice (a NULL pass to size, then a real pass), scanning the whole
    // state both times; for multi-megabyte states (e.g. PSX) that second pass
    // dominated capture cost. The copy here is only of the compressed delta.
    size_t storeSize = SDL_Libretro_RewindEncodeDelta(
        lr->rewindScratch,
        lr->rewindReference,
        lr->rewindSlotSize,
        lr->rewindEncodeScratch,
        SDL_Libretro_RewindMaxEncodedSize(lr->rewindSlotSize));
    if (storeSize == 0) return;

    // Reuse the slot's existing allocation when it's already big enough; only (re)allocate when the snapshot needs more room. At steady state this stops allocating entirely, avoiding a malloc/free on every captured frame.
    //
    // rewindBytes tracks allocated snapshot memory (capacity), so it stays accurate whether or not a slot is overwritten in place.
    if (slot->capacity < storeSize) {
        unsigned char* data = (unsigned char*)SDL_realloc(slot->data, storeSize);
        if (!data) return;
        lr->rewindBytes += storeSize - slot->capacity;
        slot->data = data;
        slot->capacity = storeSize;
    }
    SDL_memcpy(slot->data, lr->rewindEncodeScratch, storeSize);
    slot->length = storeSize;

    // Ping-pong: the freshly serialized state in `scratch` becomes the new reference, and the now-stale reference buffer is recycled as next frame's scratch (overwritten by the next retro_serialize). Swapping pointers avoids a full state-sized memcpy on every captured frame.
    unsigned char* swap = lr->rewindReference;
    lr->rewindReference = lr->rewindScratch;
    lr->rewindScratch = swap;
#else
    // Full-state mode. The slot must hold the previous state verbatim, which is exactly what `reference` already contains. Rather than memcpy a multi-MB state into the slot every frame, donate the reference buffer to the slot and recycle the slot's old (evicted) buffer as the next scratch, a few pointer assignments instead of a full state-sized copy. The new state in `scratch` becomes the reference. Both buffers are sized to slotSize, so in steady state no allocation happens at all.
    unsigned char* recycled = slot->data; // old state being evicted from this slot (NULL until first wrap)
    size_t recycledCap = slot->capacity;
    if (recycledCap < lr->rewindSlotSize) {
        // Slot's buffer can't serve as a full-state scratch; grow it before mutating anything so a failure leaves the ring and buffers untouched.
        unsigned char* grown = (unsigned char*)SDL_realloc(recycled, lr->rewindSlotSize);
        if (!grown) return;
        recycled = grown;
        recycledCap = lr->rewindSlotSize;
    }

    lr->rewindBytes += lr->rewindSlotSize - slot->capacity;
    slot->data = lr->rewindReference; // holds the previous state
    slot->length = lr->rewindSlotSize;
    slot->capacity = lr->rewindSlotSize;
    lr->rewindReference = lr->rewindScratch; // holds the new state
    lr->rewindScratch = recycled;
#endif

    lr->rewindHead = (lr->rewindHead + 1) % lr->rewindCapacity;
    if (lr->rewindCount < lr->rewindCapacity) {
        lr->rewindCount++;
    }

    // Keep total delta memory under the configured budget by dropping the oldest snapshots; this bounds worst-case memory for large/incompressible states.
    SDL_Libretro_RewindEvictToBudget(lr);
}

/**
 * @internal
 * Free a single delta slot and deduct its allocation from the byte total.
 */
static void SDL_Libretro_RewindFreeEntry(SDL_Libretro* lr, SDL_LibretroRewindDelta* entry) {
    lr->rewindBytes -= entry->capacity;
    SDL_free(entry->data);
    entry->data = NULL;
    entry->length = 0;
    entry->capacity = 0;
}

/**
 * @internal
 * Restore the previous snapshot from the rewind buffer (state only, no re-run).
 *
 * Reconstructs the previous state into the reference and hands it to the core via retro_unserialize. In delta mode the most recent delta is XOR'd back into the reference; in full-state mode the stored snapshot is copied over it. The consumed entry is freed. The caller is responsible for running the core afterwards if it needs fresh video/audio for the frame.
 */
static bool SDL_Libretro_RewindStepState(SDL_Libretro* lr) {
    if (!lr->rewindEnabled || !lr->rewindReference || lr->rewindCount == 0) return false;

    lr->rewindHead = (lr->rewindHead == 0) ? (lr->rewindCapacity - 1) : (lr->rewindHead - 1);
    lr->rewindCount--;

    SDL_LibretroRewindDelta* entry = &lr->rewindEntries[lr->rewindHead];
    if (!entry->data || entry->length == 0) return false;

#ifdef SDL_LIBRETRO_ENABLE_REWIND_DELTA
    bool reconstructed = SDL_Libretro_RewindDecodeDelta(entry->data, entry->length, lr->rewindReference, lr->rewindSlotSize);
#else
    // Full-state mode: the entry is the previous state verbatim.
    bool reconstructed = (entry->length == lr->rewindSlotSize);
    if (reconstructed) SDL_memcpy(lr->rewindReference, entry->data, lr->rewindSlotSize);
#endif

    SDL_Libretro_RewindFreeEntry(lr, entry);

    // A failed reconstruction (a malformed or partial XOR decode) or a rejected
    // unserialize leaves `reference` out of sync with the state the core still
    // holds, and the remaining deltas are anchored to a reference we can no
    // longer rebuild. Discard the now-untrustworthy history so the next forward
    // capture re-seeds from a clean serialize instead of encoding the next delta
    // against a corrupt base.
    if (!reconstructed || !lr->core.symbols.retro_unserialize(lr->rewindReference, lr->rewindSlotSize)) {
        SDL_Libretro_ClearRewind(lr);
        return false;
    }
    return true;
}

/**
 * @internal
 * Step back a single captured frame and re-run the core to emit its output.
 *
 * Decoupled from the negative-speed path so a frontend can offer manual frame-by-frame reverse stepping. Audio is muted and input neutralized during the throwaway re-run that produces the displayed frame.
 *
 * @param lr the libretro context.
 * @returns true if a frame was rewound, false if rewind is unavailable or the buffer is empty.
 */
static bool SDL_Libretro_RewindStep(SDL_Libretro* lr) {
    if (!SDL_Libretro_IsGameReady(lr) || !lr->rewindEnabled) {
        SDL_SetError("[SDL_Libretro] Rewind is not enabled");
        return false;
    }
    if (!SDL_Libretro_RewindStepState(lr)) return false;

    lr->rewindActive = true;
    lr->core.symbols.retro_run();
    SDL_Libretro_FlushSingleSamples(lr);
    lr->rewindActive = false;
    return true;
}

/**
 * @internal
 * Drop the oldest snapshots until the stored delta memory fits the budget.
 *
 * Always retains at least the most recent snapshot so a non-zero budget can't empty the buffer entirely. A zero budget means unbounded (no-op).
 */
static void SDL_Libretro_RewindEvictToBudget(SDL_Libretro* lr) {
    if (!lr->rewindEnabled || lr->rewindMaxBytes == 0 || !lr->rewindEntries) return;

    while (lr->rewindBytes > lr->rewindMaxBytes && lr->rewindCount > 1) {
        unsigned tail = (lr->rewindHead + lr->rewindCapacity - lr->rewindCount) % lr->rewindCapacity;
        SDL_Libretro_RewindFreeEntry(lr, &lr->rewindEntries[tail]);
        lr->rewindCount--;
    }
}

/**
 * @internal
 * Discard all recorded rewind history without disabling rewind.
 *
 * Keeps the buffer allocated; the next captured frame starts a fresh reference. Called both by the public API and internally after a discontinuity (state load, reset, serialize-size change) so rewinding can't walk back across it into a stale timeline.
 *
 * @param lr the libretro context.
 */
static void SDL_Libretro_ClearRewind(SDL_Libretro* lr) {
    if (!lr) return;
    if (lr->rewindEntries) {
        for (unsigned i = 0; i < lr->rewindCapacity; i++) {
            SDL_free(lr->rewindEntries[i].data);
            lr->rewindEntries[i].data = NULL;
            lr->rewindEntries[i].length = 0;
            lr->rewindEntries[i].capacity = 0;
        }
    }
    lr->rewindBytes = 0;
    lr->rewindHead = 0;
    lr->rewindCount = 0;
    lr->rewindFrameCounter = 0;
    lr->rewindHasReference = false;
}

/**
 * @internal
 * Frees the entire rewind buffer.
 */
static void SDL_Libretro_RewindFree(SDL_Libretro* lr) {
    // Clear the rewind data.
    SDL_Libretro_ClearRewind(lr);

    // Free all of the allocated memory.
    SDL_free(lr->rewindEntries);
    lr->rewindEntries = NULL;
    SDL_free(lr->rewindReference);
    lr->rewindReference = NULL;
    SDL_free(lr->rewindScratch);
    lr->rewindScratch = NULL;
    SDL_free(lr->rewindEncodeScratch);
    lr->rewindEncodeScratch = NULL;
    lr->rewindSlotSize = 0;
    lr->rewindActive = false;
}

#endif /* SDL_LIBRETRO_SERIALIZE_IMPL_ONCE */
