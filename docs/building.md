# Building

```sh
git clone --recurse-submodules https://github.com/RobLoach/SDL_libretro.git
cd SDL_libretro
mkdir build && cd build
cmake ..
cmake --build .
```

To build a release instead, download its `SDL_libretro-<version>.tar.gz`, which includes the git submodules. GitHub's generated "Source code" archives leave them out.

An SDL3 already installed on the system is used when found (point `CMAKE_PREFIX_PATH` at it if it's somewhere CMake doesn't look). Otherwise, SDL3 is fetched and built via CMake FetchContent.

## Downloaded cores

`SDL_LIBRETRO_DOWNLOAD_CORES` is **ON by default** when SDL_libretro is the top-level project (and OFF when it's added with `add_subdirectory()` or FetchContent). With it on, the configure step downloads a few prebuilt libretro cores into the build directory for testing, and the example app loads and runs them:

- [snes9x](https://github.com/libretro/snes9x) (Super Nintendo)
- [fceumm](https://github.com/libretro/libretro-fceumm) (Nintendo Entertainment System)
- [genesis_plus_gx](https://github.com/libretro/Genesis-Plus-GX) (Sega Genesis / Master System / Game Gear)

These are third-party binaries: nightly builds from the [libretro buildbot](https://buildbot.libretro.com/nightly/), or from the nightly release of [libretro-wasm-cores](https://github.com/konsumer/libretro-wasm-cores) for Emscripten. They are fetched over verified HTTPS, but a nightly build changes daily, so it can't be pinned to a checksum. To build without downloading anything:

```sh
cmake .. -DSDL_LIBRETRO_DOWNLOAD_CORES=OFF
```

The Emscripten build of the example app requires the option, since it preloads the cores into the web demo, and fails to configure when none of them could be downloaded.

See [the example app](example.md) for where it looks for those cores.

## Emscripten

With the [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html) activated, configure through `emcmake`:

```sh
emcmake cmake -B build-web
cmake --build build-web
```

The unit tests are off by default under Emscripten.

To embed the web build in a page, see [Web Embed](web-embed.md).
