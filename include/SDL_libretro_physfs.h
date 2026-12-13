/**
 * SDL_libretro - zip loading with PhysFS
 *
 * Enabled by defining SDL_LIBRETRO_ENABLE_PHYSFS alongside
 * SDL_LIBRETRO_IMPLEMENTATION; requires the SDL VFS. Without it, the
 * SDL_Libretro_PhysFS_* functions are stubs that fail with an error.
 *
 * @file SDL_libretro_physfs.h
 */

#if defined(SDL_LIBRETRO_IMPLEMENTATION) && !defined(SDL_LIBRETRO_PHYSFS_IMPL_ONCE) && defined(SDL_LIBRETRO_ENABLE_PHYSFS) && !defined(SDL_LIBRETRO_DISABLE_PHYSFS)
#define SDL_LIBRETRO_PHYSFS_IMPL_ONCE

#ifdef SDL_LIBRETRO_DISABLE_VFS
#error "SDL_libretro_physfs requires the SDL VFS; do not define SDL_LIBRETRO_DISABLE_VFS"
#endif

#ifndef SDL_LIBRETRO_PHYSFS_NO_SDL_PHYSFS_IMPLEMENTATION
#define SDL_PHYSFS_IMPLEMENTATION
#endif
#include "SDL_physfs.h"

#ifndef SDL_LIBRETRO_PHYSFS_MOUNT_POINT
/**
 * PhysFS mount point for archives.
 *
 * Will be used to prefix the virtual content paths handed to cores.
 */
#define SDL_LIBRETRO_PHYSFS_MOUNT_POINT "game"
#endif

/**
 * @internal
 * Whether PhysFS can mount `path`, going by its extension.
 *
 * PhysFS runs while a context exists (see SDL_Libretro_PhysFS_Init()), so it
 * knows the archive types it was built with.
 */
static bool SDL_Libretro_PhysFS_IsArchive(const char* path) {
    return path != NULL && SDL_PhysFS_IsArchive(path);
}

#ifdef SDL_LIBRETRO_ENABLE_MENU
/**
 * @internal
 * The archive extensions PhysFS can mount, as a libretro extension list like
 * "zip|7z", for the menu's file filter.
 *
 * @return the list to SDL_free(), or NULL on failure.
 */
static char* SDL_Libretro_PhysFS_GetArchiveExtensions(void) {
    int count = 0;
    char** types = SDL_PhysFS_GetArchiveTypes(&count);
    if (!types) {
        return NULL;
    }

    size_t size = 1;
    for (int i = 0; i < count; i++) {
        size += SDL_strlen(types[i]) + 1;
    }
    char* list = (char*)SDL_calloc(size, 1);
    for (int i = 0; list && i < count; i++) {
        if (i > 0) SDL_strlcat(list, "|", size);
        SDL_strlcat(list, types[i], size);
    }
    SDL_free(types);
    return list;
}
#endif

/**
 * @internal
 * Whether the path is the archive mount point or something under it.
 *
 * The VFS overrides only consult PhysFS for these, so an unrelated relative
 * path can't resolve into something else in the PhysFS search path.
 */
static bool SDL_Libretro_PhysFS_IsMountPath(const char* path) {
    size_t len = SDL_strlen(SDL_LIBRETRO_PHYSFS_MOUNT_POINT);
    return path != NULL && SDL_strncmp(path, SDL_LIBRETRO_PHYSFS_MOUNT_POINT, len) == 0 &&
           (path[len] == '/' || path[len] == '\0');
}

/**
 * @internal
 * PhysFS VFS Open override: opens a file under the archive mount point out of
 * PhysFS, and anything else with the SDL VFS.
 *
 * Both are SDL VFS handles, so the rest of the SDL VFS serves them alike.
 *
 * @see SDL_Libretro_VFS_Open()
 */
static struct retro_vfs_file_handle* SDL_Libretro_PhysFS_VFS_Open(const char* path, unsigned mode, unsigned hints) {
    SDL_PathInfo info;
    if (SDL_Libretro_PhysFS_IsMountPath(path) && (mode & RETRO_VFS_FILE_ACCESS_WRITE) == 0 &&
        SDL_PhysFS_GetPathInfo(path, &info) && info.type == SDL_PATHTYPE_FILE) {
        SDL_IOStream* io = (mode & RETRO_VFS_FILE_ACCESS_READ) != 0 ? SDL_PhysFS_IOFromFile(path, NULL) : NULL;
        return io ? SDL_Libretro_VFS_WrapIO(io, path, mode) : NULL;
    }
    return SDL_Libretro_VFS_Open(path, mode, hints);
}

/**
 * @internal
 * PhysFS stat, falling through to the SDL VFS. Everything under the mount
 * point is in an archive, so it's read-only. An archive entry without a
 * recorded time reports a modification time of 0.
 *
 * @see SDL_Libretro_VFS_StatFull()
 */
