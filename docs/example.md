# Example App

[SDL_libretro](../example/SDL_libretro.c) is the full-featured example app, with the menu ([try it online](https://robloach.github.io/SDL_libretro/demo/)).

## Usage

```sh
SDL_libretro                     # Open the menu to pick a core and a game
SDL_libretro game.rom            # Load a game with a core from the cores directory
SDL_libretro core.so game.rom    # Load a game with the given core
SDL_libretro core.so --subsystem <ident> "path1" ["path2" ...]
```

With only a game, the app loads it with the first core in the `cores` directory that supports its extension. Loading from the menu asks which core to use when more than one can. The `--subsystem` form loads a game made of several files, like a Super Game Boy game and its cartridge, using the core's subsystem identifier.

## Paths

The example app looks for cores in the `cores` directory next to its executable, so it finds them however it's launched. The cores the build downloads go in `build/cores`; with a multi-config generator (Visual Studio, Xcode), building the app copies them to `build/<Config>/cores`. Saves, system files (BIOS) and `SDL_libretro.cfg` go in the app's pref path (`SDL_GetPrefPath()`, e.g. `~/.local/share/SDL_libretro/SDL_libretro/` on Linux); `SDL_libretro.cfg` can point any of these directories elsewhere.
