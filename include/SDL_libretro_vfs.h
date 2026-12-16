/**
 * SDL_libretro - SDL3 Virtual File System interface for libretro
 *
 * @file SDL_libretro_vfs.h
 */

#if defined(SDL_LIBRETRO_IMPLEMENTATION) && !defined(SDL_LIBRETRO_VFS_IMPL_ONCE)
#define SDL_LIBRETRO_VFS_IMPL_ONCE


#ifdef __DOXYGEN
/**
 * Allows disabling the SDL3 libretro Virtual File System.
 *
 * Use this if you're implementing your own VFS.
 *
 * @see SDL_Libretro_SetVFS
 */
#define SDL_LIBRETRO_DISABLE_VFS
#endif

#ifndef SDL_LIBRETRO_DISABLE_VFS

/*
 * SDL_libretro - libretro VFS interface backed by SDL_IOStream
 *
 * Provides GET_VFS_INTERFACE v1–v4.
 */

/**
 * @internal
 */
struct retro_vfs_file_handle {
    SDL_IOStream* io;
    char* path;
    unsigned mode;
};

/**
 * @internal
 */
struct retro_vfs_dir_handle {
    char* dir;
    char** names;
    bool* isDir;
    size_t count;
    size_t index;
};

/**
 * @internal
 */
static const char* SDL_Libretro_VFS_GetPath(struct retro_vfs_file_handle* stream) {
    return stream ? stream->path : NULL;
}

/**
 * @internal
 * Wrap an already-open SDL_IOStream in a VFS file handle.
 *
 * Takes ownership of `io` (closed on allocation failure).
 */
static struct retro_vfs_file_handle* SDL_Libretro_VFS_WrapIO(SDL_IOStream* io, const char* path, unsigned mode) {
    struct retro_vfs_file_handle* h = (struct retro_vfs_file_handle*)SDL_malloc(sizeof(*h));
    if (!h) {
        SDL_CloseIO(io);
        return NULL;
    }
    h->path = SDL_strdup(path);
    if (!h->path) {
        SDL_free(h);
        SDL_CloseIO(io);
        return NULL;
    }
    h->io = io;
    h->mode = mode;
    return h;
}

/**
 * @internal
 */
static struct retro_vfs_file_handle* SDL_Libretro_VFS_Open(const char* path, unsigned mode, unsigned hints) {
    (void)hints;
    if (!path) return NULL;

    // VFS requires open() to fail on a directory.
    SDL_PathInfo pathInfo;
    if (SDL_GetPathInfo(path, &pathInfo) && pathInfo.type == SDL_PATHTYPE_DIRECTORY) return NULL;

    const char* sdlMode;
    bool update = (mode & RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING) != 0;
    bool read = (mode & RETRO_VFS_FILE_ACCESS_READ) != 0;
    bool write = (mode & RETRO_VFS_FILE_ACCESS_WRITE) != 0;

    if (read && write) {
        sdlMode = update ? "r+b" : "w+b";
    }
    else if (write) {
        // UPDATE_EXISTING must preserve existing contents rather than truncate.
        sdlMode = update ? "r+b" : "wb";
    }
    else {
        sdlMode = "rb";
    }

    SDL_IOStream* io = SDL_IOFromFile(path, sdlMode);
    // UPDATE_EXISTING still permits creating a missing file, but "r+b" cannot.
    if (!io && write && !read && update) {
        io = SDL_IOFromFile(path, "wb");
    }
    if (!io) return NULL;

    return SDL_Libretro_VFS_WrapIO(io, path, mode);
}

/**
 * @internal
 */
static int SDL_Libretro_VFS_Close(struct retro_vfs_file_handle* stream) {
    if (!stream) return -1;
    int ret = SDL_CloseIO(stream->io) ? 0 : -1;
    SDL_free(stream->path);
    SDL_free(stream);
    return ret;
}

/**
 * @internal
 */
static int64_t SDL_Libretro_VFS_Size(struct retro_vfs_file_handle* stream) {
    if (!stream) return -1;
    int64_t sz = SDL_GetIOSize(stream->io);
    return sz < 0 ? -1 : sz;
}