static int SDL_Libretro_PhysFS_VFS_StatFull(const char* path, int64_t* size, int64_t* mtime) {
    SDL_PathInfo info;
    if (SDL_Libretro_PhysFS_IsMountPath(path) && SDL_PhysFS_GetPathInfo(path, &info)) {
        int flags = RETRO_VFS_STAT_IS_VALID | RETRO_VFS_STAT_IS_READONLY;
        if (info.type == SDL_PATHTYPE_DIRECTORY) {
            flags |= RETRO_VFS_STAT_IS_DIRECTORY;
        }
        if (size != NULL) {
            *size = (int64_t)info.size;
        }
        if (mtime != NULL) {
            *mtime = (int64_t)(info.modify_time / SDL_NS_PER_SECOND);
        }
        return flags;
    }
    return SDL_Libretro_VFS_StatFull(path, size, mtime);
}

/**
 * @internal
 * PhysFS VFS Stat64 override, falling through to the SDL VFS.
 *
 * @see SDL_Libretro_VFS_Stat64()
 */
static int SDL_Libretro_PhysFS_VFS_Stat64(const char* path, int64_t* size) {
    return SDL_Libretro_PhysFS_VFS_StatFull(path, size, NULL);
}

/**
 * @internal
 * PhysFS VFS GetMtime override, falling through to the SDL VFS. Fails for an
 * archive entry without a recorded time.
 *
 * @see SDL_Libretro_VFS_GetMtime()
 */
static int SDL_Libretro_PhysFS_VFS_GetMtime(const char* path, int64_t* mtime) {
    SDL_PathInfo info;
    if (SDL_Libretro_PhysFS_IsMountPath(path) && SDL_PhysFS_GetPathInfo(path, &info)) {
        if (!mtime || info.modify_time == 0) return -1;
        *mtime = (int64_t)(info.modify_time / SDL_NS_PER_SECOND);
        return 0;
    }
    return SDL_Libretro_VFS_GetMtime(path, mtime);
}

/**
 * @internal
 * PhysFS VFS CopyBegin override: copies a file out of the archive. The
 * destination is always on the real file system.
 *
 * @see SDL_Libretro_VFS_CopyBegin()
 */
static struct retro_vfs_copy_handle* SDL_Libretro_PhysFS_VFS_CopyBegin(const char* src, const char* dst, unsigned flags) {
    SDL_PathInfo info;
    if (SDL_Libretro_PhysFS_IsMountPath(src) && dst && *dst && SDL_strcmp(src, dst) != 0 &&
        SDL_PhysFS_GetPathInfo(src, &info) && info.type == SDL_PATHTYPE_FILE) {
        SDL_IOStream* io = SDL_PhysFS_IOFromFile(src, NULL);
        return io ? SDL_Libretro_VFS_CopyBeginIO(io, dst, flags) : NULL;
    }
    return SDL_Libretro_VFS_CopyBegin(src, dst, flags);
}

/**
 * @internal
 * PhysFS VFS Stat override, falling through to the SDL VFS.
 *
 * @see SDL_Libretro_PhysFS_VFS_Stat64()
 */
static int SDL_Libretro_PhysFS_VFS_Stat(const char* path, int32_t* size) {
    if (!path) return 0;
    int64_t outSize = 0;
    int out = SDL_Libretro_PhysFS_VFS_Stat64(path, &outSize);
    if (size != NULL) {
        *size = SDL_Libretro_VFS_ClampStatSize(path, outSize);
    }
    return out;
}

/**
 * @internal
 * PhysFS VFS Opendir override, falling through to the SDL VFS. The listing
 * is an SDL VFS directory handle, read and closed by the SDL VFS.
 *
 * @see SDL_Libretro_VFS_Opendir()
 */
static struct retro_vfs_dir_handle* SDL_Libretro_PhysFS_VFS_Opendir(const char* dir, bool include_hidden) {
    SDL_PathInfo info;
    if (!SDL_Libretro_PhysFS_IsMountPath(dir) || !SDL_PhysFS_GetPathInfo(dir, &info) || info.type != SDL_PATHTYPE_DIRECTORY) {
        return SDL_Libretro_VFS_Opendir(dir, include_hidden);
    }
    return SDL_Libretro_VFS_OpendirWith(dir, include_hidden, SDL_PhysFS_EnumerateDirectory, SDL_PhysFS_GetPathInfo, SDL_Libretro_PhysFS_VFS_StatFull);
}

/**
 * @internal
 * Unmount the PhysFS archive currently mounted at the mount point, if any.
 *
 * PhysFS refuses to unmount an archive that still has files open. The mount
 * is then kept on record, so it's retried later, and so the next archive
 * load fails rather than being shadowed by this one.
 */
static void SDL_Libretro_PhysFS_ClearMount(SDL_Libretro* lr) {
    if (!lr || lr->physfsMountSource[0] == '\0') return;
    if (SDL_PhysFS_WasInit() && !SDL_PhysFS_Unmount(lr->physfsMountSource) && SDL_PhysFS_GetMountPoint(lr->physfsMountSource) != NULL) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Failed to unmount '%s': %s", lr->physfsMountSource, SDL_GetError());
        return;
    }
    lr->physfsMountSource[0] = '\0';
}

