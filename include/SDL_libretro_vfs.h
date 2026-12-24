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

/**
 * @internal
 * The highest VFS API version the interface provides every callback of.
 *
 * A custom interface from SDL_Libretro_SetVFS() may predate the v5 and v6
 * callbacks, and is then reported as the version it stops at.
 */
static uint32_t SDL_Libretro_VFS_Version(const struct retro_vfs_interface* vfs) {
    if (!vfs->set_readonly || !vfs->get_mtime || !vfs->set_mtime || !vfs->copy_begin ||
        !vfs->copy_step || !vfs->copy_close || !vfs->dirent_stat) {
        return 4;
    }
    if (!vfs->read_at || !vfs->write_at) return 5;
    return 6;
}

#ifndef SDL_LIBRETRO_DISABLE_VFS

/*
 * SDL_libretro - libretro VFS interface backed by SDL_IOStream
 *
 * Provides GET_VFS_INTERFACE v1–v6.
 */

// Truncating an open file needs the handle SDL_IOStream is using underneath.
#if defined(SDL_PLATFORM_WINDOWS) && !defined(SDL_PLATFORM_CYGWIN)
// Declared by hand to keep <windows.h> out of the including file.
#ifdef __cplusplus
extern "C"
#endif
__declspec(dllimport) int __stdcall SetEndOfFile(void* hFile);
#define SDL_LIBRETRO_VFS_HAVE_SETENDOFFILE
#elif defined(SDL_PLATFORM_UNIX) || defined(SDL_PLATFORM_APPLE) || defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_EMSCRIPTEN)
#include <sys/types.h>
#include <unistd.h>
#define SDL_LIBRETRO_VFS_HAVE_FTRUNCATE
// glibc hides ftruncate() in strict ISO C mode (-std=c99 with no feature test
// macros such as _POSIX_C_SOURCE), so its 64-bit variant is declared by hand.
#if defined(__GLIBC__) && !(defined(_POSIX_C_SOURCE) && _POSIX_C_SOURCE >= 199309L)
extern int ftruncate64(int fd, __off64_t length);
#define SDL_LIBRETRO_VFS_FTRUNCATE(fd, length) ftruncate64(fd, (__off64_t)(length))
#else
#define SDL_LIBRETRO_VFS_FTRUNCATE(fd, length) ftruncate(fd, (off_t)(length))
#endif
#endif

// SDL's filesystem API can't tell or change the read-only state, nor set the
// modification time, so those go through the C runtime.
#if defined(SDL_PLATFORM_WINDOWS) && !defined(SDL_PLATFORM_CYGWIN)
#include <io.h>
#include <sys/stat.h>
#include <sys/utime.h>
#define SDL_LIBRETRO_VFS_HAVE_WSTAT
#elif defined(SDL_PLATFORM_UNIX) || defined(SDL_PLATFORM_APPLE) || defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_EMSCRIPTEN)
#include <sys/stat.h>
#include <utime.h>
#define SDL_LIBRETRO_VFS_HAVE_STAT
#define SDL_LIBRETRO_VFS_HAVE_PREAD
// As with ftruncate(), glibc hides pread() and pwrite() without POSIX.1-2008.
#if defined(__GLIBC__) && !(defined(_POSIX_C_SOURCE) && _POSIX_C_SOURCE >= 200809L)
extern ssize_t pread64(int fd, void* buffer, size_t count, __off64_t offset);
extern ssize_t pwrite64(int fd, const void* buffer, size_t count, __off64_t offset);
#define SDL_LIBRETRO_VFS_PREAD(fd, buffer, count, offset) pread64(fd, buffer, count, (__off64_t)(offset))
#define SDL_LIBRETRO_VFS_PWRITE(fd, buffer, count, offset) pwrite64(fd, buffer, count, (__off64_t)(offset))
#else
#define SDL_LIBRETRO_VFS_PREAD(fd, buffer, count, offset) pread(fd, buffer, count, (off_t)(offset))
#define SDL_LIBRETRO_VFS_PWRITE(fd, buffer, count, offset) pwrite(fd, buffer, count, (off_t)(offset))
#endif
#endif