/**
 * @internal
 */
static int64_t SDL_Libretro_VFS_Tell(struct retro_vfs_file_handle* stream) {
    if (!stream) return -1;
    return SDL_TellIO(stream->io);
}

/**
 * @internal
 *
 * Returns 0 on success like fseek(), not the new offset SDL_SeekIO() reports;
 * cores reach this through rfseek() and test for a non-zero result.
 */
static int64_t SDL_Libretro_VFS_Seek(struct retro_vfs_file_handle* stream, int64_t offset, int seek_position) {
    if (!stream) return -1;
    SDL_IOWhence whence;
    switch (seek_position) {
        case RETRO_VFS_SEEK_POSITION_START: whence = SDL_IO_SEEK_SET; break;
        case RETRO_VFS_SEEK_POSITION_CURRENT: whence = SDL_IO_SEEK_CUR; break;
        case RETRO_VFS_SEEK_POSITION_END: whence = SDL_IO_SEEK_END; break;
        default: return -1;
    }
    return SDL_SeekIO(stream->io, offset, whence) < 0 ? -1 : 0;
}

/**
 * @internal
 */
static int64_t SDL_Libretro_VFS_Read(struct retro_vfs_file_handle* stream, void* s, uint64_t len) {
    if (!stream || !s) return -1;
    size_t n = SDL_ReadIO(stream->io, s, (size_t)len);
    if (n == 0 && SDL_GetIOStatus(stream->io) == SDL_IO_STATUS_ERROR) return -1;
    return (int64_t)n;
}

/**
 * @internal
 */
static int64_t SDL_Libretro_VFS_Write(struct retro_vfs_file_handle* stream, const void* s, uint64_t len) {
    if (!stream || !s) return -1;
    size_t n = SDL_WriteIO(stream->io, s, (size_t)len);
    if (n == 0 && SDL_GetIOStatus(stream->io) == SDL_IO_STATUS_ERROR) return -1;
    return (int64_t)n;
}

/**
 * @internal
 */
static int SDL_Libretro_VFS_Flush(struct retro_vfs_file_handle* stream) {
    if (!stream) return -1;
    return SDL_FlushIO(stream->io) ? 0 : -1;
}

/**
 * @internal
 */
static int SDL_Libretro_VFS_Remove(const char* path) {
    return (path && SDL_RemovePath(path)) ? 0 : -1;
}

/**
 * @internal
 */
static int SDL_Libretro_VFS_Rename(const char* old_path, const char* new_path) {
    return (old_path && new_path && SDL_RenamePath(old_path, new_path)) ? 0 : -1;
}

/**
 * @internal
 * Truncate a file to a specified size.
 *
 * @param stream An open handle with write access. Stays usable afterwards, even on failure where possible.
 * @param length The target size of the file in bytes. Must be non-negative.
 *
 * @return 0 on success. On error, -1 is returned.
 */