/**
 * Initialize PhysFS and route the libretro VFS through it.
 *
 * SDL_Libretro_Create() calls this, and SDL_Libretro_PhysFS_LoadGame() calls
 * it again before each archive load. Cores can then read content directly
 * from the mounted archive through the VFS. Safe to call repeatedly.
 *
 * PhysFS only overrides the SDL VFS's open, stat, opendir, get_mtime and
 * copy_begin, and only while they're the SDL VFS's own: a VFS set with
 * SDL_Libretro_SetVFS() is left as it is. Archives still load then, with content handed over as bytes, or
 * extracted for cores that need a path.
 *
 * PhysFS is global: one the application already initialized is used as it
 * is, and SDL_Libretro_PhysFS_Quit() shuts it down.
 *
 * Requires the implementation to be compiled with
 * SDL_LIBRETRO_ENABLE_PHYSFS; otherwise it always fails.
 *
 * @param lr the libretro context to install the VFS overrides on.
 * @returns true on success, false if lr is NULL or PhysFS failed to
 *          initialize; call SDL_GetError() for more information.
 *
 * @see SDL_Libretro_PhysFS_Quit()
 * @see SDL_Libretro_SetVFS()
 */
bool SDL_Libretro_PhysFS_Init(SDL_Libretro* lr) {
    if (!lr) return false;

    // A no-op when PhysFS already runs, as it does since SDL_Libretro_Create().
    if (!SDL_PhysFS_Init(NULL)) {
        return false;
    }

    // Anything opened through these is an SDL VFS handle either way, so the
    // rest of the VFS, the SDL one or the application's, serves it as usual.
    if (lr->vfs_interface.open == SDL_Libretro_VFS_Open) {
        lr->vfs_interface.open = SDL_Libretro_PhysFS_VFS_Open;
    }
    if (lr->vfs_interface.stat == SDL_Libretro_VFS_Stat) {
        lr->vfs_interface.stat = SDL_Libretro_PhysFS_VFS_Stat;
    }
    if (lr->vfs_interface.stat_64 == SDL_Libretro_VFS_Stat64) {
        lr->vfs_interface.stat_64 = SDL_Libretro_PhysFS_VFS_Stat64;
    }
    if (lr->vfs_interface.opendir == SDL_Libretro_VFS_Opendir) {
        lr->vfs_interface.opendir = SDL_Libretro_PhysFS_VFS_Opendir;
    }
    if (lr->vfs_interface.get_mtime == SDL_Libretro_VFS_GetMtime) {
        lr->vfs_interface.get_mtime = SDL_Libretro_PhysFS_VFS_GetMtime;
    }
    if (lr->vfs_interface.copy_begin == SDL_Libretro_VFS_CopyBegin) {
        lr->vfs_interface.copy_begin = SDL_Libretro_PhysFS_VFS_CopyBegin;
    }
    return true;
}

/**
 * Shut PhysFS down, unmounting any active archive and taking the PhysFS
 * overrides back out of the VFS.
 *
 * SDL_Libretro_Destroy() calls this.
 *
 * PhysFS is global, so this also shuts down one the application initialized:
 * be done with it first. SDL_Libretro_PhysFS_Init() starts it again.
 *
 * Unload the game first, since a game loaded from an archive still reads
 * from the mount. Safe to call more than once.
 *
 * @param lr the libretro context. NULL is ignored.
 *
 * @see SDL_Libretro_PhysFS_Init()
 */
void SDL_Libretro_PhysFS_Quit(SDL_Libretro* lr) {
    if (!lr) return;
    SDL_Libretro_PhysFS_ClearMount(lr);

    if (lr->vfs_interface.open == SDL_Libretro_PhysFS_VFS_Open) {
        lr->vfs_interface.open = SDL_Libretro_VFS_Open;
    }
    if (lr->vfs_interface.stat == SDL_Libretro_PhysFS_VFS_Stat) {
        lr->vfs_interface.stat = SDL_Libretro_VFS_Stat;
    }
    if (lr->vfs_interface.stat_64 == SDL_Libretro_PhysFS_VFS_Stat64) {
        lr->vfs_interface.stat_64 = SDL_Libretro_VFS_Stat64;
    }
    if (lr->vfs_interface.opendir == SDL_Libretro_PhysFS_VFS_Opendir) {
        lr->vfs_interface.opendir = SDL_Libretro_VFS_Opendir;
    }
    if (lr->vfs_interface.get_mtime == SDL_Libretro_PhysFS_VFS_GetMtime) {
        lr->vfs_interface.get_mtime = SDL_Libretro_VFS_GetMtime;
    }
    if (lr->vfs_interface.copy_begin == SDL_Libretro_PhysFS_VFS_CopyBegin) {
        lr->vfs_interface.copy_begin = SDL_Libretro_VFS_CopyBegin;
    }

    if (!SDL_PhysFS_Quit()) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Failed to shut down PhysFS: %s", SDL_GetError());
    }

    // Shutting down unmounts everything.
    if (!SDL_PhysFS_WasInit()) {
        lr->physfsMountSource[0] = '\0';
    }
}

