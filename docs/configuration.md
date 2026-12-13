# Configuration

Use macros before `SDL_LIBRETRO_IMPLEMENTATION` to change how SDL_Libretro behaves. Each name below is prefixed with `SDL_LIBRETRO_`, e.g. `SDL_LIBRETRO_MAX_USERS`.

| Name | Description |
| --- | --- |
| `MAX_USERS` | The number of controller ports (default `4`) |
| `GET_TICKS_NS()` | The nanosecond clock that paces `SDL_Libretro_Update()` and the frame-time callback, e.g. to substitute a fake clock in tests (default `SDL_GetTicksNS()`) |
| `AUDIO_DEFAULT_LATENCY_MS` | The default audio latency threshold (default `100`) |
| `AUDIO_DEFAULT_SAMPLE_RATE` | The rate used when a core reports no sample rate (default `48000`) |
| `AUDIO_DRC_MAX_DELTA` | How hard dynamic rate control may bend the audio pitch (default `0.005`) |
| `MIC_DEFAULT_RATE` | The default microphone sample rate (default `44100`) |
| `REWIND_DEFAULT_MAX_BYTES` | The default rewind memory limit (default 256 MiB) |
| `ENABLE_REWIND_DELTA` | Enable the XOR delta between rewind frames to reduce memory at the expense of performance |
| `ENABLE_PHYSFS` | Enable .zip and .7z loading with PhysFS. Defined for you when linking the `SDL_libretro::SDL_libretro_physfs` CMake target |
| `PHYSFS_MOUNT_POINT` | The PhysFS mount point archives are mounted at (default `"game"`) |
| `ENABLE_MENU` | Enable the nuklear_console menu. Defined for you when linking the `SDL_libretro::SDL_libretro_menu` CMake target |
| `MENU_TOGGLE_KEY` | The default key of the Menu hotkey, which toggles the menu (default `SDLK_F1`) |
| `MENU_FONT_HEIGHT` | Base menu font height in pixels (default `13`) |
| `MENU_WINDOW_TITLE` | The title of the menu's Nuklear window (default `"SDL_libretro"`) |
| `ENABLE_MENU_THEMES` | Enable the menu's color themes from [nuklear_tinted](https://github.com/RobLoach/nuklear_tinted). Without it, the menu only has Nuklear's Dark style |
| `MENU_DEFAULT_STYLE` | The initial menu theme (default `SDL_LIBRETRO_MENU_STYLE_CATPPUCCIN_MOCHA` with themes, otherwise `SDL_LIBRETRO_MENU_STYLE_DARK`) |
| `DISABLE_PHYSFS`, `DISABLE_MENU` | Turn PhysFS or the menu back off, even when enabled |
| `DISABLE_VFS` | Don't provide the SDL-backed libretro VFS, e.g. when implementing your own (PhysFS requires it) |
| `NO_INI_IMPLEMENTATION`, `PHYSFS_NO_SDL_PHYSFS_IMPLEMENTATION`, `MENU_NO_NK_IMPLEMENTATION` | Skip compiling the bundled SDL_ini, SDL_PhysFS or Nuklear implementations when they're already compiled elsewhere. See [Compiling SDL_ini or Nuklear Yourself](#compiling-sdl_ini-or-nuklear-yourself) |
| `MENU_NUKLEAR_H`, `MENU_NUKLEAR_SDL3_RENDERER_H`, `MENU_NUKLEAR_GAMEPAD_H`, `MENU_NUKLEAR_CONSOLE_H`, `MENU_NUKLEAR_TINTED_H` | Include paths for the menu's Nuklear headers |

Define `NK_CONSOLE_FILE_NO_SDL_NATIVE_DIALOG` to Load Game with the menu's own file browser instead of the OS file dialog. Gamepads, and systems where the OS dialog can't open, use the file browser either way.

## Config File