static int64_t SDL_Libretro_VFS_Truncate(struct retro_vfs_file_handle* stream, int64_t length) {
    if (!stream || length < 0) return -1;

    // Read-only handles are skipped because the below updates
    // the stream->path. This shouldn't happen for read-only content.
    if ((stream->mode & RETRO_VFS_FILE_ACCESS_WRITE) == 0) return -1;

    int64_t cur_size = SDL_GetIOSize(stream->io);
    if (cur_size < 0) return -1;

    // Preserve the caller's read/write position across the operation.
    int64_t orig_pos = SDL_TellIO(stream->io);

    if (length >= cur_size) {
        // Grow: seek to end and pad with zeros in chunks.
        if (SDL_SeekIO(stream->io, 0, SDL_IO_SEEK_END) < 0) return -1;
        int64_t to_pad = length - cur_size;
        if (to_pad > 0) {
            Uint8 zeros[4096];
            SDL_memset(zeros, 0, sizeof(zeros));
            while (to_pad > 0) {
                size_t chunk = (to_pad < (int64_t)sizeof(zeros)) ? (size_t)to_pad : sizeof(zeros);
                if (SDL_WriteIO(stream->io, zeros, chunk) != chunk) return -1;
                to_pad -= (int64_t)chunk;
            }
        }
        if (orig_pos >= 0) SDL_SeekIO(stream->io, orig_pos, SDL_IO_SEEK_SET);
        return 0;
    }

    // Shrink: read the bytes we're keeping into memory, write them to a sibling
    // temp file, then rename it over the original. Portable (no OS-specific
    // truncate call) at the cost of buffering the kept prefix, and the original
    // is only replaced once the new contents are fully on disk.
    void* kept = SDL_malloc(length > 0 ? (size_t)length : 1);
    if (!kept) return -1;
    if (length > 0) {
        if (SDL_SeekIO(stream->io, 0, SDL_IO_SEEK_SET) < 0 ||
            SDL_ReadIO(stream->io, kept, (size_t)length) != (size_t)length) {
            SDL_free(kept);
            if (orig_pos >= 0) SDL_SeekIO(stream->io, orig_pos, SDL_IO_SEEK_SET);
            return -1;
        }
    }

    char* tmpPath = NULL;
    if (SDL_asprintf(&tmpPath, "%s.tmp", stream->path) < 0 || !tmpPath) {
        SDL_free(kept);
        if (orig_pos >= 0) SDL_SeekIO(stream->io, orig_pos, SDL_IO_SEEK_SET);
        return -1;
    }
    bool saved = SDL_SaveFile(tmpPath, kept, (size_t)length);
    SDL_free(kept);
    if (!saved) {
        // The original file and handle are untouched.
        SDL_RemovePath(tmpPath);
        SDL_free(tmpPath);
        if (orig_pos >= 0) SDL_SeekIO(stream->io, orig_pos, SDL_IO_SEEK_SET);
        return -1;
    }

    // POSIX can rename over a file that is still open, which keeps the old
    // handle alive as a fallback until the new one opens. Windows refuses to
    // replace an open file, so close the handle and retry.
    bool renamed = SDL_RenamePath(tmpPath, stream->path);
    if (!renamed) {
        SDL_CloseIO(stream->io);
        stream->io = NULL;
        renamed = SDL_RenamePath(tmpPath, stream->path);
        if (!renamed) SDL_RemovePath(tmpPath);
    }
    SDL_free(tmpPath);

    // Reopen for continued use, falling back to read-only rather than leaving
    // the handle without a stream.
    SDL_IOStream* io = SDL_IOFromFile(stream->path, "r+b");
    if (!io) io = SDL_IOFromFile(stream->path, "rb");
    if (io) {
        if (stream->io) SDL_CloseIO(stream->io);
        stream->io = io;
    }
    if (!stream->io) {
        SDL_SetError("[SDL_Libretro] VFS truncate could not reopen '%s'", stream->path);
        return -1;
    }

    if (!renamed) {
        // The original contents survived; put the position back as it was.
        if (orig_pos >= 0) SDL_SeekIO(stream->io, orig_pos, SDL_IO_SEEK_SET);
        return -1;
    }

    // Restore the position, clamped to the new (smaller) length.
    if (orig_pos >= 0) {
        SDL_SeekIO(stream->io, orig_pos < length ? orig_pos : length, SDL_IO_SEEK_SET);
    }
    return io ? 0 : -1;
}

/**
 * @internal
 */
static int SDL_Libretro_VFS_Stat64(const char* path, int64_t* size) {
    if (!path) return 0;
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(path, &info)) {
        return 0;
    }

    int flags = RETRO_VFS_STAT_IS_VALID;
    if (info.type == SDL_PATHTYPE_DIRECTORY) {
        flags |= RETRO_VFS_STAT_IS_DIRECTORY;
    }

    if (size != NULL) {
        *size = info.size;
    }
    return flags;
}

/**
 * @internal
 * Clamp a 64-bit stat size for the legacy 32-bit stat callback, warning on
 * overflow.
 */