/**
 * @internal
 * A list of files within a directory.
 * @see SDL_Libretro_PhysFS_PickContent()
 */
typedef struct SDL_Libretro_PhysFS_FileList {
    char** paths;
    int count;
} SDL_Libretro_PhysFS_FileList;

/**
 * @internal
 * Whether a path in an archive is something macOS added rather than content:
 * anything in a "__MACOSX" directory, or named starting with "._". These
 * carry the content's name and extension, so would otherwise get picked.
 */
static bool SDL_Libretro_PhysFS_IsMacJunk(const char* path) {
    for (const char* part = path; *part != '\0';) {
        const char* end = SDL_strchr(part, '/');
        size_t len = end ? (size_t)(end - part) : SDL_strlen(part);
        if ((len == 8 && SDL_strncmp(part, "__MACOSX", 8) == 0) || SDL_strncmp(part, "._", 2) == 0) {
            return true;
        }
        if (!end) break;
        part = end + 1;
    }
    return false;
}

/**
 * @internal
 * Recursively collect the regular files under `dir` in the PhysFS search path.
 *
 * Skips what macOS adds to a .zip: the "__MACOSX" directory and "._" files,
 * which carry the content's name and extension but aren't content.
 */
static void SDL_Libretro_PhysFS_CollectFiles(const char* dir, SDL_Libretro_PhysFS_FileList* list) {
    // A NULL pattern lists the whole tree, depth first, relative to `dir`.
    int count = 0;
    char** entries = SDL_PhysFS_GlobDirectory(dir, NULL, 0, &count);
    if (!entries) return;

    list->paths = count > 0 ? (char**)SDL_calloc((size_t)count, sizeof(char*)) : NULL;
    for (int e = 0; list->paths && e < count; e++) {
        if (SDL_Libretro_PhysFS_IsMacJunk(entries[e])) continue;
        char full[SDL_LIBRETRO_MAX_PATH];
        SDL_snprintf(full, sizeof(full), "%s/%s", dir, entries[e]);
        SDL_PathInfo info;
        if (!SDL_PhysFS_GetPathInfo(full, &info) || info.type != SDL_PATHTYPE_FILE) continue;
        list->paths[list->count] = SDL_strdup(full);
        if (list->paths[list->count]) list->count++;
    }
    SDL_free(entries);
}

/**
 * @internal
 * Whether content with the extension `ext` can be loaded: by the loaded core
 * when its valid extensions are known (`validExts`), otherwise by any core in
 * the library. With neither to go by, anything goes.
 */
static bool SDL_Libretro_PhysFS_IsLoadableExtension(const SDL_Libretro* lr, const char* ext, const char* validExts) {
    if (validExts[0] != '\0') {
        return SDL_Libretro_ExtensionInList(ext, validExts);
    }
    for (unsigned c = 0; c < lr->coreLibraryCount; c++) {
        if (SDL_Libretro_ExtensionInList(ext, lr->coreLibrary[c].supported_extensions)) {
            return true;
        }
    }
    return lr->coreLibraryCount == 0;
}

/**
 * @internal
 * Pick the content file within the mounted archive.
 *
 * Tries each strategy in turn, stopping at the first match:
 * 1. Disc metadata: First .m3u playlist, then the first .cue sheet, so
 *    CD-based cores receive the descriptor rather than a raw track. Only
 *    considered when the loaded core advertises that extension.
 * 2. A loadable entry whose base name matches the archive's ("mario.zip" >
 *    "mario.nes", but not "mario.nfo").
 * 3. The first entry whose extension is in the loaded core's valid
 *    extensions. Without a loaded core, it'll pick the first entry that
 *    any core recognizes.
 * 4. Without a loaded core, grab the first file.
 *
 * Subdirectories are searched recursively.
 *
 * @param lr the libretro context, for the loaded core and core library.
 * @param mountPoint the PhysFS mount point the archive is mounted at.
 * @param archivePath the OS path of the archive (used for the base name).
 * @param validExts the core's valid extensions, or "" to accept any
 *                  recognized content.
 * @param dst receives the virtual path of the pick.
 * @param dstSize the size of dst in bytes.
 * @return true if a candidate was found and copied into `dst`.
 */