`SDL_Libretro_InitConfig()` (or `SDL_Libretro_InitConfigFile()`) loads the saved settings and keeps them saved. The core and the menu each read their saved settings from the config once, when they are set up, so the order of the calls matters:

```c
SDL_Libretro* lr = SDL_Libretro_Create();
SDL_Libretro_SetRewindEnabled(lr, true, 0, 0);        // 1. Your defaults, which the saved settings override
SDL_Libretro_InitConfig(lr, NULL, NULL);              // 2. The config, before the core and the menu
SDL_Libretro_SetRenderer(lr, renderer);               // 3. The renderer, before the menu
SDL_LibretroMenu* menu = SDL_Libretro_CreateMenu(lr); // 4. The menu, when enabled
SDL_Libretro_LoadCore(lr, "core.so");                 // 5. The core and the game
SDL_Libretro_LoadGame(lr, "game.rom");
```

- A setting changed after `SDL_Libretro_InitConfig()` replaces the saved one, so set defaults before it.
- Load the config before the core, so the saved core options apply as the core loads rather than its defaults.
- A menu created before `SDL_Libretro_InitConfig()` doesn't get its saved theme, UI scale and hotkeys, and saves its defaults over them when a menu setting changes.
- `SDL_Libretro_CreateMenu()` fails until `SDL_Libretro_SetRenderer()` has been called.

The core and game can also be loaded before the menu is created, as long as the config comes first.

## Archive Loading

To load games out of archives, enable the `SDL_LIBRETRO_PHYSFS` CMake option and link the `SDL_libretro::SDL_libretro_physfs` target. It links PhysFS and defines `SDL_LIBRETRO_ENABLE_PHYSFS`, so there is nothing to define in the source.

```cmake
target_link_libraries(myapp PRIVATE SDL_libretro::SDL_libretro_physfs)
```

```c
#define SDL_LIBRETRO_IMPLEMENTATION
#include "SDL_libretro.h"

// Enables loading games directly from .zip and .7z files.
SDL_Libretro_LoadGame(lr, "game.zip");
```

Any archive type the bundled PhysFS can mount is loaded this way, which is .zip and .7z with the `SDL_LIBRETRO_PHYSFS` CMake option.

PhysFS is global, and runs from `SDL_Libretro_Create()` to `SDL_Libretro_Destroy()`, which call `SDL_Libretro_PhysFS_Init()` and `SDL_Libretro_PhysFS_Quit()`. An application that uses PhysFS itself shares it, and should be done with it before destroying the context.

