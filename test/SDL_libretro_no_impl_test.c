/*
 * The SDL_ini and Nuklear implementations that SDL_libretro_no_impl_test
 * leaves out of SDL_libretro.h with SDL_LIBRETRO_NO_INI_IMPLEMENTATION and
 * SDL_LIBRETRO_MENU_NO_NK_IMPLEMENTATION. Keep this in step with "Compiling
 * SDL_ini or Nuklear Yourself" in docs/configuration.md.
 */

#include <SDL3/SDL.h>

#define SDL_INI_IMPLEMENTATION
#include "SDL_ini.h"

#ifdef SDL_LIBRETRO_ENABLE_MENU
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
#endif