static bool SDL_Libretro_PhysFS_PickContent(SDL_Libretro* lr, const char* mountPoint, const char* archivePath, const char* validExts, char* dst, size_t dstSize) {
    SDL_Libretro_PhysFS_FileList list = {0};
    SDL_Libretro_PhysFS_CollectFiles(mountPoint, &list);

    bool hasExts = validExts != NULL && validExts[0] != '\0';

    // Get the archive's filename.
    char archiveName[SDL_LIBRETRO_MAX_PATH];
    SDL_Libretro_GetFileName(archiveName, sizeof(archiveName), archivePath, false);

    // Search for the file to load within the archive.
    const char* found = NULL;

    // Pass 1: Disc metadata, gated on the core actually supporting it.
    static const char* discExts[] = {"m3u", "cue"};
    for (size_t d = 0; !found && d < SDL_arraysize(discExts); d++) {
        if (hasExts && !SDL_Libretro_ExtensionInList(discExts[d], validExts)) continue;
        for (int i = 0; !found && i < list.count; i++) {
            if (SDL_strcasecmp(SDL_Libretro_GetExtension(list.paths[i]), discExts[d]) == 0) {
                found = list.paths[i];
            }
        }
    }

    // Pass 2: Base name matching the archive's, among the loadable entries,
    // so a "mario.nfo" next to "mario.nes" doesn't win just by sorting first.
    for (int i = 0; !found && i < list.count; i++) {
        char entryName[SDL_LIBRETRO_MAX_PATH];
        SDL_Libretro_GetFileName(entryName, sizeof(entryName), list.paths[i], false);
        if (SDL_strcasecmp(entryName, archiveName) == 0 &&
            SDL_Libretro_PhysFS_IsLoadableExtension(lr, SDL_Libretro_GetExtension(list.paths[i]), validExts)) {
            found = list.paths[i];
        }
    }

    // Pass 3: extension known to the loaded core, or to any core in the library.
    for (int i = 0; !found && i < list.count; i++) {
        if (SDL_Libretro_PhysFS_IsLoadableExtension(lr, SDL_Libretro_GetExtension(list.paths[i]), validExts)) {
            found = list.paths[i];
        }
    }

    // Pass 4: No file found, so assume it's the first file.
    if (!found && !hasExts && list.count > 0) {
        found = list.paths[0];
    }

    if (found) {
        SDL_strlcpy(dst, found, dstSize);
    }

    // Clear the file list.
    for (int i = 0; i < list.count; i++) {
        SDL_free(list.paths[i]);
    }
    SDL_free(list.paths);

    return found != NULL;
}

/**
 * @internal
 * Extract every file in the mounted archive into a new temp directory.
 *
 * For need_fullpath cores that read files from the OS rather than the VFS:
 * the picked content may refer to other files in the archive, like a .cue
 * sheet's tracks or an .m3u's discs, so they're all extracted, keeping the
 * archive's layout. The directory is named after the archive.
 *
 * @param lr the libretro context.
 * @param archivePath the OS path of the archive (used for the name).
 * @param dir receives the new directory, ending in a slash.
 * @param dirSize the size of `dir` in bytes.
 * @returns true when every file was extracted; on failure nothing is left behind.
 */
static bool SDL_Libretro_PhysFS_ExtractArchive(SDL_Libretro* lr, const char* archivePath, char* dir, size_t dirSize) {
    char tempDir[SDL_LIBRETRO_MAX_PATH];
    if (!SDL_Libretro_GetTempDirectory(lr, tempDir, sizeof(tempDir))) {
        return false;
    }
    char name[SDL_LIBRETRO_MAX_PATH];
    if (SDL_Libretro_GetFileName(name, sizeof(name), archivePath, false) == 0) {
        SDL_strlcpy(name, "content", sizeof(name));
    }

    // A directory already there was left behind by a run that didn't get to
    // unload this archive, so it's replaced, and leftovers never pile up.
    // Only a second instance running the same archive out of the same save
    // directory could still be using it, and those already share save files.
    SDL_snprintf(dir, dirSize, "%s%s/", tempDir, name);
    SDL_Libretro_RemoveTree(dir);

    // Files are streamed out, so a large entry is never held in memory whole.
    if (!SDL_PhysFS_ExtractDirectory(SDL_LIBRETRO_PHYSFS_MOUNT_POINT, dir)) {
        SDL_SetError("[SDL_Libretro] Failed to extract '%s' to '%s': %s", archivePath, dir, SDL_GetError());
        SDL_Libretro_RemoveTree(dir);
        return false;
    }
    return true;
}

#ifdef SDL_LIBRETRO_ENABLE_MENU
/**
 * @internal
 * For an archive, the virtual path of the content a load would pick from it,
 * without loading it. Used by the menu's core picker.
 *
 * @param validExts the core's valid extensions, or "" for the pick a load
 *                  without a core would make.
 * @return true when `path` is an archive and content was found in it.
 */
static bool SDL_Libretro_PhysFS_PeekContent(SDL_Libretro* lr, const char* path, const char* validExts, char* dst, size_t dstSize) {
    if (!lr || !path || !SDL_Libretro_PhysFS_IsArchive(path) || !SDL_Libretro_PhysFS_Init(lr)) {
        return false;
    }

    // Already mounted for the running game: inspect it in place rather than
    // mounting a second copy of the same archive.
    if (SDL_strcmp(path, lr->physfsMountSource) == 0) {
        return SDL_Libretro_PhysFS_PickContent(lr, SDL_LIBRETRO_PHYSFS_MOUNT_POINT, path, validExts, dst, dstSize);
    }

    // A private mount point keeps any running game's mount intact.
    const char* peekMount = SDL_LIBRETRO_PHYSFS_MOUNT_POINT "_peek";
    // Mounting fails for a path the application already mounted, as that mount
    // isn't this context's to unmount.
    if (!SDL_PhysFS_Mount(path, peekMount, true)) {
        return false;
    }
    bool found = SDL_Libretro_PhysFS_PickContent(lr, peekMount, path, validExts, dst, dstSize);
    SDL_PhysFS_Unmount(path);
    return found;
}
#endif