The target is only available when SDL_libretro is part of your build through FetchContent or `add_subdirectory()`, not from an installed package; see [Building](building.md#using-sdl_libretro-from-your-cmake-project). When not linking the target, define `SDL_LIBRETRO_ENABLE_PHYSFS` before including the implementation, and provide PhysFS and SDL_PhysFS yourself.

## Compiling SDL_ini or Nuklear Yourself

When your app already compiles SDL_ini, define `SDL_LIBRETRO_NO_INI_IMPLEMENTATION` before the SDL_libretro implementation. Exactly one `.c` file must then provide it:

```c
#include <SDL3/SDL.h>
#define SDL_INI_IMPLEMENTATION
#include "SDL_ini.h"
```

`SDL_LIBRETRO_MENU_NO_NK_IMPLEMENTATION` leaves out everything the menu is built on, not only Nuklear. Exactly one `.c` file must provide all of it, in this order. It has to be a different file from the one with `SDL_LIBRETRO_IMPLEMENTATION`, as `nuklear.h` can't be included again after its implementation:

```c
#include <SDL3/SDL.h>

// These must match in every file that includes Nuklear.
#define NK_INCLUDE_FIXED_TYPES
#define NK_INCLUDE_STANDARD_VARARGS
#define NK_INCLUDE_DEFAULT_ALLOCATOR
#define NK_INCLUDE_STANDARD_IO
#define NK_INCLUDE_FONT_BAKING
#define NK_INCLUDE_DEFAULT_FONT
#define NK_INCLUDE_COMMAND_USERDATA
#define NK_INCLUDE_VERTEX_BUFFER_OUTPUT
#define NK_BUTTON_TRIGGER_ON_RELEASE

#define NK_IMPLEMENTATION
#include "nuklear.h"
#define NK_SDL3_RENDERER_IMPLEMENTATION
#include "demo/sdl3_renderer/nuklear_sdl3_renderer.h"
#define NK_GAMEPAD_IMPLEMENTATION
#include "nuklear_gamepad.h"

// Only with SDL_LIBRETRO_ENABLE_MENU_THEMES. Keep it before nuklear_console.h.
#define NK_TINTED_IMPLEMENTATION
#include "nuklear_tinted.h"
#define TINTED_IMPLEMENTATION
#define TINTED_base16_catppuccin_mocha
#define TINTED_base16_catppuccin_latte
#define TINTED_base16_catppuccin_frappe
#define TINTED_base16_catppuccin_macchiato
#define TINTED_base16_dracula
#include "tinted.h"
#define NK_CONSOLE_THEME_DEFAULT_LABEL "Dark"

#define NK_CONSOLE_IMPLEMENTATION
#include "nuklear_console.h"
#include "nuklear_console_sdl.h"
```

Use the same versions of these headers as SDL_libretro's `vendor` directory. If you change other macros that affect their structs, such as `NK_GAMEPAD_MAX`, change them for every file. `NK_CONSOLE_FILE_NO_SDL_NATIVE_DIALOG` belongs in this file.

## Menu

To enable the in-app menu, enable the `SDL_LIBRETRO_MENU` CMake option and link the `SDL_libretro::SDL_libretro_menu` target. It adds the Nuklear include paths and defines `SDL_LIBRETRO_ENABLE_MENU`, so there is nothing to define in the source. Like Archive Loading, the target is only available through FetchContent or `add_subdirectory()`; when not linking it, define `SDL_LIBRETRO_ENABLE_MENU` and provide the Nuklear headers yourself.

```cmake
target_link_libraries(myapp PRIVATE SDL_libretro::SDL_libretro_menu)
```

```c
#define SDL_LIBRETRO_IMPLEMENTATION
#include "SDL_libretro.h"

SDL_Libretro_SetRenderer(lr, renderer);
SDL_LibretroMenu* menu = SDL_Libretro_CreateMenu(lr);

// For each event...
if (!SDL_Libretro_HandleMenuEvent(menu, &event)) {
    SDL_Libretro_HandleEvent(lr, &event);
}

// Each frame...
if (!SDL_Libretro_IsMenuOpen(menu)) {
    SDL_Libretro_Update(lr);
}
SDL_Libretro_Render(lr, renderer, NULL);
SDL_Libretro_UpdateMenu(menu);
SDL_Libretro_RenderMenu(menu);
SDL_RenderPresent(renderer);
```

`SDL_Libretro_HandleMenuEvent()` also runs the hotkeys, which can be rebound in Settings > Hot Keys, or with `SDL_Libretro_SetMenuHotkey()` and `SDL_Libretro_SetMenuHotkeyButton()`. Rebinding a key or button unbinds any other hotkey on it, and the bindings are saved to the config (`hotkey_savestate`, `hotkey_savestate_gamepad`, and so on).

| Hotkey | Default |
| --- | --- |
| Menu | `F1`, gamepad Guide |
| Fast Forward (hold) | `Space` |
| Slow Motion (hold) | `Tab` |
| Rewind (hold) | `Backspace` |
| Save State / Load State | `F2` / `F4` |
| Screenshot | `F12` |
| Volume Up / Down | `=` / `-` |
| Fullscreen | `F11` |
| Mute, Reset, Quit | Unbound |

Disable Hotkeys (or `SDL_Libretro_SetMenuHotkeysEnabled(menu, false)`) passes every key through to the core, for cores that use them; only the Menu hotkey stays live.
