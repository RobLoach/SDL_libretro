/*
 * SDL_libretro_basic: A simple example of using SDL_libretro.
 *
 * Usage: SDL_libretro_basic <core.so> <game.rom>
 */

#include <SDL3/SDL.h>
#include <SDL3/SDL_main.h>

#define SDL_LIBRETRO_IMPLEMENTATION
#include "SDL_libretro.h"

int main(int argc, char* argv[]) {
    const char* corePath = argc > 1 ? argv[1] : NULL;
    const char* gamePath = argc > 2 ? argv[2] : NULL;
    if (!corePath || !gamePath) {
        SDL_Log("Usage: SDL_libretro_basic <core> <game>");
        return 1;
    }

    SDL_Window* window = NULL;
    SDL_Renderer* renderer = NULL;
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_GAMEPAD | SDL_INIT_EVENTS) ||
        !SDL_CreateWindowAndRenderer("SDL_libretro_basic", 800, 600, SDL_WINDOW_RESIZABLE, &window, &renderer)) {
        SDL_Log("Failed to initialize SDL: %s", SDL_GetError());
        SDL_Quit();
        return 1;
    }

    // Create the libretro environment.
    SDL_Libretro* lr = SDL_Libretro_Create();

    // Load the core and the game.
    bool running = SDL_Libretro_LoadCore(lr, corePath) && SDL_Libretro_LoadGame(lr, gamePath);
    int result = running ? 0 : 1;
    if (!running) {
        SDL_Log("Failed to load: %s", SDL_GetError());
    }

    // Run until the window closes or the core asks to shut down.
    while (running && !SDL_Libretro_ShouldQuit(lr)) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            if (event.type == SDL_EVENT_QUIT) {
                running = false;
            }

            // Pass all events to SDL_Libretro.
            SDL_Libretro_HandleEvent(lr, &event);
        }

        // Update the context
        SDL_Libretro_Update(lr);

        SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
        SDL_RenderClear(renderer);

        // Draw the libretro context
        SDL_Libretro_Render(lr, renderer, NULL);

        SDL_RenderPresent(renderer);
    }

    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();

    return result;
}