/**
 * @internal
 * Hand the raw archive to the plain loader: by its path, or, when `data` is
 * not NULL, from the archive bytes known by `gamePath`. Doesn't free `data`.
 */
static bool SDL_Libretro_PhysFS_LoadRaw(SDL_Libretro* lr, const char* gamePath, const void* data, size_t size) {
    if (!data) {
        return SDL_Libretro_LoadGameFile(lr, gamePath);
    }
    SDL_IOStream* io = SDL_IOFromConstMem(data, size);
    return io != NULL && SDL_Libretro_LoadGame_IO(lr, io, gamePath, true);
}

/**
 * @internal
 * Shared body of SDL_Libretro_PhysFS_LoadGame() and
 * SDL_Libretro_PhysFS_LoadGame_IO() for an archive.
 *
 * Loads the archive at `gamePath`, or, when `data` is not NULL, the archive
 * bytes in `data` known by `gamePath`. Takes ownership of `data`: once
 * mounted, PhysFS frees it on unmount. Any running game must be unloaded.
 */
static bool SDL_Libretro_PhysFS_LoadArchive(SDL_Libretro* lr, const char* gamePath, void* data, size_t size) {
    // Initialize PhysFS on demand, and mount the archive. Fall back to the
    // plain loader on failure, or when a loaded core parses archives itself.
    bool mounted = false;
    bool coreTakesArchive = SDL_Libretro_IsCoreReady(lr) &&
        (lr->core.blockExtract || SDL_Libretro_ExtensionInList(SDL_Libretro_GetExtension(gamePath), lr->core.validExtensions));

    // The mount is unmounted by its path, so it has to fit the record of it.
    if (SDL_strlen(gamePath) >= sizeof(lr->physfsMountSource)) {
        SDL_free(data);
        return SDL_SetError("[SDL_Libretro] Archive path is too long");
    }

    // Every archive mounts at the same point, so one that couldn't be
    // unmounted would have its files served in place of this archive's.
    if (!coreTakesArchive && lr->physfsMountSource[0] != '\0') {
        SDL_free(data);
        return SDL_SetError("[SDL_Libretro] Cannot load '%s': the archive '%s' is still in use and could not be unmounted", gamePath, lr->physfsMountSource);
    }

    if (SDL_Libretro_PhysFS_Init(lr) && !coreTakesArchive) {
        // A path the application already mounted isn't this context's to mount
        // or unmount, so the load fails rather than falling back to the raw
        // archive.
        if (SDL_PhysFS_GetMountPoint(gamePath) != NULL) {
            SDL_free(data);
            return SDL_SetError("[SDL_Libretro] Cannot load '%s': it is already mounted in PhysFS", gamePath);
        }
        if (data) {
            // PhysFS frees the buffer with SDL_free() when it's unmounted, but
            // a failed mount leaves it here.
            mounted = SDL_PhysFS_MountFromMem(data, size, gamePath, SDL_LIBRETRO_PHYSFS_MOUNT_POINT, true);
        }
        else {
            mounted = SDL_PhysFS_Mount(gamePath, SDL_LIBRETRO_PHYSFS_MOUNT_POINT, true);
        }
        if (!mounted) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Failed to mount '%s': %s", gamePath, SDL_GetError());
        }
    }
    if (!mounted) {
        bool result = SDL_Libretro_PhysFS_LoadRaw(lr, gamePath, data, size);
        SDL_free(data);
        return result;
    }

    // Remember which archive was mounted.
    SDL_strlcpy(lr->physfsMountSource, gamePath, sizeof(lr->physfsMountSource));

    // Find the content to load within the mount.
    char virtualPath[SDL_LIBRETRO_MAX_PATH];
    if (!SDL_Libretro_PhysFS_PickContent(lr, SDL_LIBRETRO_PHYSFS_MOUNT_POINT, gamePath,
                                         SDL_Libretro_IsCoreReady(lr) ? lr->core.validExtensions : "",
                                         virtualPath, sizeof(virtualPath))) {
        SDL_Libretro_PhysFS_ClearMount(lr);
        SDL_SetError("[SDL_Libretro] No suitable content found inside '%s'", gamePath);
        return false;
    }

    // The core must be loaded to resolve need_fullpath for the picked file.
    // It's picked by the content and the archive; one that takes the archive
    // unextracted (block_extract) gets the raw archive.
    if (!SDL_Libretro_IsCoreReady(lr)) {
        const SDL_Libretro_CoreInfo* info = SDL_Libretro_LoadCoreForGame(lr, virtualPath, gamePath);
        if (!info) {
            SDL_Libretro_PhysFS_ClearMount(lr);
            return false;
        }
        if (SDL_Libretro_CoreTakesArchive(info, gamePath)) {
            if (!data) {
                SDL_Libretro_PhysFS_ClearMount(lr);
                return SDL_Libretro_LoadGameFile(lr, gamePath);
            }
            // Unmounting frees the mounted buffer, so load from it first.
            bool result = SDL_Libretro_PhysFS_LoadRaw(lr, gamePath, data, size);
            SDL_Libretro_PhysFS_ClearMount(lr);
            return result;
        }
    }

    // Attempt to load the content. It's named after the archive rather than
    // the file inside, so archives holding a file of the same name keep
    // separate save files.
    bool result = false;
    bool needFullpath = SDL_Libretro_ContentNeedsFullpath(lr, SDL_Libretro_GetExtension(virtualPath));
    if (needFullpath && lr->core.usedVFS) {
        // VFS-aware full-path core: pass the virtual path; the PhysFS-backed
        // VFS serves it straight out of the mount.
        result = SDL_Libretro_LoadGameCommon(lr, virtualPath, NULL, gamePath, NULL, NULL, 0);
        if (!result) {
            // A core may ask for the VFS and still open some files itself.
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Loading '%s' through the VFS failed (%s); retrying with the archive extracted", virtualPath, SDL_GetError());
        }
    }
    if (needFullpath && !result) {
        // Full-path core that reads from the OS: extract the archive, so the
        // content finds any files it refers to, and load from there. The
        // failed load above left no game loaded, so the mount is still there.
        char dir[SDL_LIBRETRO_MAX_PATH];
        result = SDL_Libretro_PhysFS_ExtractArchive(lr, gamePath, dir, sizeof(dir));
        if (result) {
            char path[SDL_LIBRETRO_MAX_PATH];
            SDL_snprintf(path, sizeof(path), "%s%s", dir, virtualPath + SDL_strlen(SDL_LIBRETRO_PHYSFS_MOUNT_POINT "/"));
            result = SDL_Libretro_LoadGameCommon(lr, path, NULL, gamePath, NULL, NULL, 0);
            if (result) {
                SDL_strlcpy(lr->core.contentTempDir, dir, sizeof(lr->core.contentTempDir));
            }
            else {
                SDL_Libretro_RemoveTree(dir);
            }
        }
    }
    else if (!needFullpath) {
        // Byte-oriented cores get the content bytes, and, unless the archive
        // came from a stream, where it is and which file in it they are.
        const char* archiveFile = data ? NULL : virtualPath + SDL_strlen(SDL_LIBRETRO_PHYSFS_MOUNT_POINT "/");
        size_t contentSize = 0;
        void* content = SDL_PhysFS_LoadFile(virtualPath, &contentSize);
        result = content != NULL && SDL_Libretro_LoadGameCommon(lr, virtualPath, NULL, gamePath, archiveFile, content, contentSize);
    }

    if (!result) {
        SDL_Libretro_PhysFS_ClearMount(lr);
    }
    return result;
}

