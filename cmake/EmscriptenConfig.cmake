# Emscripten Configuration
set(CMAKE_EXECUTABLE_SUFFIX ".html")

# Ship the embed loader and its example page next to the build output, so the
# build directory is directly servable.
configure_file("${PROJECT_SOURCE_DIR}/example/SDL_libretro_embed.js" "${PROJECT_BINARY_DIR}/SDL_libretro_embed.js" COPYONLY)
configure_file("${PROJECT_SOURCE_DIR}/example/SDL_libretro_embed.html" "${PROJECT_BINARY_DIR}/SDL_libretro_embed.html" COPYONLY)
configure_file("${PROJECT_SOURCE_DIR}/example/resources/SDL_libretro_icon.png" "${PROJECT_BINARY_DIR}/SDL_libretro.png" COPYONLY) # Favicon

# Everything below configures the SDL_libretro app, which needs the menu and
# examples. It builds SDL_libretro.html, SDL_libretro.js, SDL_libretro.wasm
# and SDL_libretro.data.
if(NOT TARGET SDL_libretro_app)
    return()
endif()

# Cores written in C++, like snes9x, import libc++ from the frontend. Linking
# the app as C++ links libc++ in, and MAIN_MODULE exports all of it to the
# cores; recent Emscripten releases no longer link C programs that way.
enable_language(CXX)
set_target_properties(SDL_libretro_app PROPERTIES LINKER_LANGUAGE CXX)

# Enabling C++ re-reads Emscripten's platform file, which resets the suffix to .js.
set(CMAKE_EXECUTABLE_SUFFIX ".html")

# Preload the Core Files. DownloadCores only warns when a download fails, so
# skip any core file that's missing rather than failing the link. Each flag
# is a SHELL: group so the repeated --preload-file isn't de-duplicated.
set(SDL_LIBRETRO_PRELOADED_CORES 0)
foreach(CORE IN LISTS SDL_LIBRETRO_CORES)
    foreach(SDL_LIBRETRO_PRELOAD_FILE
            "${SDL_LIBRETRO_CORES_DIR}/${CORE}_libretro.info"
            "${SDL_LIBRETRO_CORES_DIR}/${CORE}_libretro.wasm")
        if(EXISTS "${SDL_LIBRETRO_PRELOAD_FILE}")
            target_link_options(SDL_libretro_app PRIVATE
                "SHELL:--preload-file \"${SDL_LIBRETRO_PRELOAD_FILE}@/cores/\"")
            if(SDL_LIBRETRO_PRELOAD_FILE MATCHES "\\.wasm$")
                math(EXPR SDL_LIBRETRO_PRELOADED_CORES "${SDL_LIBRETRO_PRELOADED_CORES} + 1")
            endif()
        else()
            message(WARNING "Not preloading missing core file: ${SDL_LIBRETRO_PRELOAD_FILE}")
        endif()
    endforeach()
endforeach()

# One missing core is tolerable, but the web build can't load cores from
# anywhere else, so an app with none at all is not worth building or publishing.
if(SDL_LIBRETRO_PRELOADED_CORES EQUAL 0)
    message(FATAL_ERROR "No libretro core is available to preload into the Emscripten SDL_libretro app: "
        "every core download failed. Check the network and re-run the configure step.")
endif()

# The prebuilt cores are SIDE_MODULEs that import libretro-common
# helpers (file streams, VFS, string/path, etc) from the frontend
# rather than bundling them themselves. Considering this, we will
# compile those in and force-export them (--export): the frontend never
# calls them, so the linker would otherwise garbage-collect the objects.
set(SDL_LIBRETRO_COMMON_DIR "${PROJECT_SOURCE_DIR}/vendor/libretro-common")
target_sources(SDL_libretro_app PRIVATE
    "${SDL_LIBRETRO_COMMON_DIR}/compat/compat_strl.c"
    "${SDL_LIBRETRO_COMMON_DIR}/compat/compat_posix_string.c"
    "${SDL_LIBRETRO_COMMON_DIR}/string/stdstring.c"
    "${SDL_LIBRETRO_COMMON_DIR}/encodings/encoding_crc32.c"
    "${SDL_LIBRETRO_COMMON_DIR}/encodings/encoding_deflate.c"
    "${SDL_LIBRETRO_COMMON_DIR}/encodings/encoding_utf.c"
    "${SDL_LIBRETRO_COMMON_DIR}/file/file_path.c"
    "${SDL_LIBRETRO_COMMON_DIR}/file/file_path_io.c"
    "${SDL_LIBRETRO_COMMON_DIR}/streams/file_stream.c"
    "${SDL_LIBRETRO_COMMON_DIR}/streams/file_stream_transforms.c"
    "${SDL_LIBRETRO_COMMON_DIR}/vfs/vfs_implementation.c"
)

# Explicitly call out the exports.
set(SDL_LIBRETRO_CORE_EXPORTS
    filestream_open
    filestream_close
    filestream_read
    filestream_write
    filestream_seek
    filestream_tell
    filestream_gets
    filestream_vfs_init
    filestream_read_file
    rfopen
    rfclose
    rfread
    rfgets
    rfgetc
    rfeof
    rfseek
    rftell
    rinflate_new
    rinflate_free
    rinflate_set_in
    rinflate_set_out
    rinflate_process
    fill_pathname_join
    strlcpy_retro__
    strlcat_retro__
)
list(TRANSFORM SDL_LIBRETRO_CORE_EXPORTS PREPEND "-Wl,--export=")

# Configure the Emscripten options
target_link_options(SDL_libretro_app PRIVATE
    -sMAIN_MODULE=1 # Enables dynamic linking with dlopen()
    -sGL_ENABLE_GET_PROC_ADDRESS=1 # Allows cores to resolve GL at runtime

    # Memory
    #-sALLOW_MEMORY_GROWTH

    # Use a fixed 256MB heap instead of -sALLOW_MEMORY_GROWTH. A fixed
    # heap keeps the buffer non-resizable and is plenty for these cores.
    -sINITIAL_MEMORY=268435456

    # Avoid using ASYNCIFY since it breaks SDL's render loop

    # zlib
    -sUSE_ZLIB=1

    # Used by the menu's Load Game file picker
    -sEXPORTED_RUNTIME_METHODS=ccall,FS
    "--shell-file=${PROJECT_SOURCE_DIR}/example/SDL_libretro.html" # Minimal canvas-only page
    ${SDL_LIBRETRO_CORE_EXPORTS})
