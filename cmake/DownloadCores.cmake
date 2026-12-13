set(SDL_LIBRETRO_CORES
    snes9x
    fceumm
    genesis_plus_gx
)

file(MAKE_DIRECTORY "${SDL_LIBRETRO_CORES_DIR}")

# The cores are prebuilt binaries from floating "latest"/"nightly" URLs, which
# the example app then loads and runs. Those URLs change content daily, so
# they can't be pinned with EXPECTED_HASH; the download is at least held to a
# verified TLS connection (off by default before CMake 3.31) and to timeouts,
# so a stalled server can't hang the configure step.
set(SDL_LIBRETRO_DOWNLOAD_ARGS
    TLS_VERIFY ON
    TIMEOUT 300
    INACTIVITY_TIMEOUT 30
)

function(sdl_libretro_download_cores)
    file(MAKE_DIRECTORY "${SDL_LIBRETRO_CORES_DIR}")
    foreach(URL IN LISTS ARGN)
        get_filename_component(ARCHIVE_NAME "${URL}" NAME)
        set(ARCHIVE_PATH "${PROJECT_BINARY_DIR}/${ARCHIVE_NAME}")

        # Each archive holds a single core named after it, minus the .zip.
        get_filename_component(CORE_NAME "${URL}" NAME_WLE)
        if(EXISTS "${SDL_LIBRETRO_CORES_DIR}/${CORE_NAME}")
            message(STATUS "Core ${CORE_NAME} already present, skipping")
            continue()
        endif()

        if(NOT EXISTS "${ARCHIVE_PATH}")
            message(STATUS "Downloading ${URL}")
            file(DOWNLOAD "${URL}" "${ARCHIVE_PATH}"
                STATUS DOWNLOAD_STATUS
                SHOW_PROGRESS
                ${SDL_LIBRETRO_DOWNLOAD_ARGS}
            )
            list(GET DOWNLOAD_STATUS 0 STATUS_CODE)
            list(GET DOWNLOAD_STATUS 1 STATUS_MSG)
            if(NOT STATUS_CODE EQUAL 0)
                message(WARNING "Failed to download ${URL}: ${STATUS_MSG}")
                file(REMOVE "${ARCHIVE_PATH}")
                continue()
            endif()
        endif()

        message(STATUS "Extracting ${ARCHIVE_NAME} to ${SDL_LIBRETRO_CORES_DIR}")
        execute_process(
            COMMAND ${CMAKE_COMMAND} -E tar xf "${ARCHIVE_PATH}"
            WORKING_DIRECTORY "${SDL_LIBRETRO_CORES_DIR}"
            RESULT_VARIABLE EXTRACT_RESULT
        )
        if(NOT EXTRACT_RESULT EQUAL 0)
            # Remove the broken archive, and anything it half-extracted, so
            # the next configure downloads it again rather than skipping it.
            message(WARNING "Failed to extract ${ARCHIVE_NAME}")
            file(REMOVE "${ARCHIVE_PATH}" "${SDL_LIBRETRO_CORES_DIR}/${CORE_NAME}")
        endif()
    endforeach()
endfunction()

function(sdl_libretro_download_nightly_cores BASE_URL EXT)
    set(URLS "")
    foreach(CORE IN LISTS SDL_LIBRETRO_CORES)
        list(APPEND URLS "${BASE_URL}/${CORE}_libretro${EXT}.zip")
    endforeach()
    sdl_libretro_download_cores(${URLS})
endfunction()

# Downloads pre-built wasm SIDE_MODULE cores.
# https://github.com/konsumer/libretro-wasm-cores
function(sdl_libretro_download_wasm_cores BASE_URL)
    file(MAKE_DIRECTORY "${SDL_LIBRETRO_CORES_DIR}")
    foreach(CORE IN LISTS SDL_LIBRETRO_CORES)
        set(WASM_URL "${BASE_URL}/${CORE}_libretro.wasm")
        set(WASM_DST "${SDL_LIBRETRO_CORES_DIR}/${CORE}_libretro.wasm")
        if(NOT EXISTS "${WASM_DST}")
            message(STATUS "Downloading wasm core: ${CORE}")
            file(DOWNLOAD "${WASM_URL}" "${WASM_DST}"
                STATUS DOWNLOAD_STATUS
                SHOW_PROGRESS
                ${SDL_LIBRETRO_DOWNLOAD_ARGS}
            )
            list(GET DOWNLOAD_STATUS 0 STATUS_CODE)
            list(GET DOWNLOAD_STATUS 1 STATUS_MSG)
            if(NOT STATUS_CODE EQUAL 0)
                message(WARNING "Failed to download ${CORE}: ${STATUS_MSG}")
                file(REMOVE "${WASM_DST}")
            endif()
        endif()
    endforeach()