static int32_t SDL_Libretro_VFS_ClampStatSize(const char* path, int64_t size) {
    if (size > SDL_MAX_SINT32) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] VFS stat size %" SDL_PRIs64 " for '%s' exceeds int32. Clamping to SDL_MAX_SINT32.", size, path);
        return SDL_MAX_SINT32;
    }
    return (int32_t)size;
}

/**
 * @internal
 */
static int SDL_Libretro_VFS_Stat(const char* path, int32_t* size) {
    if (!path) return 0;
    int64_t outSize = 0;
    int out = SDL_Libretro_VFS_Stat64(path, &outSize);
    if (size != NULL) {
        *size = SDL_Libretro_VFS_ClampStatSize(path, outSize);
    }
    return out;
}

/**
 * @internal
 */
static int SDL_Libretro_VFS_Mkdir(const char* dir) {
    if (!dir) return -1;
    SDL_PathInfo info;
    if (SDL_GetPathInfo(dir, &info)) return -2; /* already exists */
    return SDL_CreateDirectory(dir) ? 0 : -1;
}

/**
 * @internal
 */
typedef struct {
    char** names;
    bool* isDir;
    size_t count;
    size_t capacity;
    bool includeHidden;
    bool (SDLCALL *getPathInfo)(const char* path, SDL_PathInfo* info);
} SDL_Libretro_DirCollect;

/**
 * @internal
 */
static SDL_EnumerationResult SDLCALL SDL_Libretro_DirCallback(void* userdata, const char* dirname, const char* fname) {
    SDL_Libretro_DirCollect* ctx = (SDL_Libretro_DirCollect*)userdata;
    if (!ctx->includeHidden && fname[0] == '.') return SDL_ENUM_CONTINUE;

    if (ctx->count >= ctx->capacity) {
        size_t newCap = ctx->capacity ? ctx->capacity * 2 : 32;
        // Store each successful realloc back immediately: realloc frees the old block, so on partial failure the cleanup path must not be left holding a dangling pointer (use-after-free / double-free).
        char** newNames = (char**)SDL_realloc(ctx->names, newCap * sizeof(char*));
        if (newNames) ctx->names = newNames;
        bool* newIsDir = (bool*)SDL_realloc(ctx->isDir, newCap * sizeof(bool));
        if (newIsDir) ctx->isDir = newIsDir;
        if (!newNames || !newIsDir) return SDL_ENUM_FAILURE;
        ctx->capacity = newCap;
    }

    ctx->names[ctx->count] = SDL_strdup(fname);
    if (!ctx->names[ctx->count]) return SDL_ENUM_FAILURE;

    /* Determine if entry is a directory. */
    char fullpath[SDL_LIBRETRO_MAX_PATH];
    SDL_snprintf(fullpath, sizeof(fullpath), "%s%s", dirname, fname);
    SDL_PathInfo info;
    ctx->isDir[ctx->count] = ctx->getPathInfo(fullpath, &info) && info.type == SDL_PATHTYPE_DIRECTORY;
    ctx->count++;
    return SDL_ENUM_CONTINUE;
}

/**
 * @internal
 * List a directory into a VFS directory handle, with the given file system's
 * enumerate and path info functions, so PhysFS can share it.
 */
