/**
 * SDL_libretro - disk control
 *
 * Multi-disc content: the disk images, which is inserted, ejecting and
 * adding disks. Included by SDL_libretro_serialize.h.
 *
 * @file SDL_libretro_disk.h
 */

#if defined(SDL_LIBRETRO_SERIALIZE_IMPL_ONCE) && !defined(SDL_LIBRETRO_DISK_IMPL_ONCE)
#define SDL_LIBRETRO_DISK_IMPL_ONCE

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

#endif /* SDL_LIBRETRO_DISK_IMPL_ONCE */