/**
 * Archive-aware replacement for SDL_Libretro_LoadGame().
 *
 * Content that isn't an archive loads exactly like SDL_Libretro_LoadGame(). For
 * an archive, it is mounted with PhysFS and the content inside is handed to
 * the core: as a data buffer for byte-oriented cores, or by its virtual path in
 * a PhysFS-backed VFS for full-path cores that use the libretro VFS. Full-path
 * cores that read files from the OS get the whole archive extracted to a temp
 * directory instead, so content like a .cue sheet finds its tracks; it's
 * removed when the game unloads.
 * A core that asks for the VFS but fails to load the virtual path gets a second
 * try with the archive extracted the same way.
 *
 * The content is named after the archive, not the file inside it, so the save
 * files (see SDL_Libretro_GetSavePath()) of two archives that hold a file of
 * the same name stay apart. The content extension is still the inner file's.
 * RETRO_ENVIRONMENT_GET_GAME_INFO_EXT follows libretro.h: a byte-oriented core
 * sees file_in_archive with the archive's path, directory and name, and the
 * file's path inside it; a full-path core, and any core when the archive came
 * from a stream, sees the content file's own name and directory.
 * SRAM and menu save states left under the inner file's name still load when
 * the archive has none of its own.
 *
 * Archives are any type PhysFS can mount, such as .zip and .7z. The raw
 * archive is handed over unextracted instead when the loaded core reports
 * block_extract or lists the archive's extension in its valid extensions, or,
 * with no core loaded, when the core picked from the library lists it and
 * sets block_extract in its .info file.
 *
 * Any running game is unloaded and any previous archive unmounted first. If
 * that archive still has files open, it can't be unmounted and the load fails.
 * The "__MACOSX" directory and "._" files macOS adds to an archive are ignored.
 * PhysFS is initialized on demand; if that or mounting the archive fails, the
 * archive falls back to a plain SDL_Libretro_LoadGame()-style load. Without a
 * loaded core, the core is picked from the library by the chosen content file
 * and the archive (see SDL_Libretro_FindCoresForContent()).
 *
 * SDL_Libretro_LoadGame() will call this automatically when loading an archive,
 * so there is no need to call it directly. Requires the implementation to be
 * compiled with SDL_LIBRETRO_ENABLE_PHYSFS; otherwise it always fails.
 *
 * @param lr the libretro context.
 * @param gamePath the OS path of the content or archive. May be NULL for a
 *                 content-less core load.
 * @returns true when the game loaded, false on failure, including when lr is
 *          NULL, no suitable content is found inside the archive, no core can
 *          run it, or the archive is already mounted in PhysFS by the
 *          application; call SDL_GetError() for more information.
 *
 * @see SDL_Libretro_LoadGame()
 */