#ifndef SDL_LIBRETRO_VFS_COPY_STEP
/**
 * How many bytes a VFS copy step moves when the core doesn't give a budget.
 */
#define SDL_LIBRETRO_VFS_COPY_STEP (4 * 1024 * 1024)
#endif

/**
 * @internal
 */
struct retro_vfs_file_handle {
    SDL_IOStream* io;
    char* path;
    unsigned mode;
    int fd; /**< The descriptor positional I/O goes through, -1 when there is none. */
    int64_t appendEnd; /**< Where the next positional append lands. */
    SDL_SpinLock appendLock;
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
    int (*stat)(const char* path, int64_t* size, int64_t* mtime); /**< Stats an entry for dirent_stat. */
};

/**
 * @internal
 */
struct retro_vfs_copy_handle {
    SDL_IOStream* in;
    SDL_IOStream* out;
    char* dst;
    int64_t done;
    int64_t total;
    int status;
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
    h->fd = -1;
#ifdef SDL_LIBRETRO_VFS_HAVE_PREAD
    h->fd = (int)SDL_GetNumberProperty(SDL_GetIOProperties(io), SDL_PROP_IOSTREAM_FILE_DESCRIPTOR_NUMBER, -1);
#endif
    // Positional appends start at the end of the file as it was opened.
    h->appendEnd = SDL_max(SDL_GetIOSize(io), 0);
    h->appendLock = 0;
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

    // At least one of READ or WRITE is required.
    if (!read && !write) return NULL;

    // UPDATE_EXISTING must preserve existing contents rather than truncate,
    // and must not create a missing file: "r+b" does both, with or without
    // read access.
    if (write && update) {
        sdlMode = "r+b";
    }
    else if (read && write) {
        sdlMode = "w+b";
    }
    else if (write) {
        sdlMode = "wb";
    }
    else {
        sdlMode = "rb";
    }

    SDL_IOStream* io = SDL_IOFromFile(path, sdlMode);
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
    size_t n = SDL_ReadIO(stream->io, s, (size_t)SDL_min(len, (uint64_t)SDL_SIZE_MAX));
    if (n == 0 && SDL_GetIOStatus(stream->io) == SDL_IO_STATUS_ERROR) return -1;
    return (int64_t)n;
}

/**
 * @internal
 */
