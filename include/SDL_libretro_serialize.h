/**
 * SDL_libretro - save states, cheats, and core memory (SRAM/RTC/...)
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

// Multi-disc content.
#include "SDL_libretro_disk.h"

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
 * When enabled, SRAM is loaded from "<save directory>/<core name>/<content name>.srm"
 * (see SDL_Libretro_GetSavePath()) once a game loads, before it first runs,
 * and written back there before the game unloads: from
 * SDL_Libretro_UnloadGame(), loading other content, unloading the core, or
 * SDL_Libretro_Destroy(). SRAM that hasn't changed since it was loaded or
 * last saved isn't rewritten. Disabled by default.
 *
 * An existing file that wasn't loaded in full is copied to
 * "<content name>.srm.bak" before the first save replaces it: one that
 * couldn't be read, is larger than the core's SRAM, or was there when this
 * was enabled with a game already loaded. If that copy fails, SRAM isn't
 * saved. Backups that are already there are kept, and the next one goes to
 * ".srm.bak1" through ".srm.bak9"; only that last one is ever replaced.
 *
 * Cores that keep the cartridge's clock apart from SRAM (RETRO_MEMORY_RTC)
 * have it loaded from and saved to "<content name>.rtc" at the same times. A
 * file that isn't the size of the core's clock is ignored, and replaced
 * without a backup.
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
 * saved isn't rewritten. The core's clock, if it has one, is checked and saved
 * separately, so a running clock doesn't rewrite SRAM. Disabled (0) by default.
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
 * Saves used to sit directly in the save directory, and before that, content
 * out of an archive was named after the file inside it. When there's no save
 * at the current path but one at an older path, that one is returned, so
 * existing saves still load. New saves go to the current path, and the older
 * file is left as it is.
 */
static size_t SDL_Libretro_GetSaveLoadPath(const SDL_Libretro* lr, const char* extension, char* dst, size_t dstSize) {
    size_t length = SDL_Libretro_GetSavePath(lr, extension, dst, dstSize);
    char name[SDL_LIBRETRO_MAX_PATH];
    char legacy[SDL_LIBRETRO_MAX_PATH];
    if (length == 0 || SDL_GetPathInfo(dst, NULL)) {
        return length;
    }
    SDL_Libretro_GetFileName(name, sizeof(name), lr->core.contentPath, false);
    const char* names[] = { lr->core.contentName, name };
    for (size_t i = 0; i < SDL_arraysize(names); i++) {
        if (names[i][0] == '\0') continue; // No content.
        SDL_snprintf(legacy, sizeof(legacy), "%s%s%s%s", lr->saveDirectory, lr->saveDirectory[0] != '\0' ? "/" : "", names[i], extension);
        if (SDL_GetPathInfo(legacy, NULL)) return SDL_strlcpy(dst, legacy, dstSize);
    }
    return length;
}

/**
 * @internal
 * Load the game's clock file, if SRAM auto-save is on and there is one.
 */
static void SDL_Libretro_AutoLoadRTC(SDL_Libretro* lr) {
    char path[SDL_LIBRETRO_MAX_PATH];
    SDL_PathInfo info;
    size_t size = 0;
    const void* rtc = SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_RTC, &size);
    if (!rtc || size == 0) return;
    if (lr->sramAutoSave && SDL_Libretro_GetSaveLoadPath(lr, ".rtc", path, sizeof(path)) != 0 && SDL_GetPathInfo(path, &info)) {
        // Part of a clock is a wrong time, so it's all or nothing.
        if (info.size != (Uint64)size) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Ignoring RTC file %s: expected %zu bytes", path, size);
        }
        else if (!SDL_Libretro_LoadMemory(lr, RETRO_MEMORY_RTC, path)) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Failed to load RTC: %s", SDL_GetError());
        }
    }
    lr->core.rtcSavedCRC = SDL_crc32(0, rtc, size);
}

/**
 * @internal
 * Save the game's clock file if the clock changed or the file isn't there.
 *
 * Some clocks only hold the time they were started, which never changes, so
 * the first one has to be saved too or the game's clock restarts every time.
 */
static void SDL_Libretro_AutoSaveRTC(SDL_Libretro* lr) {
    char path[SDL_LIBRETRO_MAX_PATH];
    SDL_PathInfo info;
    size_t size = 0;
    const void* rtc = SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_RTC, &size);
    if (!rtc || size == 0 || SDL_Libretro_GetSavePath(lr, ".rtc", path, sizeof(path)) == 0) return;
    Uint32 crc = SDL_crc32(0, rtc, size);
    if (crc == lr->core.rtcSavedCRC && SDL_GetPathInfo(path, &info) && info.size == (Uint64)size) return;
    if (!SDL_Libretro_SaveMemory(lr, RETRO_MEMORY_RTC, path)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Failed to save RTC: %s", SDL_GetError());
        return;
    }
    lr->core.rtcSavedCRC = crc;
}

