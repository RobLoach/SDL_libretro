# Building

```sh
git clone --recurse-submodules https://github.com/RobLoach/SDL_libretro.git
cd SDL_libretro
mkdir build && cd build
cmake ..
cmake --build .
```

To build a release instead, download its `SDL_libretro-<version>.tar.gz`, which includes the git submodules. GitHub's generated "Source code" archives leave them out.

Building requires CMake 3.21 or newer, and SDL 3.4.14 or newer.

An SDL3 already installed on the system is used when it's found and is at least 3.4.14 (point `CMAKE_PREFIX_PATH` at it if it's somewhere CMake doesn't look). Otherwise, SDL3 is fetched and built via CMake FetchContent.

## Downloaded cores

With `SDL_LIBRETRO_DOWNLOAD_CORES` enabled (the default when SDL_libretro is the top-level project), the configure step downloads a few prebuilt libretro cores into the build directory for testing:

- [snes9x](https://github.com/libretro/snes9x) (Super Nintendo)
- [fceumm](https://github.com/libretro/libretro-fceumm) (Nintendo Entertainment System)
- [genesis_plus_gx](https://github.com/libretro/Genesis-Plus-GX) (Sega Genesis / Master System / Game Gear)

These are third-party nightly binaries from the [libretro buildbot](https://buildbot.libretro.com/nightly/), or from [libretro-wasm-cores](https://github.com/konsumer/libretro-wasm-cores) for Emscripten, and the example app loads and runs them. Configure with `-DSDL_LIBRETRO_DOWNLOAD_CORES=OFF` to skip the download; the Emscripten build of the example app requires it, since it preloads the cores into the web demo.

See [the example app](example.md) for where it looks for those cores.

## Using SDL_libretro from your CMake project

The `SDL_libretro::SDL_libretro` target is the same whichever way SDL_libretro is brought in. It adds the include paths and links SDL3.

With FetchContent (or `add_subdirectory()` on a checkout or git submodule):

```cmake
include(FetchContent)
FetchContent_Declare(SDL_libretro
    GIT_REPOSITORY https://github.com/RobLoach/SDL_libretro.git
    GIT_TAG master # Pin a release tag or commit
    GIT_SUBMODULES_RECURSE TRUE)
set(SDL_LIBRETRO_PHYSFS ON) # Optional: Archive loading
set(SDL_LIBRETRO_MENU ON)   # Optional: The menu
FetchContent_MakeAvailable(SDL_libretro)

target_link_libraries(myapp PRIVATE
    SDL_libretro::SDL_libretro
    SDL_libretro::SDL_libretro_physfs # With SDL_LIBRETRO_PHYSFS
    SDL_libretro::SDL_libretro_menu)  # With SDL_LIBRETRO_MENU
```

The examples, tests, core downloads, PhysFS and the menu are all off by default when SDL_libretro isn't the top-level project.

With an installed SDL_libretro (`cmake --install build --prefix <prefix>`), which needs an installed SDL 3.4.14 or newer alongside it:

```cmake
find_package(SDL_libretro REQUIRED)
target_link_libraries(myapp PRIVATE SDL_libretro::SDL_libretro)
```

The installed package only provides the base library. [Archive loading](configuration.md#archive-loading) and the [menu](configuration.md#menu) depend on PhysFS, SDL_PhysFS, Nuklear and the other vendored headers, which aren't installed, so the `SDL_libretro::SDL_libretro_physfs` and `SDL_libretro::SDL_libretro_menu` targets are only available with FetchContent or `add_subdirectory()`. `SDL_libretro_physfs.h` and `SDL_libretro_menu.h` are still installed; to use them with an installed package, provide those dependencies' include paths and libraries yourself.

## Emscripten

With the [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html) activated, configure through `emcmake`:

```sh
emcmake cmake -B build-web
cmake --build build-web
```

The unit tests are not built under Emscripten.

To embed the web build in a page, see [Web Embed](web-embed.md).