static int64_t SDL_Libretro_VFS_Write(struct retro_vfs_file_handle* stream, const void* s, uint64_t len) {
    if (!stream || !s) return -1;
    size_t n = SDL_WriteIO(stream->io, s, (size_t)SDL_min(len, (uint64_t)SDL_SIZE_MAX));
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
 * The file is resized in place through the native handle SDL has open for it.
 *
 * @param stream An open handle with write access.
 * @param length The target size of the file in bytes. Must be non-negative.
 *
 * @return 0 on success. On error, -1 is returned.
 */
static int64_t SDL_Libretro_VFS_Truncate(struct retro_vfs_file_handle* stream, int64_t length) {
    if (!stream || length < 0) return -1;

    // Read-only handles can't be resized.
    if ((stream->mode & RETRO_VFS_FILE_ACCESS_WRITE) == 0) return -1;

    SDL_PropertiesID props = SDL_GetIOProperties(stream->io);
    if (!props) return -1;

    // Preserve the caller's read/write position across the operation.
    int64_t orig_pos = SDL_TellIO(stream->io);
    bool ok = false;

#if defined(SDL_LIBRETRO_VFS_HAVE_SETENDOFFILE)
    void* handle = SDL_GetPointerProperty(props, SDL_PROP_IOSTREAM_WINDOWS_HANDLE_POINTER, NULL);
    if (!handle) {
        SDL_SetError("[SDL_Libretro] VFS truncate: stream has no file handle");
    }
    // SetEndOfFile() cuts (or extends) at the file pointer. Seeking through
    // SDL also drops its read-ahead buffer.
    else if (SDL_FlushIO(stream->io) && SDL_SeekIO(stream->io, length, SDL_IO_SEEK_SET) >= 0) {
        ok = SetEndOfFile(handle) != 0;
        if (!ok) SDL_SetError("[SDL_Libretro] VFS truncate: SetEndOfFile failed");
    }
#elif defined(SDL_LIBRETRO_VFS_HAVE_FTRUNCATE)
    int fd = (int)SDL_GetNumberProperty(props, SDL_PROP_IOSTREAM_FILE_DESCRIPTOR_NUMBER, -1);
    if (fd < 0) {
        SDL_SetError("[SDL_Libretro] VFS truncate: stream has no file descriptor");
    }
    else if ((int64_t)(off_t)length != length) {
        SDL_SetError("[SDL_Libretro] VFS truncate: length does not fit in off_t");
    }
    // SDL may be buffering through stdio on top of the descriptor. Seeking to
    // the end writes out pending data and discards read-ahead, so nothing
    // stale from beyond the new length is served or written back afterwards.
    else if (SDL_SeekIO(stream->io, 0, SDL_IO_SEEK_END) >= 0 && SDL_FlushIO(stream->io)) {
        ok = SDL_LIBRETRO_VFS_FTRUNCATE(fd, length) == 0;
        if (!ok) SDL_SetError("[SDL_Libretro] VFS truncate: ftruncate failed");
    }
#else
    (void)props;
    SDL_SetError("[SDL_Libretro] VFS truncate is not supported in this build");
#endif

    // Restore the position, on failure too, clamped to the new length.
    if (orig_pos >= 0) {
        SDL_SeekIO(stream->io, (ok && orig_pos > length) ? length : orig_pos, SDL_IO_SEEK_SET);
    }
    return ok ? 0 : -1;
}

#ifdef SDL_LIBRETRO_VFS_HAVE_WSTAT
/**
 * @internal
 * Convert a UTF-8 path for the wide C runtime calls. Free with SDL_free().
 */
static wchar_t* SDL_Libretro_VFS_WidePath(const char* path) {
    return (wchar_t*)SDL_iconv_string("WCHAR_T", "UTF-8", path, SDL_strlen(path) + 1);
}
#endif

/**
 * @internal
 * Whether the current user is barred from writing to the path: the owner
 * write bit is clear, which on Windows mirrors FILE_ATTRIBUTE_READONLY.
 */
static bool SDL_Libretro_VFS_IsReadonly(const char* path) {
#if defined(SDL_LIBRETRO_VFS_HAVE_WSTAT)
    struct _stat64 st;
    wchar_t* wide = SDL_Libretro_VFS_WidePath(path);
    bool readonly = wide && _wstat64(wide, &st) == 0 && (st.st_mode & _S_IWRITE) == 0;
    SDL_free(wide);
    return readonly;
#elif defined(SDL_LIBRETRO_VFS_HAVE_STAT)
    struct stat st;
    return stat(path, &st) == 0 && (st.st_mode & S_IWUSR) == 0;
#else
    (void)path;
    return false;
#endif
}

/**
 * @internal
 * Stat a path, with its modification time in seconds since the Unix epoch.
 *
 * @return A bitmask of RETRO_VFS_STAT flags, or 0 if the path isn't valid.
 */
static int SDL_Libretro_VFS_StatFull(const char* path, int64_t* size, int64_t* mtime) {
    if (!path) return 0;
    SDL_PathInfo info;
    if (!SDL_GetPathInfo(path, &info)) {
        return 0;
    }

    int flags = RETRO_VFS_STAT_IS_VALID;
    if (info.type == SDL_PATHTYPE_DIRECTORY) {
        flags |= RETRO_VFS_STAT_IS_DIRECTORY;
    }
    if (SDL_Libretro_VFS_IsReadonly(path)) {
        flags |= RETRO_VFS_STAT_IS_READONLY;
    }

    if (size != NULL) {
        *size = info.size;
    }
    if (mtime != NULL) {
        // Round down, so times before 1970 match what stat() reports.
        *mtime = info.modify_time / SDL_NS_PER_SECOND - (info.modify_time % SDL_NS_PER_SECOND < 0 ? 1 : 0);
    }
    return flags;
}

/**
 * @internal
 */
static int SDL_Libretro_VFS_Stat64(const char* path, int64_t* size) {
    return SDL_Libretro_VFS_StatFull(path, size, NULL);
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
    if (SDL_GetPathInfo(dir, &info)) {
        // -2 means the directory already exists; anything else in the way is an error.
        return info.type == SDL_PATHTYPE_DIRECTORY ? -2 : -1;
    }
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

    /* Determine if entry is a directory. SDL hands over the directory with a
     * trailing separator; the path is allocated so it is never truncated. */
    char* fullpath = NULL;
    if (SDL_asprintf(&fullpath, "%s%s", dirname, fname) < 0 || !fullpath) return SDL_ENUM_FAILURE;
    SDL_PathInfo info;
    bool isDir = ctx->getPathInfo(fullpath, &info) && info.type == SDL_PATHTYPE_DIRECTORY;
    SDL_free(fullpath);

    ctx->names[ctx->count] = SDL_strdup(fname);
    if (!ctx->names[ctx->count]) return SDL_ENUM_FAILURE;
    ctx->isDir[ctx->count] = isDir;
    ctx->count++;
    return SDL_ENUM_CONTINUE;
}

/**
 * @internal
 * List a directory into a VFS directory handle, with the given file system's
 * enumerate, path info and dirent_stat functions, so PhysFS can share it.
 */
static struct retro_vfs_dir_handle* SDL_Libretro_VFS_OpendirWith(const char* dir, bool include_hidden,
    bool (SDLCALL *enumerate)(const char* path, SDL_EnumerateDirectoryCallback callback, void* userdata),
    bool (SDLCALL *getPathInfo)(const char* path, SDL_PathInfo* info),
    int (*stat)(const char* path, int64_t* size, int64_t* mtime)) {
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
    h->stat = stat;
    return h;
}

/**
 * @internal
 */
static struct retro_vfs_dir_handle* SDL_Libretro_VFS_Opendir(const char* dir, bool include_hidden) {
    return SDL_Libretro_VFS_OpendirWith(dir, include_hidden, SDL_EnumerateDirectory, SDL_GetPathInfo, SDL_Libretro_VFS_StatFull);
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
 * @internal
 * Set or clear the read-only state of a file or directory.
 *
 * Clears every write bit, or restores the owner's; on Windows this is
 * FILE_ATTRIBUTE_READONLY.
 *
 * @return 0 on success, -1 if the path doesn't exist or the platform can't
 * store a read-only state.
 */
static int SDL_Libretro_VFS_SetReadonly(const char* path, int readonly) {
    if (!path || !*path) return -1;
#if defined(SDL_LIBRETRO_VFS_HAVE_WSTAT)
    wchar_t* wide = SDL_Libretro_VFS_WidePath(path);
    if (!wide) return -1;
    int ret = _wchmod(wide, readonly ? _S_IREAD : (_S_IREAD | _S_IWRITE)) == 0 ? 0 : -1;
    SDL_free(wide);
    return ret;
#elif defined(SDL_LIBRETRO_VFS_HAVE_STAT)
    struct stat st;
    if (stat(path, &st) != 0) return -1;
    mode_t mode = st.st_mode & 07777;
    if (readonly) {
        mode &= ~(mode_t)(S_IWUSR | S_IWGRP | S_IWOTH);
    }
    else {
        mode |= S_IWUSR;
    }
    return chmod(path, mode) == 0 ? 0 : -1;
#else
    (void)readonly;
    return -1;
#endif
}

/**
 * @internal
 * Get the modification time of a file or directory, in seconds since the Unix
 * epoch.
 *
 * @return 0 on success, -1 if the path doesn't exist.
 */
static int SDL_Libretro_VFS_GetMtime(const char* path, int64_t* mtime) {
    if (!mtime || SDL_Libretro_VFS_StatFull(path, NULL, mtime) == 0) return -1;
    return 0;
}

/**
 * @internal
 * Set the modification time of a file or directory, in seconds since the Unix
 * epoch. The access time is kept.
 *
 * @return 0 on success, -1 if the path doesn't exist or the platform can't
 * set the time, as the Windows C runtime can't on a directory or a read-only
 * file.
 */
static int SDL_Libretro_VFS_SetMtime(const char* path, int64_t mtime) {
    if (!path || !*path) return -1;
#if defined(SDL_LIBRETRO_VFS_HAVE_WSTAT)
    wchar_t* wide = SDL_Libretro_VFS_WidePath(path);
    if (!wide) return -1;
    struct _stat64 st;
    int ret = -1;
    if (_wstat64(wide, &st) == 0) {
        struct __utimbuf64 times;
        times.actime = st.st_atime;
        times.modtime = mtime;
        ret = _wutime64(wide, &times) == 0 ? 0 : -1;
    }
    SDL_free(wide);
    return ret;
#elif defined(SDL_LIBRETRO_VFS_HAVE_STAT)
    struct stat st;
    struct utimbuf times;
    if (stat(path, &st) != 0 || (int64_t)(time_t)mtime != mtime) return -1;
    times.actime = st.st_atime;
    times.modtime = (time_t)mtime;
    return utime(path, &times) == 0 ? 0 : -1;
#else
    (void)mtime;
    return -1;
#endif
}

/**
 * @internal
 * Close both ends of a copy, removing the destination unless it is complete.
 */
static void SDL_Libretro_VFS_CopyFinish(struct retro_vfs_copy_handle* handle, int status) {
    if (handle->in) SDL_CloseIO(handle->in);
    handle->in = NULL;
    // Closing writes out what is still buffered, so it can fail the copy.
    if (handle->out && !SDL_CloseIO(handle->out)) status = RETRO_VFS_COPY_FAILED;
    handle->out = NULL;
    if (status != RETRO_VFS_COPY_DONE) SDL_RemovePath(handle->dst);
    handle->status = status;
}

/**
 * @internal
 * Start a copy out of an already-open SDL_IOStream.
 *
 * Takes ownership of `in` (closed on failure).
 *
 * @see SDL_Libretro_VFS_CopyBegin()
 */
static struct retro_vfs_copy_handle* SDL_Libretro_VFS_CopyBeginIO(SDL_IOStream* in, const char* dst, unsigned flags) {
    struct retro_vfs_copy_handle* h = NULL;
    int64_t total = SDL_GetIOSize(in);
    SDL_PathInfo info;
    if (total < 0) goto fail;

    if (SDL_GetPathInfo(dst, &info)) {
        if (info.type == SDL_PATHTYPE_DIRECTORY || (flags & RETRO_VFS_COPY_OVERWRITE) == 0) goto fail;
        // Replace rather than rewrite, so a read-only destination doesn't
        // defeat the overwrite. Windows won't remove one until it's writable.
        if (!SDL_RemovePath(dst) && (SDL_Libretro_VFS_SetReadonly(dst, 0) != 0 || !SDL_RemovePath(dst))) goto fail;
    }
    else {
        // Missing parent directories are created.
        const char* last = SDL_strrchr(dst, '/');
#ifdef SDL_PLATFORM_WINDOWS
        const char* backslash = SDL_strrchr(dst, '\\');
        if (backslash > last) last = backslash;
#endif
        if (last && last > dst) {
            char* parent = SDL_strndup(dst, (size_t)(last - dst));
            bool ok = parent && SDL_CreateDirectory(parent) && SDL_GetPathInfo(parent, &info) && info.type == SDL_PATHTYPE_DIRECTORY;
            SDL_free(parent);
            if (!ok) goto fail;
        }
    }

    h = (struct retro_vfs_copy_handle*)SDL_calloc(1, sizeof(*h));
    if (!h) goto fail;
    h->dst = SDL_strdup(dst);
    if (!h->dst) goto fail;
    h->out = SDL_IOFromFile(dst, "wb");
    if (!h->out) goto fail;
    h->in = in;
    h->total = total;
    h->status = RETRO_VFS_COPY_RUNNING;
    return h;

fail:
    if (h) SDL_free(h->dst);
    SDL_free(h);
    SDL_CloseIO(in);
    return NULL;
}

/**
 * @internal
 * Start copying a regular file, without moving any of it yet.
 *
 * @return A handle to step and close, or NULL if the source isn't a regular
 * file, the destination is a directory or exists without
 * RETRO_VFS_COPY_OVERWRITE, or both are the same file.
 */
static struct retro_vfs_copy_handle* SDL_Libretro_VFS_CopyBegin(const char* src, const char* dst, unsigned flags) {
    if (!src || !*src || !dst || !*dst) return NULL;
#ifdef SDL_PLATFORM_WINDOWS
    if (SDL_strcasecmp(src, dst) == 0) return NULL;
#else
    if (SDL_strcmp(src, dst) == 0) return NULL;
#endif
#ifdef SDL_LIBRETRO_VFS_HAVE_STAT
    // Another spelling of the path, or a link, can name the source too, and
    // overwriting removes the destination first. Windows refuses to remove it
    // while the source is open.
    struct stat srcStat, dstStat;
    if (stat(src, &srcStat) == 0 && stat(dst, &dstStat) == 0 &&
        srcStat.st_dev == dstStat.st_dev && srcStat.st_ino == dstStat.st_ino) return NULL;
#endif

    SDL_PathInfo info;
    if (!SDL_GetPathInfo(src, &info) || info.type != SDL_PATHTYPE_FILE) return NULL;

    SDL_IOStream* in = SDL_IOFromFile(src, "rb");
    if (!in) return NULL;
    return SDL_Libretro_VFS_CopyBeginIO(in, dst, flags);
}

/**
 * @internal
 * Advance a copy by at most `max_bytes`, or SDL_LIBRETRO_VFS_COPY_STEP when 0.
 *
 * @return One of the RETRO_VFS_COPY_STATUS values. A failed copy leaves no
 * destination behind.
 */
static int SDL_Libretro_VFS_CopyStep(struct retro_vfs_copy_handle* handle, int64_t max_bytes, int64_t* bytes_done, int64_t* bytes_total) {
    if (!handle) return RETRO_VFS_COPY_FAILED;

    if (handle->status == RETRO_VFS_COPY_RUNNING) {
        int64_t budget = max_bytes > 0 ? max_bytes : SDL_LIBRETRO_VFS_COPY_STEP;
        int status = RETRO_VFS_COPY_RUNNING;
        char buffer[16384];
        while (status == RETRO_VFS_COPY_RUNNING && handle->done < handle->total && budget > 0) {
            size_t n = SDL_ReadIO(handle->in, buffer, (size_t)SDL_min(budget, (int64_t)sizeof(buffer)));
            if (n == 0) {
                // The source shrank underneath: what was copied is the file.
                status = SDL_GetIOStatus(handle->in) == SDL_IO_STATUS_EOF ? RETRO_VFS_COPY_DONE : RETRO_VFS_COPY_FAILED;
            }
            else if (SDL_WriteIO(handle->out, buffer, n) != n) {
                status = RETRO_VFS_COPY_FAILED;
            }
            else {
                handle->done += (int64_t)n;
                budget -= (int64_t)n;
            }
        }
        if (status == RETRO_VFS_COPY_RUNNING && handle->done >= handle->total) {
            status = RETRO_VFS_COPY_DONE;
        }
        if (status != RETRO_VFS_COPY_RUNNING) {
            SDL_Libretro_VFS_CopyFinish(handle, status);
        }
    }

    if (bytes_done) *bytes_done = handle->done;
    if (bytes_total) *bytes_total = handle->total;
    return handle->status;
}

/**
 * @internal
 * Release a copy handle, cancelling the copy if it is still running.
 *
 * @return 0 if the copy had completed, -1 otherwise.
 */
static int SDL_Libretro_VFS_CopyClose(struct retro_vfs_copy_handle* handle) {
    if (!handle) return -1;
    if (handle->status == RETRO_VFS_COPY_RUNNING) {
        SDL_Libretro_VFS_CopyFinish(handle, RETRO_VFS_COPY_FAILED);
    }
    int ret = handle->status == RETRO_VFS_COPY_DONE ? 0 : -1;
    SDL_free(handle->dst);
    SDL_free(handle);
    return ret;
}

/**
 * @internal
 * Stat the entry readdir last returned, through whichever file system the
 * directory was opened from.
 *
 * @return A bitmask of RETRO_VFS_STAT flags, or 0 without a current entry.
 */
static int SDL_Libretro_VFS_DirentStat(struct retro_vfs_dir_handle* dirstream, int64_t* size, int64_t* mtime) {
    if (!dirstream || dirstream->index >= dirstream->count || !dirstream->stat) return 0;

    size_t len = SDL_strlen(dirstream->dir);
    bool separated = len > 0 && (dirstream->dir[len - 1] == '/' || dirstream->dir[len - 1] == '\\');
    char* path = NULL;
    if (SDL_asprintf(&path, "%s%s%s", dirstream->dir, separated ? "" : "/", dirstream->names[dirstream->index]) < 0 || !path) return 0;
    int flags = dirstream->stat(path, size, mtime);
    SDL_free(path);

    // Directories report no size.
    if (size && (flags & RETRO_VFS_STAT_IS_DIRECTORY)) *size = 0;
    return flags;
}

#ifdef SDL_LIBRETRO_VFS_HAVE_PREAD
/**
 * @internal
 * Whether `len` bytes at `offset` can be addressed through the descriptor.
 */
static bool SDL_Libretro_VFS_PositionFits(int64_t offset, uint64_t len) {
    if (len > (uint64_t)(SDL_MAX_SINT64 - offset)) return false;
    int64_t end = offset + (int64_t)len;
    off_t native = (off_t)end;
    return (int64_t)native == end;
}
#endif

/**
 * @internal
 * Read at an offset without moving the handle's position. Safe to call from
 * several threads at once.
 *
 * Reads the file as it is on disk, past anything SDL is still buffering.
 *
 * @return The number of bytes read, 0 at or past the end of the file, or -1
 * on error or when the handle has no file descriptor (Windows, archives).
 */
static int64_t SDL_Libretro_VFS_ReadAt(struct retro_vfs_file_handle* stream, void* s, uint64_t len, int64_t offset) {
    if (!stream || !s || offset < 0) return -1;
#ifdef SDL_LIBRETRO_VFS_HAVE_PREAD
    if (stream->fd < 0 || !SDL_Libretro_VFS_PositionFits(offset, len)) return -1;
    uint64_t total = 0;
    while (total < len) {
        ssize_t n = SDL_LIBRETRO_VFS_PREAD(stream->fd, (char*)s + total, (size_t)SDL_min(len - total, (uint64_t)0x40000000), offset + (int64_t)total);
        if (n < 0) return total > 0 ? (int64_t)total : -1;
        if (n == 0) break;
        total += (uint64_t)n;
    }
    return (int64_t)total;
#else
    (void)len;
    return -1;
#endif
}

/**
 * @internal
 * Write at an offset, or append with RETRO_VFS_WRITE_AT_APPEND, without
 * moving the handle's position. Safe to call from several threads at once.
 *
 * @return The number of bytes written, or -1 on error or when the handle has
 * no file descriptor (Windows, archives).
 */
static int64_t SDL_Libretro_VFS_WriteAt(struct retro_vfs_file_handle* stream, const void* s, uint64_t len, int64_t offset) {
    if (!stream || !s || len > (uint64_t)SDL_MAX_SINT64) return -1;
#ifdef SDL_LIBRETRO_VFS_HAVE_PREAD
    if (stream->fd < 0) return -1;
    if (offset < 0) {
        // Each append claims its place first, so appends from several threads
        // land whole, one after the other.
        SDL_LockSpinlock(&stream->appendLock);
        offset = stream->appendEnd;
        if (SDL_Libretro_VFS_PositionFits(offset, len)) stream->appendEnd += (int64_t)len;
        SDL_UnlockSpinlock(&stream->appendLock);
    }
    if (!SDL_Libretro_VFS_PositionFits(offset, len)) return -1;
    uint64_t total = 0;
    while (total < len) {
        ssize_t n = SDL_LIBRETRO_VFS_PWRITE(stream->fd, (const char*)s + total, (size_t)SDL_min(len - total, (uint64_t)0x40000000), offset + (int64_t)total);
        if (n <= 0) break;
        total += (uint64_t)n;
    }
    return total > 0 ? (int64_t)total : -1;
#else
    (void)offset;
    return -1;
#endif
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
 * The SDL3 implementation covers VFS API v6. Its `dirent_stat`, `read_at` and
 * `write_at` only understand its own handles, so they aren't paired with a
 * custom `readdir`, `read` or `write`: provide your own, or the core is told
 * the interface stops at the version before them (v4 or v5). The same goes
 * for any v5 or v6 member left NULL with SDL_LIBRETRO_DISABLE_VFS.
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
    lr->vfs_interface.set_readonly = vfs->set_readonly != NULL ? vfs->set_readonly : &SDL_Libretro_VFS_SetReadonly;
    lr->vfs_interface.get_mtime = vfs->get_mtime != NULL ? vfs->get_mtime : &SDL_Libretro_VFS_GetMtime;
    lr->vfs_interface.set_mtime = vfs->set_mtime != NULL ? vfs->set_mtime : &SDL_Libretro_VFS_SetMtime;
    lr->vfs_interface.copy_begin = vfs->copy_begin != NULL ? vfs->copy_begin : &SDL_Libretro_VFS_CopyBegin;
    lr->vfs_interface.copy_step = vfs->copy_step != NULL ? vfs->copy_step : &SDL_Libretro_VFS_CopyStep;
    lr->vfs_interface.copy_close = vfs->copy_close != NULL ? vfs->copy_close : &SDL_Libretro_VFS_CopyClose;

    // These came after custom interfaces were written, and only understand SDL
    // VFS handles: a custom readdir, read or write means the handles aren't.
    lr->vfs_interface.dirent_stat = vfs->dirent_stat != NULL ? vfs->dirent_stat : (vfs->readdir != NULL ? NULL : &SDL_Libretro_VFS_DirentStat);
    lr->vfs_interface.read_at = vfs->read_at != NULL ? vfs->read_at : (vfs->read != NULL ? NULL : &SDL_Libretro_VFS_ReadAt);
    lr->vfs_interface.write_at = vfs->write_at != NULL ? vfs->write_at : (vfs->write != NULL ? NULL : &SDL_Libretro_VFS_WriteAt);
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
 * The SDL3 implementation covers VFS API v6. Its `dirent_stat`, `read_at` and
 * `write_at` only understand its own handles, so they aren't paired with a
 * custom `readdir`, `read` or `write`: provide your own, or the core is told
 * the interface stops at the version before them (v4 or v5). The same goes
 * for any v5 or v6 member left NULL with SDL_LIBRETRO_DISABLE_VFS.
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