static struct retro_vfs_dir_handle* SDL_Libretro_VFS_OpendirWith(const char* dir, bool include_hidden,
    bool (SDLCALL *enumerate)(const char* path, SDL_EnumerateDirectoryCallback callback, void* userdata),
    bool (SDLCALL *getPathInfo)(const char* path, SDL_PathInfo* info)) {
    if (!dir) return NULL;

    SDL_Libretro_DirCollect ctx;
    SDL_memset(&ctx, 0, sizeof(ctx));
    ctx.includeHidden = include_hidden;
    ctx.getPathInfo = getPathInfo;

    if (!enumerate(dir, SDL_Libretro_DirCallback, &ctx)) {
        // Free partial results on failure.
        for (size_t i = 0; i < ctx.count; i++) SDL_free(ctx.names[i]);
        SDL_free(ctx.names);
        SDL_free(ctx.isDir);
        return NULL;
    }

    struct retro_vfs_dir_handle* h = (struct retro_vfs_dir_handle*)SDL_malloc(sizeof(*h));
    if (!h) {
        for (size_t i = 0; i < ctx.count; i++) SDL_free(ctx.names[i]);
        SDL_free(ctx.names);
        SDL_free(ctx.isDir);
        return NULL;
    }
    h->dir = SDL_strdup(dir);
    if (!h->dir) {
        for (size_t i = 0; i < ctx.count; i++) SDL_free(ctx.names[i]);
        SDL_free(ctx.names);
        SDL_free(ctx.isDir);
        SDL_free(h);
        return NULL;
    }
    h->names = ctx.names;
    h->isDir = ctx.isDir;
    h->count = ctx.count;
    h->index = (size_t)-1; // readdir advances before returning
    return h;
}

/**
 * @internal
 */
static struct retro_vfs_dir_handle* SDL_Libretro_VFS_Opendir(const char* dir, bool include_hidden) {
    return SDL_Libretro_VFS_OpendirWith(dir, include_hidden, SDL_EnumerateDirectory, SDL_GetPathInfo);
}

/**
 * @internal
 */
static bool SDL_Libretro_VFS_Readdir(struct retro_vfs_dir_handle* dirstream) {
    if (!dirstream) return false;
    size_t next = (dirstream->index == (size_t)-1) ? 0 : dirstream->index + 1;
    if (next >= dirstream->count) return false;
    dirstream->index = next;
    return true;
}

/**
 * @internal
 */
static const char* SDL_Libretro_VFS_DirentGetName(struct retro_vfs_dir_handle* dirstream) {
    if (!dirstream || dirstream->index >= dirstream->count) return NULL;
    return dirstream->names[dirstream->index];
}

/**
 * @internal
 */
static bool SDL_Libretro_VFS_DirentIsDir(struct retro_vfs_dir_handle* dirstream) {
    if (!dirstream || dirstream->index >= dirstream->count) return false;
    return dirstream->isDir[dirstream->index];
}

/**
 * @internal
 */
static int SDL_Libretro_VFS_Closedir(struct retro_vfs_dir_handle* dirstream) {
    if (!dirstream) return -1;
    for (size_t i = 0; i < dirstream->count; i++) SDL_free(dirstream->names[i]);
    SDL_free(dirstream->names);
    SDL_free(dirstream->isDir);
    SDL_free(dirstream->dir);
    SDL_free(dirstream);
    return 0;
}

/**
 * Set the Virtual File System the core uses for file access.
 *
 * The interface is copied, so it doesn't need to outlive this call. With the
 * built-in SDL VFS, any NULL member of the given interface falls back to the
 * SDL3 implementation, and passing NULL restores the SDL3 VFS entirely. When
 * built with SDL_LIBRETRO_DISABLE_VFS, the interface is used as-is and NULL
 * leaves the core without a VFS.
 *
 * Call this before loading a core, as cores request the VFS when loading.
 *
 * With PhysFS, a VFS set here takes over the open, stat and opendir that
 * PhysFS overrides, so the core doesn't see inside archives through it.
 *
 * @param lr the libretro context.
 * @param vfs_interface a pointer to a `struct retro_vfs_interface`, or NULL for the default.
 *
 * @see SDL_LIBRETRO_DISABLE_VFS
 * @see retro_vfs_interface
 */