endfunction()

set(SDL_LIBRETRO_CORE_INFO_DIR "${PROJECT_SOURCE_DIR}/vendor/libretro-core-info")
function(sdl_libretro_copy_core_info)
    file(MAKE_DIRECTORY "${SDL_LIBRETRO_CORES_DIR}")
    foreach(CORE IN LISTS ARGN)
        set(INFO_SRC "${SDL_LIBRETRO_CORE_INFO_DIR}/${CORE}_libretro.info")
        set(INFO_DST "${SDL_LIBRETRO_CORES_DIR}/${CORE}_libretro.info")
        if(EXISTS "${INFO_SRC}")
            file(COPY_FILE "${INFO_SRC}" "${INFO_DST}" ONLY_IF_DIFFERENT)
        else()
            message(FATAL_ERROR "${CORE}_libretro.info not found in ${SDL_LIBRETRO_CORE_INFO_DIR}. "
                "Run: git submodule update --init -- vendor/libretro-core-info")
        endif()
    endforeach()
endfunction()

# Say what is about to be fetched, since it happens by default for a
# top-level build and the example app runs the result.
if(EMSCRIPTEN)
    set(SDL_LIBRETRO_CORES_SOURCE "https://github.com/konsumer/libretro-wasm-cores (nightly release)")
else()
    set(SDL_LIBRETRO_CORES_SOURCE "https://buildbot.libretro.com/nightly")
endif()
list(JOIN SDL_LIBRETRO_CORES ", " SDL_LIBRETRO_CORES_LIST)
message(STATUS "SDL_LIBRETRO_DOWNLOAD_CORES is ON: downloading prebuilt libretro cores "
    "(${SDL_LIBRETRO_CORES_LIST}) from ${SDL_LIBRETRO_CORES_SOURCE} into ${SDL_LIBRETRO_CORES_DIR}. "
    "Configure with -DSDL_LIBRETRO_DOWNLOAD_CORES=OFF to skip this.")

if(EMSCRIPTEN)
    sdl_libretro_download_wasm_cores("https://github.com/konsumer/libretro-wasm-cores/releases/download/nightly")
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    if(CMAKE_SYSTEM_PROCESSOR STREQUAL "aarch64")
        sdl_libretro_download_nightly_cores("https://buildbot.libretro.com/nightly/linux/aarch64/latest" ".so")
    elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64")
        sdl_libretro_download_nightly_cores("https://buildbot.libretro.com/nightly/linux/x86_64/latest" ".so")
    else()
        message(WARNING "Core download: unsupported Linux architecture: ${CMAKE_SYSTEM_PROCESSOR}")
    endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Windows")
    if(CMAKE_SYSTEM_PROCESSOR STREQUAL "AMD64" OR CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64")
        sdl_libretro_download_nightly_cores("https://buildbot.libretro.com/nightly/windows/x86_64/latest" ".dll")
    elseif(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86|i[3-6]86)$")
        sdl_libretro_download_nightly_cores("https://buildbot.libretro.com/nightly/windows/x86/latest" ".dll")
    else()
        message(WARNING "Core download: unsupported Windows architecture: ${CMAKE_SYSTEM_PROCESSOR}")
    endif()
elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
    if(CMAKE_SYSTEM_PROCESSOR STREQUAL "arm64")
        sdl_libretro_download_nightly_cores("https://buildbot.libretro.com/nightly/apple/osx/arm64/latest" ".dylib")
    elseif(CMAKE_SYSTEM_PROCESSOR STREQUAL "x86_64")
        sdl_libretro_download_nightly_cores("https://buildbot.libretro.com/nightly/apple/osx/x86_64/latest" ".dylib")
    else()
        message(WARNING "Core download: unsupported macOS architecture: ${CMAKE_SYSTEM_PROCESSOR}")
    endif()
else()
    message(WARNING "Core download: unsupported platform: ${CMAKE_SYSTEM_NAME}")
endif()

sdl_libretro_copy_core_info(${SDL_LIBRETRO_CORES})