bool SDL_Libretro_PhysFS_LoadGame(SDL_Libretro* lr, const char* gamePath) {
    if (!lr) return false;

    // Unload any running game before touching the mount. Otherwise the old
    // archive is pulled out from under it before retro_unload_game(), and the
    // unload inside SDL_Libretro_LoadGameFile() would unmount the new one.
    SDL_Libretro_UnloadGame(lr);
    SDL_Libretro_PhysFS_ClearMount(lr);

    // Load the core without content.
    if (!gamePath) {
        return SDL_Libretro_LoadGameFile(lr, NULL);
    }

    // If it's not an archive, load it as normal.
    if (!SDL_Libretro_PhysFS_IsArchive(gamePath)) {
        return SDL_Libretro_LoadGameFile(lr, gamePath);
    }

    return SDL_Libretro_PhysFS_LoadArchive(lr, gamePath, NULL, 0);
}

/**
 * Archive-aware replacement for SDL_Libretro_LoadGame_IO().
 *
 * Works like SDL_Libretro_PhysFS_LoadGame(), reading the content from `src`
 * rather than from disk. When `path` names an archive, the stream is read into
 * memory and mounted with PhysFS, which keeps the buffer until the game
 * unloads; the content inside is then picked and handed to the core the same
 * way. Anything else loads exactly like SDL_Libretro_LoadGame_IO().
 *
 * Requires the implementation to be compiled with SDL_LIBRETRO_ENABLE_PHYSFS;
 * otherwise it always fails, closing `src` when `closeio` is true.
 *
 * @param lr the libretro context.
 * @param src the stream to read the content or archive from.
 * @param path the path the content is known by; its extension decides whether
 *             it's treated as an archive.
 * @param closeio if true, close `src` before returning, even on failure.
 * @returns true when the game loaded, false on failure, including when lr,
 *          src, or path is NULL, no suitable content is found inside the
 *          archive, or no core can run it; call SDL_GetError() for more
 *          information.
 *
 * @see SDL_Libretro_PhysFS_LoadGame()
 * @see SDL_Libretro_LoadGame_IO()
 */
bool SDL_Libretro_PhysFS_LoadGame_IO(SDL_Libretro* lr, SDL_IOStream* src, const char* path, bool closeio) {
    if (!lr || !src || !path) {
        if (src && closeio) SDL_CloseIO(src);
        return SDL_InvalidParamError("src, path");
    }

    // Unload any running game before touching the mount, as in
    // SDL_Libretro_PhysFS_LoadGame().
    SDL_Libretro_UnloadGame(lr);
    SDL_Libretro_PhysFS_ClearMount(lr);

    // If it's not an archive, load it as normal.
    if (!SDL_Libretro_PhysFS_IsArchive(path)) {
        return SDL_Libretro_LoadGame_IO(lr, src, path, closeio);
    }

    // Read the archive into memory, so PhysFS can keep reading it after the
    // stream is gone.
    size_t size = 0;
    void* data = SDL_LoadFile_IO(src, &size, closeio);
    if (!data) return false;
    return SDL_Libretro_PhysFS_LoadArchive(lr, path, data, size);
}

#else

bool SDL_Libretro_PhysFS_Init(SDL_Libretro* lr) {
    (void)lr;
    return SDL_SetError("SDL_Libretro_PhysFS not enabled");
}

void SDL_Libretro_PhysFS_Quit(SDL_Libretro* lr) {
    (void)lr;
}

bool SDL_Libretro_PhysFS_LoadGame(SDL_Libretro* lr, const char* gamePath) {
    (void)lr;
    (void)gamePath;
    return SDL_SetError("SDL_Libretro_PhysFS not enabled");
}

bool SDL_Libretro_PhysFS_LoadGame_IO(SDL_Libretro* lr, SDL_IOStream* src, const char* path, bool closeio) {
    (void)lr;
    (void)path;
    if (src && closeio) SDL_CloseIO(src);
    return SDL_SetError("SDL_Libretro_PhysFS not enabled");
}

static void SDL_Libretro_PhysFS_ClearMount(SDL_Libretro* lr) {
    (void)lr;
}

#endif