void SDL_Libretro_SetVFS(SDL_Libretro* lr, void* vfs_interface) {
    if (!lr) return;
    struct retro_vfs_interface temp = {0};
    struct retro_vfs_interface* vfs = (struct retro_vfs_interface*)vfs_interface;
    if (vfs == NULL) {
        vfs = &temp;
    }

    lr->vfs_interface.get_path = vfs->get_path != NULL ? vfs->get_path : &SDL_Libretro_VFS_GetPath;
    lr->vfs_interface.open = vfs->open != NULL ? vfs->open : &SDL_Libretro_VFS_Open;
    lr->vfs_interface.close = vfs->close != NULL ? vfs->close : &SDL_Libretro_VFS_Close;
    lr->vfs_interface.size = vfs->size != NULL ? vfs->size : &SDL_Libretro_VFS_Size;
    lr->vfs_interface.tell = vfs->tell != NULL ? vfs->tell : &SDL_Libretro_VFS_Tell;
    lr->vfs_interface.seek = vfs->seek != NULL ? vfs->seek : &SDL_Libretro_VFS_Seek;
    lr->vfs_interface.read = vfs->read != NULL ? vfs->read : &SDL_Libretro_VFS_Read;
    lr->vfs_interface.write = vfs->write != NULL ? vfs->write : &SDL_Libretro_VFS_Write;
    lr->vfs_interface.flush = vfs->flush != NULL ? vfs->flush : &SDL_Libretro_VFS_Flush;
    lr->vfs_interface.remove = vfs->remove != NULL ? vfs->remove : &SDL_Libretro_VFS_Remove;
    lr->vfs_interface.rename = vfs->rename != NULL ? vfs->rename : &SDL_Libretro_VFS_Rename;
    lr->vfs_interface.truncate = vfs->truncate != NULL ? vfs->truncate : &SDL_Libretro_VFS_Truncate;
    lr->vfs_interface.stat = vfs->stat != NULL ? vfs->stat : &SDL_Libretro_VFS_Stat;
    lr->vfs_interface.mkdir = vfs->mkdir != NULL ? vfs->mkdir : &SDL_Libretro_VFS_Mkdir;
    lr->vfs_interface.opendir = vfs->opendir != NULL ? vfs->opendir : &SDL_Libretro_VFS_Opendir;
    lr->vfs_interface.readdir = vfs->readdir != NULL ? vfs->readdir : &SDL_Libretro_VFS_Readdir;
    lr->vfs_interface.dirent_get_name = vfs->dirent_get_name != NULL ? vfs->dirent_get_name : &SDL_Libretro_VFS_DirentGetName;
    lr->vfs_interface.dirent_is_dir = vfs->dirent_is_dir != NULL ? vfs->dirent_is_dir : &SDL_Libretro_VFS_DirentIsDir;
    lr->vfs_interface.closedir = vfs->closedir != NULL ? vfs->closedir : &SDL_Libretro_VFS_Closedir;
    lr->vfs_interface.stat_64 = vfs->stat_64 != NULL ? vfs->stat_64 : &SDL_Libretro_VFS_Stat64;
}

#else /* SDL_LIBRETRO_DISABLE_VFS */

// Without the SDL VFS there are no defaults to fall back on: the given
// interface is used as-is, and NULL leaves the core without a VFS.
/**
 * Set the Virtual File System the core uses for file access.
 *
 * The interface is copied, so it doesn't need to outlive this call. With the
 * built-in SDL VFS, any NULL member of the given interface falls back to the
 * SDL3 implementation, and passing NULL restores the SDL3 VFS entirely. When
 * built with SDL_LIBRETRO_DISABLE_VFS, the interface is used as-is and NULL
 * leaves the core without a VFS.
 *
 * Call this before loading a core, as cores request the VFS when loading.
 *
 * @param lr the libretro context.
 * @param vfs_interface a pointer to a `struct retro_vfs_interface`, or NULL for the default.
 *
 * @see SDL_LIBRETRO_DISABLE_VFS
 * @see retro_vfs_interface
 */
void SDL_Libretro_SetVFS(SDL_Libretro* lr, void* vfs_interface) {
    if (!lr) return;
    if (vfs_interface) {
        lr->vfs_interface = *(struct retro_vfs_interface*)vfs_interface;
    }
    else {
        SDL_zero(lr->vfs_interface);
    }
}

#endif /* !SDL_LIBRETRO_DISABLE_VFS */

#endif /* SDL_LIBRETRO_VFS_IMPL_ONCE */
