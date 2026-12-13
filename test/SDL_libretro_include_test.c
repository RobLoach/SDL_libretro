/*
 * Compile check: SDL_LIBRETRO_IMPLEMENTATION must still compile the
 * implementation when SDL_libretro.h was already included earlier in the
 * translation unit, e.g. through another header. If it didn't, this would
 * fail to link with undefined SDL_Libretro_* symbols.
 */

#include "SDL_libretro.h"

#define SDL_LIBRETRO_IMPLEMENTATION
#include "SDL_libretro.h"

/* A third include must not compile the implementation a second time. */
#include "SDL_libretro.h"

int main(void) {
    SDL_Libretro* lr = SDL_Libretro_Create();
    if (lr == NULL) {
        SDL_Log("SDL_Libretro_Create() failed: %s", SDL_GetError());
        return 1;
    }
    SDL_Libretro_Destroy(lr);
    SDL_Quit();
    return 0;
}