/**
 * @internal
 * Load the game's SRAM and clock files, if SRAM auto-save is on and they exist.
 *
 * An older save loaded from SDL_Libretro_GetSaveLoadPath()'s fallback is
 * never written to, so it needs no backup even when it didn't load in full.
 */
static void SDL_Libretro_AutoLoadSRAM(SDL_Libretro* lr) {
    char path[SDL_LIBRETRO_MAX_PATH];
    SDL_PathInfo info;
    size_t size = 0;
    SDL_Libretro_AutoLoadRTC(lr);
    lr->core.sramUnloaded = true;
    if (lr->sramAutoSave && SDL_Libretro_GetSaveLoadPath(lr, ".srm", path, sizeof(path)) != 0) {
        if (!SDL_GetPathInfo(path, &info)) {
            lr->core.sramUnloaded = false;
        }
        else if (!SDL_Libretro_LoadSRAM(lr, path)) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Failed to load SRAM: %s", SDL_GetError());
        }
        else {
            // A file larger than the core's SRAM only loaded in part.
            SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &size);
            lr->core.sramUnloaded = info.size > (Uint64)size;
        }
    }
    SDL_Libretro_MarkSRAMSaved(lr);
}

/**
 * @internal
 * Copy an SRAM file that wasn't loaded in full to "<path>.bak", before it's
 * replaced. Earlier backups are different saves, so they're kept and the copy
 * takes the next free name, up to "<path>.bak9".
 *
 * @returns true when the file is safe to write over.
 */
static bool SDL_Libretro_BackupSRAMFile(const char* path) {
    char backup[SDL_LIBRETRO_MAX_PATH];
    if (!SDL_GetPathInfo(path, NULL)) return true;
    // Leaves room for the number.
    if ((size_t)SDL_snprintf(backup, sizeof(backup), "%s.bak", path) >= sizeof(backup) - 1) {
        return SDL_SetError("[SDL_Libretro] Save path is too long: %s", path);
    }
    for (int i = 1; i <= 9 && SDL_GetPathInfo(backup, NULL); i++) {
        SDL_snprintf(backup, sizeof(backup), "%s.bak%d", path, i);
    }
    if (!SDL_CopyFile(path, backup)) {
        // A partial copy would be kept as the backup from then on.
        SDL_RemovePath(backup);
        return false;
    }
    SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] SRAM file %s wasn't loaded in full; kept a copy at %s", path, backup);
    return true;
}

/**
 * @internal
 * Save the game's SRAM file, if SRAM auto-save is on.
 */
static void SDL_Libretro_AutoSaveSRAM(SDL_Libretro* lr) {
    char path[SDL_LIBRETRO_MAX_PATH];
    if (!lr->sramAutoSave || !lr->core.gameLoaded || SDL_Libretro_GetSavePath(lr, ".srm", path, sizeof(path)) == 0) return;
    // A save that fails is retried after the next interval, not every update.
    lr->core.sramSavedNS = SDL_LIBRETRO_GET_TICKS_NS();
    if (lr->core.sramUnloaded && !SDL_Libretro_BackupSRAMFile(path)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Not saving SRAM over a file that wasn't loaded: %s", SDL_GetError());
        return;
    }
    // The file is backed up now, so a failed save doesn't back it up again.
    lr->core.sramUnloaded = false;
    if (!SDL_Libretro_SaveSRAM(lr, path)) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Failed to save SRAM: %s", SDL_GetError());
        return;
    }
    SDL_Libretro_MarkSRAMSaved(lr);
}

/**
 * @internal
 * Save the game's SRAM if SRAM auto-save is on and it changed since it was
 * last loaded or saved, and likewise its clock.
 */
static void SDL_Libretro_FlushSRAM(SDL_Libretro* lr) {
    if (!lr || !lr->sramAutoSave || !lr->core.gameLoaded) return;
    // On its own, as a running clock changes when SRAM doesn't.
    SDL_Libretro_AutoSaveRTC(lr);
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

// The rewind buffer.
#include "SDL_libretro_rewind.h"

#endif /* SDL_LIBRETRO_SERIALIZE_IMPL_ONCE */
