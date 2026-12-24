#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>

/* A fake clock for deterministic pacing tests; 0 uses the real clock. */
static Uint64 test_fakeTicksNS = 0;
#define SDL_LIBRETRO_GET_TICKS_NS() (test_fakeTicksNS ? test_fakeTicksNS : SDL_GetTicksNS())

#define SDL_LIBRETRO_IMPLEMENTATION
#define SDL_LIBRETRO_ENABLE_PHYSFS
#define SDL_LIBRETRO_ENABLE_MENU_THEMES
#include "SDL_libretro.h"

#include <SDL3/SDL_main.h>
#include <SDL3/SDL_test.h>

/* Allocation failure injection: the Nth allocation on the arming thread fails. The
 * wrappers forward to SDL's original allocator, so memory freed across the switch is fine. */
static int test_allocFailCountdown = 0;
static SDL_ThreadID test_allocFailThread = 0;
static SDL_malloc_func test_realMalloc;
static SDL_calloc_func test_realCalloc;
static SDL_realloc_func test_realRealloc;
static SDL_free_func test_realFree;
static bool test_AllocShouldFail(void) {
    if (test_allocFailCountdown <= 0 || SDL_GetCurrentThreadID() != test_allocFailThread) return false;
    return --test_allocFailCountdown == 0;
}
static void* SDLCALL test_FailingMalloc(size_t size) { return test_AllocShouldFail() ? NULL : test_realMalloc(size); }
static void* SDLCALL test_FailingCalloc(size_t nmemb, size_t size) { return test_AllocShouldFail() ? NULL : test_realCalloc(nmemb, size); }
static void* SDLCALL test_FailingRealloc(void* mem, size_t size) { return test_AllocShouldFail() ? NULL : test_realRealloc(mem, size); }
static void test_FailNthAllocation(int nth) {
    SDL_GetOriginalMemoryFunctions(&test_realMalloc, &test_realCalloc, &test_realRealloc, &test_realFree);
    test_allocFailThread = SDL_GetCurrentThreadID();
    test_allocFailCountdown = nth;
    SDL_SetMemoryFunctions(test_FailingMalloc, test_FailingCalloc, test_FailingRealloc, test_realFree);
}
static void test_RestoreAllocations(void) {
    test_allocFailCountdown = 0;
    SDL_SetMemoryFunctions(test_realMalloc, test_realCalloc, test_realRealloc, test_realFree);
}

/* A retro_serialize stand-in that always fails, for testing failed saves. */
static bool test_FailSerialize(void* data, size_t size) {
    (void)data;
    (void)size;
    return false;
}

static int SDLCALL test_CreateDestroy(void *arg) {
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDLTest_AssertCheck(lr != NULL, "SDL_Libretro_Create returned non-NULL");

    // Defaults
    SDLTest_AssertCheck(lr->volume == 1.0f, "Default volume is 1.0");
    SDLTest_AssertCheck(lr->core.speed == 1.0f, "Default speed is 1.0");
    SDLTest_AssertCheck(SDL_Libretro_GetSaveDirectory(lr) == NULL, "No save directory on a fresh context");
    SDLTest_AssertCheck(SDL_Libretro_GetSystemDirectory(lr) == NULL, "No system directory on a fresh context");
    SDLTest_AssertCheck(SDL_Libretro_GetCoreAssetsDirectory(lr) == NULL, "No core assets directory on a fresh context");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetUsername(lr), "SDL_libretro") == 0, "Default username is SDL_libretro");
    SDLTest_AssertCheck(SDL_Libretro_GetVersion() == SDL_LIBRETRO_VERSION, "GetVersion matches SDL_LIBRETRO_VERSION");
    SDLTest_AssertCheck(SDL_VERSIONNUM_MAJOR(SDL_Libretro_GetVersion()) == SDL_LIBRETRO_MAJOR_VERSION
        && SDL_VERSIONNUM_MINOR(SDL_Libretro_GetVersion()) == SDL_LIBRETRO_MINOR_VERSION
        && SDL_VERSIONNUM_MICRO(SDL_Libretro_GetVersion()) == SDL_LIBRETRO_MICRO_VERSION, "GetVersion unpacks to the version macros");

    // Fit mode round trip; out-of-range modes are rejected and leave it as is.
    SDLTest_AssertCheck(SDL_Libretro_GetFitMode(lr) == SDL_LIBRETRO_FIT_ASPECT, "Fit mode defaults to Aspect");
    SDLTest_AssertCheck(SDL_Libretro_SetFitMode(lr, SDL_LIBRETRO_FIT_STRETCH) == true, "SetFitMode(Stretch) true");
    SDLTest_AssertCheck(SDL_Libretro_GetFitMode(lr) == SDL_LIBRETRO_FIT_STRETCH, "GetFitMode reports Stretch");
    SDLTest_AssertCheck(SDL_Libretro_SetFitMode(lr, SDL_LIBRETRO_FIT_INTEGER) == true, "SetFitMode(Integer) true");
    SDLTest_AssertCheck(SDL_Libretro_GetFitMode(lr) == SDL_LIBRETRO_FIT_INTEGER, "GetFitMode reports Integer");
    SDLTest_AssertCheck(SDL_Libretro_SetFitMode(lr, SDL_LIBRETRO_FIT_COUNT) == false, "SetFitMode rejects Count");
    SDLTest_AssertCheck(SDL_Libretro_SetFitMode(lr, (SDL_LibretroFitMode)-1) == false, "SetFitMode rejects -1");
    SDLTest_AssertCheck(SDL_Libretro_GetFitMode(lr) == SDL_LIBRETRO_FIT_INTEGER, "Rejected fit modes keep Integer");
    SDLTest_AssertCheck(SDL_Libretro_SetFitMode(NULL, SDL_LIBRETRO_FIT_STRETCH) == false, "SetFitMode(NULL) false");

    // Log level round trip; Critical maps to Error, and anything below Info to Debug.
    SDLTest_AssertCheck(SDL_Libretro_GetLogLevel(lr) == SDL_LOG_PRIORITY_DEBUG, "Log level defaults to Debug");
    SDL_Libretro_SetLogLevel(lr, SDL_LOG_PRIORITY_INFO);
    SDLTest_AssertCheck(SDL_Libretro_GetLogLevel(lr) == SDL_LOG_PRIORITY_INFO, "Log level Info round trips");
    SDL_Libretro_SetLogLevel(lr, SDL_LOG_PRIORITY_WARN);
    SDLTest_AssertCheck(SDL_Libretro_GetLogLevel(lr) == SDL_LOG_PRIORITY_WARN, "Log level Warn round trips");
    SDL_Libretro_SetLogLevel(lr, SDL_LOG_PRIORITY_ERROR);
    SDLTest_AssertCheck(SDL_Libretro_GetLogLevel(lr) == SDL_LOG_PRIORITY_ERROR, "Log level Error round trips");
    SDL_Libretro_SetLogLevel(lr, SDL_LOG_PRIORITY_CRITICAL);
    SDLTest_AssertCheck(SDL_Libretro_GetLogLevel(lr) == SDL_LOG_PRIORITY_ERROR, "Log level Critical reports Error");
    SDL_Libretro_SetLogLevel(lr, SDL_LOG_PRIORITY_VERBOSE);
    SDLTest_AssertCheck(SDL_Libretro_GetLogLevel(lr) == SDL_LOG_PRIORITY_DEBUG, "Log level Verbose reports Debug");
    SDL_Libretro_SetLogLevel(lr, SDL_LOG_PRIORITY_INVALID);
    SDLTest_AssertCheck(SDL_Libretro_GetLogLevel(lr) == SDL_LOG_PRIORITY_DEBUG, "Log level Invalid reports Debug");
    SDL_Libretro_SetLogLevel(NULL, SDL_LOG_PRIORITY_ERROR);

    // Default Keyboard Mappings
    SDLTest_AssertCheck(lr->keyboardPlayer1[RETRO_DEVICE_ID_JOYPAD_B] == SDL_SCANCODE_Z, "B mapped to Z");
    SDLTest_AssertCheck(lr->keyboardPlayer1[RETRO_DEVICE_ID_JOYPAD_A] == SDL_SCANCODE_X, "A mapped to X");
    SDLTest_AssertCheck(lr->keyboardPlayer1[RETRO_DEVICE_ID_JOYPAD_START] == SDL_SCANCODE_RETURN, "Start mapped to Return");
    SDLTest_AssertCheck(lr->keyboardPlayer1[RETRO_DEVICE_ID_JOYPAD_UP] == SDL_SCANCODE_UP, "Up mapped to Up");

    // Default Gamepad Mappings, seeded on every port.
    SDLTest_AssertCheck(lr->gamepadButtons[0][RETRO_DEVICE_ID_JOYPAD_B] == SDL_GAMEPAD_BUTTON_SOUTH, "B mapped to South");
    SDLTest_AssertCheck(lr->gamepadButtons[0][RETRO_DEVICE_ID_JOYPAD_L3] == SDL_GAMEPAD_BUTTON_LEFT_STICK, "L3 mapped to Left Stick");
    SDLTest_AssertCheck(lr->gamepadButtons[SDL_LIBRETRO_MAX_USERS - 1][RETRO_DEVICE_ID_JOYPAD_B] == SDL_GAMEPAD_BUTTON_SOUTH,
        "B mapped to South on the last port");

    // SetGamepadMapping bounds and per-port application.
    SDL_Libretro_SetGamepadMapping(NULL, 0, RETRO_DEVICE_ID_JOYPAD_B, SDL_GAMEPAD_BUTTON_NORTH);
    SDL_Libretro_SetGamepadMapping(lr, SDL_LIBRETRO_MAX_USERS, RETRO_DEVICE_ID_JOYPAD_B, SDL_GAMEPAD_BUTTON_NORTH);
    SDL_Libretro_SetGamepadMapping(lr, 0, -1, SDL_GAMEPAD_BUTTON_NORTH);
    SDL_Libretro_SetGamepadMapping(lr, 0, SDL_LIBRETRO_MAX_JOYPAD_BUTTONS, SDL_GAMEPAD_BUTTON_NORTH);
    SDL_Libretro_SetGamepadMapping(lr, 1, RETRO_DEVICE_ID_JOYPAD_B, SDL_GAMEPAD_BUTTON_NORTH);
    SDLTest_AssertCheck(lr->gamepadButtons[1][RETRO_DEVICE_ID_JOYPAD_B] == SDL_GAMEPAD_BUTTON_NORTH, "SetGamepadMapping applies to its port");
    SDLTest_AssertCheck(lr->gamepadButtons[0][RETRO_DEVICE_ID_JOYPAD_B] == SDL_GAMEPAD_BUTTON_SOUTH, "Other ports keep their binding");

    // Analog to Digital defaults, bounds, and per-port application.
    SDLTest_AssertCheck(SDL_Libretro_GetAnalogToDigital(lr, 0) == SDL_LIBRETRO_ANALOG_TO_DIGITAL_NONE, "Analog to Digital defaults to None");
    SDLTest_AssertCheck(SDL_Libretro_GetAnalogToDigital(NULL, 0) == SDL_LIBRETRO_ANALOG_TO_DIGITAL_NONE, "GetAnalogToDigital(NULL) reports None");
    SDLTest_AssertCheck(SDL_Libretro_GetAnalogToDigital(lr, SDL_LIBRETRO_MAX_USERS) == SDL_LIBRETRO_ANALOG_TO_DIGITAL_NONE,
        "GetAnalogToDigital rejects out-of-range ports");
    SDL_Libretro_SetAnalogToDigital(NULL, 0, SDL_LIBRETRO_ANALOG_TO_DIGITAL_LEFT);
    SDL_Libretro_SetAnalogToDigital(lr, SDL_LIBRETRO_MAX_USERS, SDL_LIBRETRO_ANALOG_TO_DIGITAL_LEFT);
    SDL_Libretro_SetAnalogToDigital(lr, 1, (SDL_LibretroAnalogToDigital)SDL_LIBRETRO_ANALOG_TO_DIGITAL_COUNT);
    SDL_Libretro_SetAnalogToDigital(lr, 1, SDL_LIBRETRO_ANALOG_TO_DIGITAL_RIGHT);
    SDLTest_AssertCheck(SDL_Libretro_GetAnalogToDigital(lr, 1) == SDL_LIBRETRO_ANALOG_TO_DIGITAL_RIGHT, "SetAnalogToDigital applies to its port");
    SDLTest_AssertCheck(SDL_Libretro_GetAnalogToDigital(lr, 0) == SDL_LIBRETRO_ANALOG_TO_DIGITAL_NONE, "Other ports keep None");

    // With no gamepad the axes read neutral, so nothing presses; None
    // short-circuits, and non-direction ids never press.
    SDLTest_AssertCheck(SDL_Libretro_AnalogToDigitalPressed(lr, 0, RETRO_DEVICE_ID_JOYPAD_UP) == false,
        "Analog to Digital None never presses");
    SDLTest_AssertCheck(SDL_Libretro_AnalogToDigitalPressed(lr, 1, RETRO_DEVICE_ID_JOYPAD_UP) == false,
        "A centered stick doesn't press");
    SDLTest_AssertCheck(SDL_Libretro_AnalogToDigitalPressed(lr, 1, RETRO_DEVICE_ID_JOYPAD_B) == false,
        "Non-direction buttons never press");

    SDL_Libretro_Destroy(lr);
    SDL_Libretro_Destroy(NULL);

    return TEST_COMPLETED;
}

static int SDLCALL test_StateQueries(void *arg) {
    SDL_Libretro* lr = SDL_Libretro_Create();
    int w = -1, h = -1;

    SDLTest_AssertCheck(SDL_Libretro_IsCoreReady(lr) == false, "IsCoreReady false on fresh context");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == false, "IsGameReady false on fresh context");
    SDLTest_AssertCheck(SDL_Libretro_ShouldQuit(lr) == false, "ShouldClose false on fresh context");
    SDLTest_AssertCheck(SDL_Libretro_GetTexture(lr) == NULL, "GetTexture NULL on fresh context");
    SDL_Libretro_GetSize(lr, &w, &h);
    SDLTest_AssertCheck(w == 0 && h == 0, "GetSize returns 0x0, got %dx%d", w, h);
    SDLTest_AssertCheck(SDL_Libretro_GetAspectRatio(lr) == 0.0f, "GetAspectRatio 0.0 on fresh context");
    SDLTest_AssertCheck(SDL_Libretro_GetFPS(lr) == 0.0, "GetFPS 0.0 on fresh context");
    SDLTest_AssertCheck(SDL_Libretro_GetRotation(lr) == 0, "GetRotation 0 on fresh context");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetCoreName(lr), "") == 0, "GetCoreName empty on fresh context");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetCoreVersion(lr), "") == 0, "GetCoreVersion empty on fresh context");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetValidExtensions(lr), "") == 0, "GetValidExtensions empty on fresh context");
    SDLTest_AssertCheck(SDL_Libretro_GetStateSize(lr) == 0, "GetStateSize 0 on fresh context");
    SDLTest_AssertCheck(SDL_Libretro_GetSavestateContext(lr) == RETRO_SAVESTATE_CONTEXT_NORMAL, "GetSavestateContext NORMAL on fresh context");
    SDLTest_AssertCheck(SDL_Libretro_GetOptionCount(lr) == 0, "GetOptionCount 0 on fresh context");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

static int SDLCALL test_NullSafety(void *arg) {
    int w = -1, h = -1;

    SDLTest_AssertCheck(SDL_Libretro_IsCoreReady(NULL) == false, "IsCoreReady(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(NULL) == false, "IsGameReady(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_ShouldQuit(NULL) == false, "ShouldClose(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_GetTexture(NULL) == NULL, "GetTexture(NULL) NULL");
    SDL_Libretro_GetSize(NULL, &w, &h);
    SDLTest_AssertCheck(w == 0 && h == 0, "GetSize(NULL) returns 0x0, got %dx%d", w, h);
    SDLTest_AssertCheck(SDL_Libretro_GetAspectRatio(NULL) == 0.0f, "GetAspectRatio(NULL) 0.0");
    SDLTest_AssertCheck(SDL_Libretro_GetFPS(NULL) == 0.0, "GetFPS(NULL) 0.0");
    SDLTest_AssertCheck(SDL_Libretro_GetRotation(NULL) == 0, "GetRotation(NULL) 0");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetCoreName(NULL), "") == 0, "GetCoreName(NULL) empty");
    SDLTest_AssertCheck(SDL_Libretro_GetVolume(NULL) == 0.0f, "GetVolume(NULL) 0.0");
    SDLTest_AssertCheck(SDL_Libretro_GetSpeed(NULL) == 1.0f, "GetSpeed(NULL) 1.0");
    SDLTest_AssertCheck(SDL_Libretro_GetStateSize(NULL) == 0, "GetStateSize(NULL) 0");
    SDLTest_AssertCheck(SDL_Libretro_GetSavestateContext(NULL) == RETRO_SAVESTATE_CONTEXT_NORMAL, "GetSavestateContext(NULL) NORMAL");
    SDLTest_AssertCheck(SDL_Libretro_GetOptionCount(NULL) == 0, "GetOptionCount(NULL) 0");
    SDLTest_AssertCheck(SDL_Libretro_GetOption(NULL, "foo") == NULL, "GetOption(NULL) NULL");
    SDLTest_AssertCheck(SDL_Libretro_GetOptionByIndex(NULL, 0) == NULL, "GetOptionByIndex(NULL) NULL");
    SDLTest_AssertCheck(SDL_Libretro_GetCoreDirectory(NULL) == NULL, "GetCoreDirectory(NULL) NULL");
    SDLTest_AssertCheck(SDL_Libretro_GetCoreAssetsDirectory(NULL) == NULL, "GetCoreAssetsDirectory(NULL) NULL");
    SDLTest_AssertCheck(SDL_Libretro_GetUsername(NULL) == NULL, "GetUsername(NULL) NULL");
    SDLTest_AssertCheck(SDL_Libretro_GetFitMode(NULL) == SDL_LIBRETRO_FIT_ASPECT, "GetFitMode(NULL) Aspect");
    SDLTest_AssertCheck(SDL_Libretro_GetLogLevel(NULL) == SDL_LOG_PRIORITY_INVALID, "GetLogLevel(NULL) Invalid");
    SDLTest_AssertCheck(SDL_Libretro_GetRewindRemaining(NULL) == 0.0, "GetRewindRemaining(NULL) 0.0");
    SDLTest_AssertCheck(SDL_Libretro_GetRewindMemoryUsage(NULL) == 0, "GetRewindMemoryUsage(NULL) 0");

    return TEST_COMPLETED;
}

static int SDLCALL test_DirectorySetters(void *arg) {
    SDL_Libretro* lr = SDL_Libretro_Create();

    SDL_RemovePath("/tmp/sdl_libretro_no_cores");
    SDLTest_AssertCheck(SDL_Libretro_SetCoreDirectory(lr, "/tmp/sdl_libretro_no_cores") == false, "SetCoreDirectory fails for a missing directory");
    SDLTest_AssertCheck(SDL_strcmp(lr->coreDirectory, "/tmp/sdl_libretro_no_cores") == 0, "Missing CoreDirectory is still stored");
    SDL_CreateDirectory("/tmp/sdl_libretro_cores");
    SDLTest_AssertCheck(SDL_Libretro_SetCoreDirectory(lr, "/tmp/sdl_libretro_cores") == true, "SetCoreDirectory returns true");
    SDLTest_AssertCheck(SDL_strcmp(lr->coreDirectory, "/tmp/sdl_libretro_cores") == 0, "CoreDirectory stored correctly");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetCoreDirectory(lr), "/tmp/sdl_libretro_cores") == 0, "GetCoreDirectory returns it");
    SDL_RemovePath("/tmp/sdl_libretro_cores");
    SDL_IOStream* notDir = SDL_IOFromFile("/tmp/sdl_libretro_cores_file", "wb");
    if (notDir) SDL_CloseIO(notDir);
    SDLTest_AssertCheck(SDL_Libretro_SetCoreDirectory(lr, "/tmp/sdl_libretro_cores_file") == false, "SetCoreDirectory fails for a file");
    SDL_RemovePath("/tmp/sdl_libretro_cores_file");
    // Leftovers from prior runs would mask the "not created" checks below.
    SDL_RemovePath("/tmp/saves");
    SDL_RemovePath("/tmp/system");
    SDLTest_AssertCheck(SDL_Libretro_SetSaveDirectory(lr, "/tmp/saves") == true, "SetSaveDirectory returns true");
    SDLTest_AssertCheck(SDL_strcmp(lr->saveDirectory, "/tmp/saves") == 0, "SaveDirectory stored correctly");
    SDLTest_AssertCheck(SDL_GetPathInfo("/tmp/saves", NULL) == false, "SetSaveDirectory does not create the directory (LoadCore does)");
    SDLTest_AssertCheck(SDL_Libretro_SetSaveDirectory(lr, "") == true, "SetSaveDirectory(\"\") returns true");
    SDLTest_AssertCheck(lr->saveDirectory[0] == '\0', "Empty path clears the save directory");
    SDLTest_AssertCheck(SDL_Libretro_SetSaveDirectory(lr, NULL) == true, "SetSaveDirectory(NULL) returns true");
    SDLTest_AssertCheck(SDL_strstr(lr->saveDirectory, "/saves") != NULL,
        "NULL resets the save directory to '<pref>/saves': '%s'", lr->saveDirectory);
    SDLTest_AssertCheck(SDL_Libretro_SetSystemDirectory(lr, "/tmp/system") == true, "SetSystemDirectory returns true");
    SDLTest_AssertCheck(SDL_strcmp(lr->systemDirectory, "/tmp/system") == 0, "SystemDirectory stored correctly");
    SDLTest_AssertCheck(SDL_GetPathInfo("/tmp/system", NULL) == false, "SetSystemDirectory does not create explicit paths");
    SDLTest_AssertCheck(SDL_Libretro_SetSystemDirectory(lr, "") == true, "SetSystemDirectory(\"\") returns true");
    SDLTest_AssertCheck(lr->systemDirectory[0] == '\0', "Empty path clears the system directory");
    SDLTest_AssertCheck(SDL_Libretro_SetSystemDirectory(lr, NULL) == true, "SetSystemDirectory(NULL) returns true");
    SDLTest_AssertCheck(SDL_strstr(lr->systemDirectory, "/system") != NULL,
        "NULL resets the system directory to '<pref>/system': '%s'", lr->systemDirectory);
    SDLTest_AssertCheck(SDL_Libretro_SetCoreAssetsDirectory(lr, "/tmp/assets") == true, "SetCoreAssetsDirectory returns true");
    SDLTest_AssertCheck(SDL_strcmp(lr->coreAssetsDirectory, "/tmp/assets") == 0, "CoreAssetsDirectory stored correctly");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetCoreAssetsDirectory(lr), "/tmp/assets") == 0, "GetCoreAssetsDirectory returns it");
    SDLTest_AssertCheck(SDL_Libretro_SetCoreAssetsDirectory(lr, "") == true && SDL_Libretro_GetCoreAssetsDirectory(lr) == NULL,
        "Empty path clears the core assets directory");
    SDL_Libretro_SetCoreAssetsDirectory(lr, "/tmp/assets");
    SDLTest_AssertCheck(SDL_Libretro_SetCoreAssetsDirectory(lr, NULL) == true && SDL_Libretro_GetCoreAssetsDirectory(lr) == NULL,
        "NULL path clears the core assets directory");
    SDLTest_AssertCheck(SDL_Libretro_SetUsername(lr, "TestUser") == true, "SetUsername returns true");
    SDLTest_AssertCheck(SDL_strcmp(lr->username, "TestUser") == 0, "Username stored correctly");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetUsername(lr), "TestUser") == 0, "GetUsername returns it");

    SDLTest_AssertCheck(SDL_Libretro_SetCoreDirectory(NULL, "/tmp") == false, "SetCoreDirectory(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_SetSaveDirectory(NULL, "/tmp") == false, "SetSaveDirectory(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_SetSystemDirectory(NULL, "/tmp") == false, "SetSystemDirectory(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_SetCoreAssetsDirectory(NULL, "/tmp") == false, "SetCoreAssetsDirectory(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_SetUsername(NULL, "x") == false, "SetUsername(NULL) false");

    SDLTest_AssertCheck(SDL_Libretro_SetCoreDirectory(lr, "") == true, "SetCoreDirectory(empty path) true");
    SDLTest_AssertCheck(SDL_strcmp(lr->coreDirectory, "") == 0, "Empty path clears the core directory");
    SDLTest_AssertCheck(SDL_Libretro_GetCoreDirectory(lr) == NULL, "GetCoreDirectory NULL once cleared");
    SDL_Libretro_SetCoreDirectory(lr, NULL);
    size_t coreDirLen = SDL_strlen(lr->coreDirectory);
    SDLTest_AssertCheck(coreDirLen >= 5 && SDL_strcmp(lr->coreDirectory + coreDirLen - 5, "cores") == 0,
        "NULL path selects the default '<base>cores': '%s'", lr->coreDirectory);
    SDLTest_AssertCheck(SDL_Libretro_SetUsername(lr, NULL) == true, "SetUsername(NULL path) true");
    SDLTest_AssertCheck(SDL_strcmp(lr->username, "") == 0, "NULL username stores empty string");
    SDLTest_AssertCheck(SDL_Libretro_GetUsername(lr) != NULL && SDL_Libretro_GetUsername(lr)[0] == '\0', "GetUsername returns an empty name");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

/* Writes a minimal .info file into a fake core directory. */
static void test_WriteCoreInfo(const char* dir, const char* base, const char* corename, const char* extensions, const char* extra) {
    char path[SDL_LIBRETRO_MAX_PATH];
    char text[512];
    SDL_snprintf(path, sizeof(path), "%s/%s.info", dir, base);
    SDL_snprintf(text, sizeof(text), "corename = \"%s\"\nsupported_extensions = \"%s\"\n%s", corename, extensions, extra ? extra : "");
    SDL_SaveFile(path, text, SDL_strlen(text));
}

/* Counts how often a token appears in a semicolon-separated filter. */
static int test_CountFilterToken(const char* filter, const char* token) {
    int count = 0;
    size_t tokenLen = SDL_strlen(token);
    for (const char* p = filter; p != NULL && *p != '\0';) {
        const char* end = SDL_strchr(p, ';');
        size_t len = end != NULL ? (size_t)(end - p) : SDL_strlen(p);
        if (len == tokenLen && SDL_strncmp(p, token, len) == 0) {
            count++;
        }
        p = end != NULL ? end + 1 : p + len;
    }
    return count;
}

/* Removes a fake core directory and the files the tests put in it. */
static void test_RemoveCoreDir(const char* dir) {
    int count = 0;
    char** files = SDL_GlobDirectory(dir, NULL, 0, &count);
    for (int i = 0; files && i < count; i++) {
        char path[SDL_LIBRETRO_MAX_PATH];
        SDL_snprintf(path, sizeof(path), "%s/%s", dir, files[i]);
        SDL_RemovePath(path);
    }
    SDL_free(files);
    SDL_RemovePath(dir);
}

/* A core that claims the content's extension but fails to load reports why,
   rather than that no core was found. */
static int SDLCALL test_CoreLoadError(void *arg) {
    (void)arg;
    const char* dir = "/tmp/sdl_libretro_core_load_error";
    test_RemoveCoreDir(dir);
    SDL_CreateDirectory(dir);

    // "broken" claims .txt, but its library isn't a loadable core.
    char broken[SDL_LIBRETRO_MAX_PATH];
    SDL_snprintf(broken, sizeof(broken), "%s/broken%s", dir, SDL_LIBRETRO_CORE_EXTENSION);
    SDL_SaveFile(broken, "not a core", 10);
    test_WriteCoreInfo(dir, "broken", "Broken", "txt", NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetCoreDirectory(lr, dir);
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, "game.txt") == false, "A core that won't load fails the game load");
    SDLTest_AssertCheck(SDL_strstr(SDL_GetError(), "Failed to load core") != NULL,
        "The error is the core's load failure: %s", SDL_GetError());
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, "game.xyz") == false, "Content no core claims fails");
    SDLTest_AssertCheck(SDL_strstr(SDL_GetError(), "No core found for extension 'xyz'") != NULL,
        "The error says no core claims it: %s", SDL_GetError());

    SDL_Libretro_Destroy(lr);
    test_RemoveCoreDir(dir);
    return TEST_COMPLETED;
}

static int SDLCALL test_CoreLibrarySorted(void *arg) {
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    const char* dir = "/tmp/sdl_libretro_sorted_cores";
    test_RemoveCoreDir(dir);
    SDL_CreateDirectory(dir);

    // File names run opposite to the core names, so neither directory order
    // nor file name order matches the expected library order.
    test_WriteCoreInfo(dir, "f", "Alpha", "none", NULL);
    test_WriteCoreInfo(dir, "e", "bravo", "none", NULL);
    test_WriteCoreInfo(dir, "d", "Charlie", "none", NULL);
    test_WriteCoreInfo(dir, "c", "delta", "none", NULL);
    test_WriteCoreInfo(dir, "b", "Echo", "none", NULL);
    test_WriteCoreInfo(dir, "a", "Echo", "none", NULL);

    // Two real cores claiming the same extension; "Aardvark" must win.
    test_WriteCoreInfo(dir, "acore", "Zebra", "sortext", NULL);
    test_WriteCoreInfo(dir, "zcore", "Aardvark", "sortext", NULL);
    char acore[SDL_LIBRETRO_MAX_PATH], zcore[SDL_LIBRETRO_MAX_PATH];
    SDL_snprintf(acore, sizeof(acore), "%s/acore%s", dir, SDL_LIBRETRO_CORE_EXTENSION);
    SDL_snprintf(zcore, sizeof(zcore), "%s/zcore%s", dir, SDL_LIBRETRO_CORE_EXTENSION);
    SDL_CopyFile(TEST_CORE_PATH, acore);
    SDL_CopyFile(TEST_CORE_PATH, zcore);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDLTest_AssertCheck(SDL_Libretro_SetCoreDirectory(lr, dir) == true, "SetCoreDirectory scans the fake cores");
    SDLTest_AssertCheck(lr->coreLibraryCount == 8, "Core library has 8 entries, got %u", lr->coreLibraryCount);

    // Case-insensitive by name, ties broken by path.
    static const char* expectedNames[] = {"Aardvark", "Alpha", "bravo", "Charlie", "delta", "Echo", "Echo", "Zebra"};
    static const char* expectedFiles[] = {"zcore", "f", "e", "d", "c", "a", "b", "acore"};
    for (unsigned i = 0; i < lr->coreLibraryCount && i < SDL_arraysize(expectedNames); i++) {
        char file[SDL_LIBRETRO_MAX_PATH];
        SDL_Libretro_GetFileName(file, sizeof(file), lr->coreLibrary[i].path, false);
        SDLTest_AssertCheck(SDL_strcmp(lr->coreLibrary[i].corename, expectedNames[i]) == 0 && SDL_strcmp(file, expectedFiles[i]) == 0,
            "Entry %u is %s (%s), got %s (%s)", i, expectedNames[i], expectedFiles[i], lr->coreLibrary[i].corename, file);
    }

    // The first match in sorted order wins.
    SDLTest_AssertCheck(SDL_Libretro_LoadCoreForGame(lr, "/tmp/game.sortext", NULL) != NULL, "LoadCoreForGame finds a core");
    SDLTest_AssertCheck(SDL_strcmp(lr->core.corePath, zcore) == 0, "Sorted first core was loaded, got '%s'", lr->core.corePath);

    SDL_Libretro_Destroy(lr);
    test_RemoveCoreDir(dir);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_CoreForFolder(void *arg) {
    // Every folder holding the path counts, whichever the separator, but not the file name.
    SDLTest_AssertCheck(SDL_Libretro_FolderInList("/roms/Nintendo - Game Boy/tetris.gb", "Nintendo - Game Boy"), "Folder of a / path");
    SDLTest_AssertCheck(SDL_Libretro_FolderInList("C:\\roms\\Sony - PlayStation\\game.cue", "Sony - PlayStation"), "Folder of a \\ path");
    SDLTest_AssertCheck(SDL_Libretro_FolderInList("/roms/Nintendo - Game Boy/Europe/tetris.gb", "Nintendo - Game Boy"), "Ancestor folder");
    SDLTest_AssertCheck(!SDL_Libretro_FolderInList("Nintendo - Game Boy", "Nintendo - Game Boy"), "The file name is not a folder");
    SDLTest_AssertCheck(!SDL_Libretro_FolderInList("/roms/tetris.gb", NULL), "No database");

#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    const char* dir = "/tmp/sdl_libretro_folder_cores";
    test_RemoveCoreDir(dir);
    SDL_CreateDirectory(dir);

    // "Aardvark" sorts first and also claims .gb, so it wins on the extension
    // alone; "Gameboy" only wins when a folder names its system.
    test_WriteCoreInfo(dir, "acore", "Aardvark", "gb|gba", "database = \"Nintendo - Game Boy Advance\"\n");
    test_WriteCoreInfo(dir, "gcore", "Gameboy", "gb|gbc", "database = \"Nintendo - Game Boy|Nintendo - Game Boy Color\"\n");
    char acore[SDL_LIBRETRO_MAX_PATH], gcore[SDL_LIBRETRO_MAX_PATH], zcore[SDL_LIBRETRO_MAX_PATH];
    SDL_snprintf(acore, sizeof(acore), "%s/acore%s", dir, SDL_LIBRETRO_CORE_EXTENSION);
    SDL_snprintf(gcore, sizeof(gcore), "%s/gcore%s", dir, SDL_LIBRETRO_CORE_EXTENSION);
    SDL_snprintf(zcore, sizeof(zcore), "%s/zcore%s", dir, SDL_LIBRETRO_CORE_EXTENSION);
    SDL_CopyFile(TEST_CORE_PATH, acore);
    SDL_CopyFile(TEST_CORE_PATH, gcore);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetCoreDirectory(lr, dir);
    SDLTest_AssertCheck(lr->coreLibraryCount == 2 && lr->coreLibrary[1].database != NULL &&
        SDL_strcmp(lr->coreLibrary[1].database, "Nintendo - Game Boy|Nintendo - Game Boy Color") == 0,
        "The core library reads the database field");
    const SDL_Libretro_CoreInfo* cores[4];
    int best = 0;

    // Extension alone: ambiguous, so the first sorted core loads.
    SDLTest_AssertCheck(SDL_Libretro_FindCoresForContent(lr, "/roms/tetris.gb", NULL, cores, &best) == 2 && best == 2,
        "Both cores fit by extension, best %d", best);
    SDLTest_AssertCheck(SDL_Libretro_LoadCoreForGame(lr, "/roms/tetris.gb", NULL) == &lr->coreLibrary[0], "Core found by extension");
    SDLTest_AssertCheck(SDL_strcmp(lr->core.corePath, acore) == 0, "Extension alone picks the first core, got '%s'", lr->core.corePath);
    SDL_Libretro_UnloadCore(lr);

    // Extension and folder: the core whose database names the folder, then the rest.
    SDLTest_AssertCheck(SDL_Libretro_FindCoresForContent(lr, "/roms/nintendo - game boy/tetris.gb", NULL, cores, &best) == 2 &&
        best == 1 && cores[0] == &lr->coreLibrary[1], "The folder narrows the extension match, best %d", best);
    SDLTest_AssertCheck(SDL_Libretro_LoadCoreForGame(lr, "/roms/Nintendo - Game Boy/Europe/tetris.gb", NULL) != NULL, "Core found by an ancestor folder");
    SDLTest_AssertCheck(SDL_strcmp(lr->core.corePath, gcore) == 0, "An ancestor folder narrows the extension match, got '%s'", lr->core.corePath);
    SDL_Libretro_UnloadCore(lr);

    // Unknown or missing extension: the folder alone.
    SDLTest_AssertCheck(SDL_Libretro_LoadCoreForGame(lr, "/roms/Nintendo - Game Boy/tetris.xyz", NULL) != NULL, "Core found by folder alone");
    SDLTest_AssertCheck(SDL_strcmp(lr->core.corePath, gcore) == 0, "Folder fallback picks the matching core, got '%s'", lr->core.corePath);
    SDL_Libretro_UnloadCore(lr);
    SDLTest_AssertCheck(SDL_Libretro_LoadCoreForGame(lr, "/roms/Nintendo - Game Boy Advance/metroid", NULL) != NULL, "Core found by folder without an extension");
    SDLTest_AssertCheck(SDL_strcmp(lr->core.corePath, acore) == 0, "Extension-less content picks the folder's core, got '%s'", lr->core.corePath);
    SDL_Libretro_UnloadCore(lr);

    // Inside an archive: the inner file's extension, and the folders both in
    // and around the archive.
    SDLTest_AssertCheck(SDL_Libretro_FindCoresForContent(lr, "game/zelda.gbc", "/roms/zelda.zip", cores, &best) == 1 &&
        cores[0] == &lr->coreLibrary[1], "The archive's inner file is matched");
    SDLTest_AssertCheck(SDL_Libretro_FindCoresForContent(lr, "game/zelda.bin", "/roms/Nintendo - Game Boy/Europe/zelda.zip", cores, &best) == 1 &&
        cores[0] == &lr->coreLibrary[1], "A folder holding the archive is matched");
    SDLTest_AssertCheck(SDL_Libretro_FindCoresForContent(lr, "game/Nintendo - Game Boy Advance/metroid.bin", "/roms/pack.zip", cores, &best) == 1 &&
        cores[0] == &lr->coreLibrary[0], "A folder inside the archive is matched");

    // A core listing the archive's extension takes it only with block_extract.
    SDL_CopyFile(TEST_CORE_PATH, zcore);
    test_WriteCoreInfo(dir, "zcore", "Zip", "zip", NULL);
    SDL_Libretro_SetCoreDirectory(lr, dir);
    SDLTest_AssertCheck(SDL_Libretro_FindCoresForContent(lr, "game/zelda.bin", "/roms/zelda.zip", cores, &best) == 0,
        "The archive's extension needs block_extract");
    SDLTest_AssertCheck(SDL_Libretro_FindCoresForContent(lr, "/roms/zelda.zip", NULL, cores, &best) == 1 &&
        cores[0] == &lr->coreLibrary[2], "An unopened archive is matched by its extension");
    test_WriteCoreInfo(dir, "zcore", "Zip", "zip", "block_extract = \"true\"\n");
    SDL_Libretro_SetCoreDirectory(lr, dir);
    SDLTest_AssertCheck(SDL_Libretro_FindCoresForContent(lr, "game/zelda.bin", "/roms/zelda.zip", cores, &best) == 1 &&
        cores[0] == &lr->coreLibrary[2], "A block_extract core takes the archive");
    SDLTest_AssertCheck(SDL_Libretro_FindCoresForContent(lr, "game/tetris.gb", "/roms/tetris.zip", cores, &best) == 3 && best == 3,
        "The archive's and inner file's cores fit alike, best %d", best);
    SDLTest_AssertCheck(SDL_Libretro_FindCoresForContent(lr, "game/tetris.gb", "/roms/Nintendo - Game Boy/tetris.zip", cores, &best) == 3 &&
        best == 1 && cores[0] == &lr->coreLibrary[1], "The folder narrows an archive match, best %d", best);

    // Neither matches.
    SDL_ClearError();
    SDLTest_AssertCheck(SDL_Libretro_LoadCoreForGame(lr, "/roms/Sega - Mega Drive - Genesis/sonic.bin", NULL) == NULL, "No core for an unknown extension and folder");
    SDLTest_AssertCheck(SDL_strstr(SDL_GetError(), "No core found for extension 'bin'") != NULL, "Error names the extension, got '%s'", SDL_GetError());

    SDL_Libretro_Destroy(lr);
    test_RemoveCoreDir(dir);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_StartCoreWithoutContent(void *arg) {
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    const char* dir = "/tmp/sdl_libretro_nogame_cores";
    test_RemoveCoreDir(dir);
    SDL_CreateDirectory(dir);
    char core[SDL_LIBRETRO_MAX_PATH];
    SDL_snprintf(core, sizeof(core), "%s/nogame%s", dir, SDL_LIBRETRO_CORE_EXTENSION);
    SDL_CopyFile(TEST_CORE_PATH, core);
    test_WriteCoreInfo(dir, "nogame", "NoGame", "none", "supports_no_game = \"true\"\n");

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetCoreDirectory(lr, dir);
    SDLTest_AssertCheck(lr->coreLibraryCount == 1 && lr->coreLibrary[0].supports_no_game, "Library core reports supports_no_game");

    // Without a core there is nothing to start.
    SDL_ClearError();
    SDLTest_AssertCheck(SDL_Libretro_IsGameRequired(lr) == true, "Content required with no core loaded");
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, NULL) == false, "LoadGame(NULL) fails with no core loaded");
    SDLTest_AssertCheck(SDL_GetError()[0] != '\0', "LoadGame(NULL) sets an error with no core loaded");

    // Start the library core by name, without content.
    SDLTest_AssertCheck(SDL_Libretro_LoadCore(lr, "NoGame") == true, "LoadCore by library name");
    SDLTest_AssertCheck(SDL_Libretro_IsGameRequired(lr) == false, "The core reported SET_SUPPORT_NO_GAME");
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, NULL) == true, "LoadGame(NULL) starts the core");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Core running without content");
    SDLTest_AssertCheck(lr->core.contentPath[0] == '\0', "No content path for a content-less start");
    SDL_Libretro_Update(lr);

    SDL_Libretro_Destroy(lr);
    test_RemoveCoreDir(dir);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_VolumeSpeed(void *arg) {
    SDL_Libretro* lr = SDL_Libretro_Create();

    SDLTest_AssertCheck(SDL_Libretro_GetVolume(lr) == 1.0f, "Default volume is 1.0");
    SDL_Libretro_SetVolume(lr, 0.5f);
    SDLTest_AssertCheck(SDL_Libretro_GetVolume(lr) == 0.5f, "Volume set to 0.5");
    SDL_Libretro_SetVolume(lr, -1.0f);
    SDLTest_AssertCheck(SDL_Libretro_GetVolume(lr) == 0.0f, "Volume clamped to 0.0 from -1.0");
    SDL_Libretro_SetVolume(lr, 2.0f);
    SDLTest_AssertCheck(SDL_Libretro_GetVolume(lr) == 1.0f, "Volume clamped to 1.0 from 2.0");
    SDL_Libretro_SetVolume(NULL, 0.5f);

    SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 1.0f, "Default speed is 1.0");
    SDL_Libretro_SetSpeed(lr, 2.0f);
    SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 2.0f, "Speed set to 2.0");
    SDL_Libretro_SetSpeed(lr, 0.0f);
    SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 0.0f, "Speed 0.0 accepted (paused)");
    SDL_Libretro_SetSpeed(lr, -5.0f);
    SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 0.0f, "Speed clamped to 0.0 from -5.0");
    SDL_Libretro_SetSpeed(lr, 10.0f);
    SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 10.0f, "Speed set to 10.0");
    SDL_Libretro_SetSpeed(lr, 1.0e9f);
    SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == SDL_LIBRETRO_MAX_SPEED, "Speed clamped to the maximum from 1e9, got %f", SDL_Libretro_GetSpeed(lr));
    SDL_Libretro_SetSpeed(lr, 2.0f);
    SDL_Libretro_SetSpeed(lr, SDL_sqrtf(-1.0f));
    SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 2.0f, "NaN speed is ignored, got %f", SDL_Libretro_GetSpeed(lr));
    SDL_Libretro_SetSpeed(NULL, 2.0f);

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

/* A core's fastforward=false hands control back without wiping the user's speed. */
static int SDLCALL test_FastforwardOverrideSpeed(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    struct retro_fastforwarding_override off = { 0.0f, false, false, false };
    struct retro_fastforwarding_override on = { 3.0f, true, false, false };

    // An inactive override receiving false leaves the user's speed alone.
    SDL_Libretro_SetSpeed(lr, 0.5f);
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_FASTFORWARDING_OVERRIDE, &off);
    SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 0.5f, "Override false keeps speed 0.5, got %f", SDL_Libretro_GetSpeed(lr));
    SDLTest_AssertCheck(!SDL_Libretro_IsFastforwardOverrideActive(lr), "Override inactive after false");

    // Ending an active override restores the speed in effect when it started.
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_FASTFORWARDING_OVERRIDE, &on);
    SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 3.0f, "Override true sets ratio 3.0, got %f", SDL_Libretro_GetSpeed(lr));
    SDLTest_AssertCheck(SDL_Libretro_IsFastforwardOverrideActive(lr), "Override active after true");
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_FASTFORWARDING_OVERRIDE, &off);
    SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 0.5f, "Override false restores speed 0.5, got %f", SDL_Libretro_GetSpeed(lr));
    SDLTest_AssertCheck(!SDL_Libretro_IsFastforwardOverrideActive(lr), "Override inactive after false");

    // inhibit_toggle without fastforward disables fast-forward: one already
    // running stops, and the user can't start another, but can still slow
    // down or pause.
    struct retro_fastforwarding_override inhibit = { 0.0f, false, false, true };
    SDL_Libretro_SetSpeed(lr, 4.0f);
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_FASTFORWARDING_OVERRIDE, &inhibit);
    SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 1.0f, "Inhibit stops the user's fast-forward, got %f", SDL_Libretro_GetSpeed(lr));
    SDLTest_AssertCheck(!SDL_Libretro_IsFastforwardOverrideActive(lr), "Inhibit alone doesn't force fast-forward");
    SDL_Libretro_SetSpeed(lr, 2.0f);
    SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 1.0f, "Inhibit blocks a user fast-forward, got %f", SDL_Libretro_GetSpeed(lr));
    SDL_Libretro_SetSpeed(lr, 0.5f);
    SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 0.5f, "Inhibit still allows slow motion, got %f", SDL_Libretro_GetSpeed(lr));

    // With inhibit_toggle and fastforward, the core's speed can't be changed.
    struct retro_fastforwarding_override forced = { 3.0f, true, false, true };
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_FASTFORWARDING_OVERRIDE, &forced);
    SDL_Libretro_SetSpeed(lr, 1.0f);
    SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 3.0f, "Inhibited override ignores SetSpeed, got %f", SDL_Libretro_GetSpeed(lr));

    // Ending the forced fast-forward while still inhibiting never restores a fast-forward.
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_FASTFORWARDING_OVERRIDE, &inhibit);
    SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 0.5f, "Inhibit restores the slow-motion speed, got %f", SDL_Libretro_GetSpeed(lr));

    // Clearing inhibit_toggle hands control back to the user.
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_FASTFORWARDING_OVERRIDE, &off);
    SDL_Libretro_SetSpeed(lr, 2.0f);
    SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 2.0f, "The user fast-forwards again once inhibit clears, got %f", SDL_Libretro_GetSpeed(lr));

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_DRCDisable(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    // Force SDL's dummy audio driver so the stream opens on machines (and CI
    // runners) without a sound device. An SDL_AUDIO_DRIVER env var still wins.
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    SDL_Init(SDL_INIT_AUDIO);
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame succeeds with test content");
    SDLTest_AssertCheck(lr->core.audioStream != NULL, "Audio stream open after load");

    // Turning DRC off must unwind a leftover nudge rather than freeze it in
    // the stream's frequency ratio.
    lr->core.drcAdjustment = 1.004f;
    SDL_SetAudioStreamFrequencyRatio(lr->core.audioStream, lr->core.drcAdjustment);
    lr->core.drcEnabled = false;
    SDL_Libretro_UpdateDRC(lr, 1.0f);
    SDLTest_AssertCheck(lr->core.drcAdjustment == 1.0f, "DRC adjustment reset when disabled");
    float ratio = SDL_GetAudioStreamFrequencyRatio(lr->core.audioStream);
    SDLTest_AssertCheck(ratio == 1.0f, "Frequency ratio back to plain speed, got %f", ratio);

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

// Records the last keyboard callback so tests can check what the core sees.
static bool test_keyDown;
static unsigned test_keyCode;
static uint32_t test_keyCharacter;
static void RETRO_CALLCONV test_KeyboardEvent(bool down, unsigned keycode, uint32_t character, uint16_t key_modifiers) {
    (void)key_modifiers;
    test_keyDown = down;
    test_keyCode = keycode;
    test_keyCharacter = character;
}

// Push a synthetic key event through SDL_Libretro_HandleEvent().
static void SendKey(SDL_Libretro* lr, bool down, SDL_Scancode scancode, SDL_Keymod mod) {
    SDL_Event ev;
    SDL_zero(ev);
    ev.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    ev.key.scancode = scancode;
    ev.key.key = SDL_GetKeyFromScancode(scancode, SDL_KMOD_NONE, true);
    ev.key.mod = mod;
    ev.key.down = down;
    SDL_Libretro_HandleEvent(lr, &ev);
}

static int SDLCALL test_Input(void *arg) {
    SDL_Libretro* lr = SDL_Libretro_Create();

    SDLTest_AssertCheck(lr->keyboardPlayer1[RETRO_DEVICE_ID_JOYPAD_A] == SDL_SCANCODE_X, "Default A is X");
    SDL_Libretro_SetKeyboardMapping(lr, RETRO_DEVICE_ID_JOYPAD_A, SDL_SCANCODE_SPACE);
    SDLTest_AssertCheck(lr->keyboardPlayer1[RETRO_DEVICE_ID_JOYPAD_A] == SDL_SCANCODE_SPACE, "A remapped to Space");
    SDL_Libretro_SetKeyboardMapping(lr, -1, SDL_SCANCODE_Z);
    SDLTest_AssertCheck(lr->keyboardPlayer1[RETRO_DEVICE_ID_JOYPAD_A] == SDL_SCANCODE_SPACE, "Negative button is no-op");
    SDL_Libretro_SetKeyboardMapping(NULL, 0, SDL_SCANCODE_Z);

    SDL_Libretro_SetVirtualButton(lr, 0, RETRO_DEVICE_ID_JOYPAD_A, true);
    SDLTest_AssertCheck(lr->core.virtualJoypadState[0][RETRO_DEVICE_ID_JOYPAD_A] == true, "Virtual button A pressed");
    SDL_Libretro_SetVirtualButton(lr, 0, RETRO_DEVICE_ID_JOYPAD_A, false);
    SDLTest_AssertCheck(lr->core.virtualJoypadState[0][RETRO_DEVICE_ID_JOYPAD_A] == false, "Virtual button A released");
    /* Virtual buttons are now per-port: port 1 must not alias port 0. */
    SDL_Libretro_SetVirtualButton(lr, 1, RETRO_DEVICE_ID_JOYPAD_B, true);
    SDLTest_AssertCheck(lr->core.virtualJoypadState[1][RETRO_DEVICE_ID_JOYPAD_B] == true, "Virtual button on port 1 set");
    SDLTest_AssertCheck(lr->core.virtualJoypadState[0][RETRO_DEVICE_ID_JOYPAD_B] == false, "Port 1 does not alias port 0");
    SDL_Libretro_SetVirtualButton(lr, 16, 0, true);
    SDL_Libretro_SetVirtualButton(lr, 0, 16, true);
    SDL_Libretro_SetVirtualButton(NULL, 0, 0, true);

    SDLTest_AssertCheck(SDL_Libretro_GetPortDevice(lr, 0) == RETRO_DEVICE_JOYPAD, "Port 0 device defaults to JOYPAD");
    SDLTest_AssertCheck(SDL_Libretro_GetPortDevice(lr, SDL_LIBRETRO_MAX_USERS - 1) == RETRO_DEVICE_JOYPAD, "Last port device defaults to JOYPAD");
    SDLTest_AssertCheck(SDL_Libretro_SetPortDevice(lr, 0, RETRO_DEVICE_MOUSE) == true, "SetPortDevice port 0 true");
    SDLTest_AssertCheck(SDL_Libretro_GetPortDevice(lr, 0) == RETRO_DEVICE_MOUSE, "GetPortDevice returns stored device");
    SDLTest_AssertCheck(SDL_Libretro_SetPortDevice(lr, 0, RETRO_DEVICE_NONE) == true, "SetPortDevice port 0 NONE true");
    SDLTest_AssertCheck(SDL_Libretro_GetPortDevice(lr, 0) == RETRO_DEVICE_NONE, "Explicit NONE is preserved");
    SDLTest_AssertCheck(SDL_Libretro_SetPortDevice(lr, 1, RETRO_DEVICE_JOYPAD) == true, "SetPortDevice port 1 true");
    SDLTest_AssertCheck(SDL_Libretro_SetPortDevice(lr, 2, RETRO_DEVICE_JOYPAD) == true, "SetPortDevice port 2 true");
    SDLTest_AssertCheck(SDL_Libretro_SetPortDevice(lr, 16, RETRO_DEVICE_JOYPAD) == false, "SetPortDevice port 16 false");
    SDLTest_AssertCheck(SDL_Libretro_SetPortDevice(NULL, 0, RETRO_DEVICE_JOYPAD) == false, "SetPortDevice(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_GetPortDevice(lr, 16) == RETRO_DEVICE_NONE, "GetPortDevice out-of-range NONE");
    SDLTest_AssertCheck(SDL_Libretro_GetPortDevice(NULL, 0) == RETRO_DEVICE_NONE, "GetPortDevice(NULL) NONE");

    // Input descriptors (empty without a loaded core)
    SDLTest_AssertCheck(SDL_Libretro_GetInputDescriptorCount(lr) == 0, "Descriptor count 0 without core");
    SDLTest_AssertCheck(SDL_Libretro_GetInputDescriptor(lr, 0, NULL, NULL, NULL, NULL) == false, "GetInputDescriptor false without core");
    SDLTest_AssertCheck(SDL_Libretro_GetInputDescriptorCount(NULL) == 0, "GetInputDescriptorCount(NULL) 0");
    SDLTest_AssertCheck(SDL_Libretro_GetInputDescriptor(NULL, 0, NULL, NULL, NULL, NULL) == false, "GetInputDescriptor(NULL) false");

    // Keyboard callback characters: space is included and modifiers apply.
    lr->core.keyboard_event = test_KeyboardEvent;
    SendKey(lr, true, SDL_SCANCODE_SPACE, SDL_KMOD_NONE);
    SDLTest_AssertCheck(test_keyDown && test_keyCode == RETROK_SPACE && test_keyCharacter == ' ',
        "Space sends ' ', got key %u char %u", test_keyCode, (unsigned)test_keyCharacter);
    SendKey(lr, true, SDL_SCANCODE_1, SDL_KMOD_LSHIFT);
    SDLTest_AssertCheck(test_keyCode == RETROK_1 && test_keyCharacter == '!',
        "Shift+1 sends '!', got char %u", (unsigned)test_keyCharacter);
    SendKey(lr, true, SDL_SCANCODE_A, SDL_KMOD_NONE);
    SDLTest_AssertCheck(test_keyCharacter == 'a', "A sends 'a', got char %u", (unsigned)test_keyCharacter);
    SendKey(lr, true, SDL_SCANCODE_UP, SDL_KMOD_NONE);
    SDLTest_AssertCheck(test_keyCode == RETROK_UP && test_keyCharacter == 0,
        "Arrow keys send no character, got char %u", (unsigned)test_keyCharacter);
    SendKey(lr, false, SDL_SCANCODE_UP, SDL_KMOD_NONE);
    SDLTest_AssertCheck(!test_keyDown, "Key up reports released");
    lr->core.keyboard_event = NULL;

    // The polled state and the keyboard callback name each key the same way.
    static const struct { unsigned key; SDL_Scancode sc; } keys[] = {
        { RETROK_a, SDL_SCANCODE_A },
        { RETROK_3, SDL_SCANCODE_3 },
        { RETROK_QUOTE, SDL_SCANCODE_APOSTROPHE },
        { RETROK_KP_ENTER, SDL_SCANCODE_KP_ENTER },
        { RETROK_PAUSE, SDL_SCANCODE_PAUSE },
        { RETROK_PRINT, SDL_SCANCODE_PRINTSCREEN },
        { RETROK_OEM_102, SDL_SCANCODE_NONUSBACKSLASH },
        { RETROK_LSUPER, SDL_SCANCODE_LGUI },
        { RETROK_MENU, SDL_SCANCODE_APPLICATION },
    };
    for (size_t i = 0; i < SDL_arraysize(keys); i++) {
        SDLTest_AssertCheck(SDL_Libretro_RetroKeyToScancode(keys[i].key) == keys[i].sc, "RETROK %u polls scancode %d", keys[i].key, (int)keys[i].sc);
        SDLTest_AssertCheck(SDL_Libretro_ScancodeToRetroKey(keys[i].sc) == keys[i].key, "Scancode %d reports RETROK %u", (int)keys[i].sc, keys[i].key);
    }
    // Shifted symbols share a key with their base symbol, so they never read as pressed.
    SDLTest_AssertCheck(SDL_Libretro_RetroKeyToScancode(RETROK_HASH) == SDL_SCANCODE_UNKNOWN, "RETROK_HASH has no key");
    SDLTest_AssertCheck(SDL_Libretro_RetroKeyToScancode(RETROK_PLUS) == SDL_SCANCODE_UNKNOWN, "RETROK_PLUS has no key");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

/* Drives SDL_Libretro_HandleEvent() with gamepad hotplug events backed by
   virtual joysticks, verifying gamepadCount tracks the highest occupied
   slot + 1 through additions and removals. */
static int SDLCALL test_GamepadEvents(void *arg) {
    // Created before the gamepad subsystem is up, so nothing is scanned and the
    // count doesn't depend on what is plugged into the machine.
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Init(SDL_INIT_GAMEPAD);

    SDLTest_AssertCheck(lr->gamepadCount == 0, "gamepadCount 0 on fresh context");

    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    SDL_JoystickID jid1 = SDL_AttachVirtualJoystick(&desc);
    SDL_JoystickID jid2 = SDL_AttachVirtualJoystick(&desc);
    SDLTest_AssertCheck(jid1 != 0 && jid2 != 0, "Attached two virtual gamepads");

    SDL_Event ev;
    SDL_zero(ev);
    ev.type = SDL_EVENT_GAMEPAD_ADDED;
    ev.gdevice.which = jid1;
    SDL_Libretro_HandleEvent(lr, &ev);
    SDLTest_AssertCheck(lr->gamepads[0] != NULL, "Slot 0 filled after first add");
    SDLTest_AssertCheck(lr->gamepadCount == 1, "gamepadCount 1 after first add, got %u", lr->gamepadCount);

    ev.gdevice.which = jid2;
    SDL_Libretro_HandleEvent(lr, &ev);
    SDLTest_AssertCheck(lr->gamepads[1] != NULL, "Slot 1 filled after second add");
    SDLTest_AssertCheck(lr->gamepadCount == 2, "gamepadCount 2 after second add, got %u", lr->gamepadCount);

    // A repeated add for an open gamepad doesn't take a second port.
    SDL_Libretro_HandleEvent(lr, &ev);
    SDLTest_AssertCheck(lr->gamepads[2] == NULL && lr->gamepadCount == 2,
        "Repeated add is ignored, got %u", lr->gamepadCount);

    // Removing slot 0 leaves slot 1 occupied, so the count stays 2.
    SDL_zero(ev);
    ev.type = SDL_EVENT_GAMEPAD_REMOVED;
    ev.gdevice.which = jid1;
    SDL_Libretro_HandleEvent(lr, &ev);
    SDLTest_AssertCheck(lr->gamepads[0] == NULL, "Slot 0 cleared after removal");
    SDLTest_AssertCheck(lr->gamepadCount == 2, "gamepadCount stays 2 while slot 1 occupied, got %u", lr->gamepadCount);

    // Removing the last gamepad drops the count to 0.
    ev.gdevice.which = jid2;
    SDL_Libretro_HandleEvent(lr, &ev);
    SDLTest_AssertCheck(lr->gamepads[1] == NULL, "Slot 1 cleared after removal");
    SDLTest_AssertCheck(lr->gamepadCount == 0, "gamepadCount 0 after all removed, got %u", lr->gamepadCount);

    // Once every port is full, an extra gamepad is closed rather than leaked.
    SDL_JoystickID jids[SDL_LIBRETRO_MAX_USERS + 1];
    SDL_zero(ev);
    ev.type = SDL_EVENT_GAMEPAD_ADDED;
    for (unsigned i = 0; i < SDL_LIBRETRO_MAX_USERS + 1; i++) {
        jids[i] = SDL_AttachVirtualJoystick(&desc);
        ev.gdevice.which = jids[i];
        SDL_Libretro_HandleEvent(lr, &ev);
    }
    SDLTest_AssertCheck(lr->gamepadCount == SDL_LIBRETRO_MAX_USERS, "Every port filled, got %u", lr->gamepadCount);
    SDLTest_AssertCheck(SDL_GetGamepadFromID(jids[SDL_LIBRETRO_MAX_USERS]) == NULL,
        "Gamepad without a free port is closed");
    SDL_Libretro_Destroy(lr);
    for (unsigned i = 0; i < SDL_LIBRETRO_MAX_USERS + 1; i++) {
        SDL_DetachVirtualJoystick(jids[i]);
    }

    SDL_DetachVirtualJoystick(jid1);
    SDL_DetachVirtualJoystick(jid2);
    return TEST_COMPLETED;
}

static int SDLCALL test_GamepadScan(void *arg) {
    (void)arg;
    SDL_Init(SDL_INIT_GAMEPAD);
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    SDL_JoystickID jid1 = SDL_AttachVirtualJoystick(&desc);
    SDL_JoystickID jid2 = SDL_AttachVirtualJoystick(&desc);
    SDLTest_AssertCheck(jid1 != 0 && jid2 != 0, "Attached two virtual gamepads");

    // A context created while gamepads are connected opens them without events.
    SDL_Libretro* lr = SDL_Libretro_Create();
    bool found1 = false, found2 = false;
    for (unsigned i = 0; i < SDL_LIBRETRO_MAX_USERS; i++) {
        if (!lr->gamepads[i]) continue;
        if (SDL_GetGamepadID(lr->gamepads[i]) == jid1) found1 = true;
        if (SDL_GetGamepadID(lr->gamepads[i]) == jid2) found2 = true;
    }
    SDLTest_AssertCheck(found1 && found2, "Create opens the connected gamepads");
    SDLTest_AssertCheck(lr->gamepadCount >= 2, "Create counts the connected gamepads, got %u", lr->gamepadCount);
    SDL_Libretro_Destroy(lr);

    SDL_DetachVirtualJoystick(jid1);
    SDL_DetachVirtualJoystick(jid2);
    SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    return TEST_COMPLETED;
}

static int SDLCALL test_Options(void *arg) {
    SDL_Libretro* lr = SDL_Libretro_Create();

    SDLTest_AssertCheck(SDL_Libretro_GetOptionCount(lr) == 0, "Option count 0 on fresh context");
    SDLTest_AssertCheck(SDL_Libretro_GetOptionByIndex(lr, 0) == NULL, "GetOptionByIndex(0) NULL on empty");
    SDLTest_AssertCheck(SDL_Libretro_GetOption(lr, "foo") == NULL, "GetOption NULL on empty");
    SDLTest_AssertCheck(SDL_Libretro_AreOptionsDirty(lr) == false, "Options not dirty on fresh context");
    SDLTest_AssertCheck(SDL_Libretro_SetOptionValue(lr, "key", "val") == false, "SetOptionValue false on empty");
    SDLTest_AssertCheck(SDL_Libretro_ResetOption(lr, "key") == false, "ResetOption false on empty");
    SDL_Libretro_ResetAllOptions(lr);

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

/* Exercises the deprecated RETRO_ENVIRONMENT_SET_VARIABLES path directly, which
   the test core (v2 only) never triggers, by driving the static env callback on
   a context with no core. */
static int SDLCALL test_SetVariablesLegacy(void *arg) {
    SDL_Libretro* lr = SDL_Libretro_Create();

    // Build a variable with more values than the old fixed cap to prove the
    // dynamic parser doesn't truncate. "v0" is the default (first value).
    const unsigned bigCount = RETRO_NUM_CORE_OPTION_VALUES_MAX + 50;
    size_t bufSize = 32 + bigCount * 8;
    char* big = (char*)SDL_malloc(bufSize);
    size_t off = (size_t)SDL_snprintf(big, bufSize, "Big Option; ");
    for (unsigned i = 0; i < bigCount; i++) {
        off += (size_t)SDL_snprintf(big + off, bufSize - off, "%sv%u", i ? "|" : "", i);
    }

    struct retro_variable vars[] = {
        // Extra spaces after ';' and around the standard single space are tolerated.
        { "leg_bool", "Enable Feature;  enabled|disabled" },
        { "leg_big", big },
        // Empty values are skipped, rather than ending the list.
        { "leg_gap", "Gap; a||b" },
        { "leg_lead", "Lead; |a|b" },
        // A key listed twice keeps its first definition.
        { "leg_bool", "Duplicate; x|y" },
        { NULL, NULL },
    };
    bool ok = SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_VARIABLES, vars);
    SDLTest_AssertCheck(ok == true, "SET_VARIABLES returns true");
    SDLTest_AssertCheck(SDL_Libretro_GetOptionCount(lr) == 4, "Four legacy options registered");

    const SDL_LibretroOption* gap = SDL_Libretro_GetOption(lr, "leg_gap");
    SDLTest_AssertCheck(gap && gap->valuesCount == 2 && SDL_strcmp(gap->values[0].value, "a") == 0 && SDL_strcmp(gap->values[1].value, "b") == 0,
        "An empty value in the middle is skipped");
    const SDL_LibretroOption* lead = SDL_Libretro_GetOption(lr, "leg_lead");
    SDLTest_AssertCheck(lead && lead->valuesCount == 2 && SDL_strcmp(lead->values[0].value, "a") == 0 && SDL_strcmp(lead->values[1].value, "b") == 0,
        "A leading empty value is skipped");
    SDLTest_AssertCheck(lead && SDL_strcmp(lead->value, "a") == 0 && SDL_strcmp(lead->defaultValue, "a") == 0,
        "The first non-empty value is the default");

    const SDL_LibretroOption* b = SDL_Libretro_GetOption(lr, "leg_bool");
    SDLTest_AssertCheck(b && SDL_strcmp(b->desc, "Enable Feature") == 0, "Label parsed, trailing space trimmed");
    SDLTest_AssertCheck(b && SDL_strcmp(b->value, "enabled") == 0, "First value is the default");
    SDLTest_AssertCheck(b && SDL_strcmp(b->defaultValue, "enabled") == 0, "Default value stored");
    SDLTest_AssertCheck(b && b->valuesCount == 2, "Two values parsed");
    SDLTest_AssertCheck(b && SDL_strcmp(b->values[0].value, "enabled") == 0, "Value 0 is enabled");
    SDLTest_AssertCheck(b && SDL_strcmp(b->values[1].value, "disabled") == 0, "Value 1 is disabled");
    SDLTest_AssertCheck(b && b->values[0].label == NULL, "Legacy values carry no label");

    // The whole point of the dynamic array: no truncation past the old cap.
    const SDL_LibretroOption* big_opt = SDL_Libretro_GetOption(lr, "leg_big");
    SDLTest_AssertCheck(big_opt && big_opt->valuesCount == bigCount, "All values parsed (no truncation)");
    SDLTest_AssertCheck(big_opt && SDL_strcmp(big_opt->value, "v0") == 0, "Big option default is v0");
    SDLTest_AssertCheck(big_opt && SDL_strcmp(big_opt->values[bigCount - 1].value, "v177") == 0,
        "Last value survives");

    // Values are validated against the declared list, same as v2 options.
    SDLTest_AssertCheck(SDL_Libretro_SetOptionValue(lr, "leg_bool", "disabled") == true, "Set declared value");
    SDLTest_AssertCheck(SDL_Libretro_SetOptionValue(lr, "leg_bool", "bogus") == false, "Reject undeclared value");

    // A missing default, or one that isn't a declared value, falls back to the first value.
    static struct retro_core_option_v2_definition defs[4];
    SDL_zeroa(defs);
    defs[0].key = "def_null";
    defs[0].desc = "No default";
    defs[0].values[0].value = "auto";
    defs[0].values[1].value = "ntsc";
    defs[0].values[2].value = "pal";
    defs[1].key = "def_bad";
    defs[1].desc = "Mistyped default";
    defs[1].values[0].value = "low";
    defs[1].values[1].value = "high";
    defs[1].default_value = "hihg";
    defs[2].key = "def_free";
    defs[2].desc = "No values";
    struct retro_core_options_v2 opts = { NULL, defs };
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, &opts) == true, "SET_CORE_OPTIONS_V2 accepted");
    struct retro_variable var = { "def_null", NULL };
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VARIABLE, &var);
    SDLTest_AssertCheck(var.value && SDL_strcmp(var.value, "auto") == 0, "A NULL default reads back the first value");
    const SDL_LibretroOption* bad = SDL_Libretro_GetOption(lr, "def_bad");
    SDLTest_AssertCheck(bad && SDL_strcmp(bad->value, "low") == 0 && SDL_strcmp(bad->defaultValue, "low") == 0,
        "An undeclared default falls back to the first value");
    const SDL_LibretroOption* freeform = SDL_Libretro_GetOption(lr, "def_free");
    SDLTest_AssertCheck(freeform && SDL_strcmp(freeform->value, "") == 0, "An option with no values keeps an empty default");
    SDLTest_AssertCheck(SDL_Libretro_SetOptionValue(lr, "def_null", "pal") == true, "Set declared value");
    SDLTest_AssertCheck(SDL_Libretro_ResetOption(lr, "def_null") == true, "ResetOption succeeds");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetOptionValue(lr, "def_null"), "auto") == 0, "Reset uses the first value");
    SDL_Libretro_SetOptionValue(lr, "def_bad", "high");
    SDL_Libretro_ResetAllOptions(lr);
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetOptionValue(lr, "def_bad"), "low") == 0, "Reset all uses the first value");

    // NULL data removes all existing core options, and still reports the call as available.
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, NULL) == true, "SET_CORE_OPTIONS_V2 with NULL data is available");
    SDLTest_AssertCheck(SDL_Libretro_GetOptionCount(lr) == 0, "SET_CORE_OPTIONS_V2 with NULL data removes the options");
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, &opts);
    SDLTest_AssertCheck(SDL_Libretro_GetOptionCount(lr) == 3, "Options registered again");
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CORE_OPTIONS, NULL) == true, "SET_CORE_OPTIONS with NULL data is available");
    SDLTest_AssertCheck(SDL_Libretro_GetOptionCount(lr) == 0, "SET_CORE_OPTIONS with NULL data removes the options");

    SDL_free(big);
    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

/* A core re-registering an option replaces its values, default, and text,
   keeping the current value only while it's still declared. */
/* An option may use every one of its RETRO_NUM_CORE_OPTION_VALUES_MAX value
   slots, leaving no NULL entry to stop at. */
static int SDLCALL test_OptionValuesFull(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    static char names[RETRO_NUM_CORE_OPTION_VALUES_MAX][8];
    static struct retro_core_option_v2_definition defs[3];
    SDL_zeroa(defs);
    defs[0].key = "test_full";
    defs[0].desc = "Full";
    defs[0].default_value = "v0";
    for (int v = 0; v < RETRO_NUM_CORE_OPTION_VALUES_MAX; v++) {
        SDL_snprintf(names[v], sizeof(names[v]), "v%d", v);
        defs[0].values[v].value = names[v];
    }
    // The next definition follows the full values array in memory.
    defs[1].key = "test_after";
    defs[1].desc = "After";
    defs[1].default_value = "x";
    defs[1].values[0].value = "x";
    struct retro_core_options_v2 opts = { NULL, defs };
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, &opts) == true, "SET_CORE_OPTIONS_V2 accepted");

    const SDL_LibretroOption* full = SDL_Libretro_GetOption(lr, "test_full");
    SDLTest_AssertCheck(full && full->valuesCount == RETRO_NUM_CORE_OPTION_VALUES_MAX,
        "A full values array keeps exactly %d values, got %u", RETRO_NUM_CORE_OPTION_VALUES_MAX, full ? full->valuesCount : 0);
    SDLTest_AssertCheck(SDL_Libretro_GetOption(lr, "test_after") != NULL, "The next option still registers");

    // GET_VARIABLE succeeds for an unknown key, clearing the value.
    struct retro_variable var = { "test_no_such_option", "stale" };
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VARIABLE, &var) == true, "GET_VARIABLE succeeds for an unknown key");
    SDLTest_AssertCheck(var.value == NULL, "An unknown key reads back a NULL value");
    var.key = "test_after";
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VARIABLE, &var) == true && var.value && SDL_strcmp(var.value, "x") == 0,
        "A known key reads back its value");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

/* GET_OVERSCAN answers with the frontend's choice to crop overscan. */
static int SDLCALL test_GetOverscan(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    bool overscan = true;
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_OVERSCAN, &overscan) == true && overscan == false,
        "GET_OVERSCAN reports overscan is cropped");
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_OVERSCAN, NULL) == false, "GET_OVERSCAN with NULL data fails");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

/* Simple queries answer as libretro.h specifies for this frontend. */
static int SDLCALL test_EnvironmentQueries(void *arg) {
    (void)arg;
    SDL_Libretro* lr = SDL_Libretro_Create();

    // Software rendering only: the preference is set, and false tells the
    // core no hardware rendering API can be used.
    unsigned preferred = RETRO_HW_CONTEXT_OPENGL;
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER, &preferred) == false,
        "GET_PREFERRED_HW_RENDER reports no hardware rendering");
    SDLTest_AssertCheck(preferred == RETRO_HW_CONTEXT_NONE, "The preferred context is NONE, got %u", preferred);

    // The power state is never UNKNOWN: the call fails instead and leaves
    // the struct alone.
    struct retro_device_power power = { RETRO_POWERSTATE_UNKNOWN, 1234, 77 };
    if (SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_DEVICE_POWER, &power)) {
        SDLTest_AssertCheck(power.state != RETRO_POWERSTATE_UNKNOWN, "A reported power state is known");
        SDLTest_AssertCheck(power.state == RETRO_POWERSTATE_DISCHARGING || power.seconds == RETRO_POWERSTATE_NO_ESTIMATE,
            "The time left is only estimated while discharging");
    }
    else {
        SDLTest_AssertCheck(power.state == RETRO_POWERSTATE_UNKNOWN && power.seconds == 1234 && power.percent == 77,
            "An unknown power state leaves the struct untouched");
    }

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

static void RETRO_CALLCONV test_ProcAddressFunction(void) {}

static retro_proc_address_t RETRO_CALLCONV test_ProcAddressLookup(const char* sym) {
    return SDL_strcmp(sym, "test_proc") == 0 ? test_ProcAddressFunction : NULL;
}

/* SET_PROC_ADDRESS_CALLBACK lets the application look up the core's extension functions. */
static int SDLCALL test_ProcAddress(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    SDLTest_AssertCheck(SDL_Libretro_GetProcAddress(lr, "test_proc") == NULL, "GetProcAddress is NULL without a callback");
    struct retro_get_proc_address_interface iface = { test_ProcAddressLookup };
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_PROC_ADDRESS_CALLBACK, &iface) == true, "SET_PROC_ADDRESS_CALLBACK accepted");
    iface.get_proc_address = NULL;
    SDLTest_AssertCheck(SDL_Libretro_GetProcAddress(lr, "test_proc") == test_ProcAddressFunction, "GetProcAddress finds the core's function");
    SDLTest_AssertCheck(SDL_Libretro_GetProcAddress(lr, "missing") == NULL, "GetProcAddress is NULL for an unknown symbol");
    SDLTest_AssertCheck(SDL_Libretro_GetProcAddress(lr, NULL) == NULL, "GetProcAddress with a NULL symbol is NULL");
    SDLTest_AssertCheck(SDL_Libretro_GetProcAddress(NULL, "test_proc") == NULL, "GetProcAddress(NULL) is NULL");
    SDL_Libretro_UnloadCore(lr);
    SDLTest_AssertCheck(SDL_Libretro_GetProcAddress(lr, "test_proc") == NULL, "Callback cleared on UnloadCore");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

/* Both numbers for SET_SERIALIZATION_QUIRKS record the core's quirks and
   report the frontend's support back. */
static int SDLCALL test_SerializationQuirks(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    uint64_t quirks = RETRO_SERIALIZATION_QUIRK_INCOMPLETE;
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS, &quirks) == true &&
        (quirks & RETRO_SERIALIZATION_QUIRK_FRONT_VARIABLE_SIZE) != 0 && lr->core.serializationQuirks == RETRO_SERIALIZATION_QUIRK_INCOMPLETE,
        "SET_SERIALIZATION_QUIRKS is handled");
    quirks = RETRO_SERIALIZATION_QUIRK_MUST_INITIALIZE;
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS_2, &quirks) == true &&
        (quirks & RETRO_SERIALIZATION_QUIRK_FRONT_VARIABLE_SIZE) != 0 && lr->core.serializationQuirks == RETRO_SERIALIZATION_QUIRK_MUST_INITIALIZE,
        "SET_SERIALIZATION_QUIRKS_2 is handled the same way");
    SDLTest_AssertCheck(SDL_Libretro_GetSerializationQuirks(lr) == RETRO_SERIALIZATION_QUIRK_MUST_INITIALIZE, "GetSerializationQuirks reports the core's quirks");
    SDLTest_AssertCheck(SDL_Libretro_GetSerializationQuirks(NULL) == 0, "GetSerializationQuirks(NULL) is 0");

    // Unknown bits are cleared, and the frontend's own bit isn't kept as a core quirk.
    quirks = RETRO_SERIALIZATION_QUIRK_SINGLE_SESSION | RETRO_SERIALIZATION_QUIRK_FRONT_VARIABLE_SIZE | ((uint64_t)1 << 40);
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS, &quirks) == true &&
        quirks == (RETRO_SERIALIZATION_QUIRK_SINGLE_SESSION | RETRO_SERIALIZATION_QUIRK_FRONT_VARIABLE_SIZE) &&
        SDL_Libretro_GetSerializationQuirks(lr) == RETRO_SERIALIZATION_QUIRK_SINGLE_SESSION,
        "Unknown quirks are cleared");

    // A MUST_INITIALIZE core can't save or load state until it has run a frame.
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame succeeds");
    quirks = RETRO_SERIALIZATION_QUIRK_MUST_INITIALIZE;
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS, &quirks);
    unsigned char state[256];
    SDLTest_AssertCheck(SDL_Libretro_GetStateSize(lr) == 0, "No state size before the first frame");
    SDLTest_AssertCheck(SDL_Libretro_SaveState_IO(lr, SDL_IOFromMem(state, sizeof(state)), true) == false, "SaveState refused before the first frame");
    SDLTest_AssertCheck(SDL_Libretro_LoadState_IO(lr, SDL_IOFromMem(state, 128), true) == false, "LoadState refused before the first frame");
    SDL_Libretro_Update(lr);
    SDLTest_AssertCheck(lr->core.frameRun == true, "A frame ran");
    SDLTest_AssertCheck(SDL_Libretro_GetStateSize(lr) == 128, "State size known after the first frame");
    SDLTest_AssertCheck(SDL_Libretro_SaveState_IO(lr, SDL_IOFromMem(state, sizeof(state)), true) == true, "SaveState works after the first frame");
    SDLTest_AssertCheck(SDL_Libretro_LoadState_IO(lr, SDL_IOFromMem(state, 128), true) == true, "LoadState works after the first frame");
    SDL_Libretro_UnloadGame(lr);
    SDLTest_AssertCheck(lr->core.frameRun == false, "Frame flag cleared on UnloadGame");
    SDL_Libretro_UnloadCore(lr);
    SDLTest_AssertCheck(SDL_Libretro_GetSerializationQuirks(lr) == 0, "Quirks cleared on UnloadCore");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_OptionReregister(void *arg) {
    (void)arg;
    SDL_Libretro* lr = SDL_Libretro_Create();
    bool updated = false;

    struct retro_variable first[] = { { "re_opt", "Re; a|b|c" }, { NULL, NULL } };
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_VARIABLES, first);
    SDLTest_AssertCheck(SDL_Libretro_SetOptionValue(lr, "re_opt", "b") == true, "Set b on the first registration");
    SDLTest_AssertCheck(SDL_Libretro_SetOptionValue(lr, "re_opt", "d") == false, "d isn't declared yet");
    SDL_Libretro_AreOptionsDirty(lr);
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated);

    // New values that still include the current one keep it.
    struct retro_variable second[] = { { "re_opt", "Re New; d|b" }, { NULL, NULL } };
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_VARIABLES, second);
    const SDL_LibretroOption* opt = SDL_Libretro_GetOption(lr, "re_opt");
    SDLTest_AssertCheck(SDL_Libretro_GetOptionCount(lr) == 1, "Re-registration doesn't add an option");
    SDLTest_AssertCheck(opt && SDL_strcmp(opt->desc, "Re New") == 0, "Description updated");
    SDLTest_AssertCheck(opt && SDL_strcmp(opt->defaultValue, "d") == 0, "Default updated");
    SDLTest_AssertCheck(opt && opt->valuesCount == 2, "Values replaced");
    SDLTest_AssertCheck(opt && SDL_strcmp(opt->value, "b") == 0, "Still-valid current value kept");
    SDLTest_AssertCheck(lr->core.optionsDirtyCore == false, "Kept value isn't an update to the core");
    SDLTest_AssertCheck(SDL_Libretro_AreOptionsDirty(lr) == true, "App told to refresh the option");
    SDLTest_AssertCheck(SDL_Libretro_SetOptionValue(lr, "re_opt", "d") == true, "Newly declared value accepted");
    SDLTest_AssertCheck(SDL_Libretro_SetOptionValue(lr, "re_opt", "a") == false, "Dropped value rejected");
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated);

    // A current value that's no longer declared resets to the new default.
    static const struct retro_core_option_v2_definition defs[] = {
        { "re_opt", "Re V2", NULL, "Re info", NULL, "re_cat",
          { {"e", "E"}, {"f", "F"}, {NULL, NULL} }, "f" },
        { NULL, NULL, NULL, NULL, NULL, NULL, {{NULL, NULL}}, NULL },
    };
    static const struct retro_core_options_v2 opts = { NULL, (struct retro_core_option_v2_definition *)defs };
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, (void *)&opts);
    opt = SDL_Libretro_GetOption(lr, "re_opt");
    SDLTest_AssertCheck(opt && SDL_strcmp(opt->value, "f") == 0, "Invalid current value reset to the new default");
    SDLTest_AssertCheck(opt && SDL_strcmp(opt->info, "Re info") == 0, "Info updated");
    SDLTest_AssertCheck(opt && SDL_strcmp(opt->category, "re_cat") == 0, "Category updated");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetOptionValueLabel(lr, "re_opt"), "F") == 0, "Value labels updated");
    updated = false;
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated);
    SDLTest_AssertCheck(updated == true, "Core told the value changed");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

/* A core re-registering a category replaces its text. */
static int SDLCALL test_CategoryReregister(void *arg) {
    (void)arg;
    SDL_Libretro* lr = SDL_Libretro_Create();

    static struct retro_core_option_v2_category firstCats[] = {
        { "re_cat", "Old Category", "Old info" },
        { NULL, NULL, NULL },
    };
    static struct retro_core_option_v2_category secondCats[] = {
        { "re_cat", "New Category", "New info" },
        { NULL, NULL, NULL },
    };
    static struct retro_core_option_v2_definition defs[] = {
        { "re_cat_opt", "Opt", NULL, "Info", NULL, "re_cat",
          { {"a", NULL}, {"b", NULL}, {NULL, NULL} }, "a" },
        { NULL, NULL, NULL, NULL, NULL, NULL, {{NULL, NULL}}, NULL },
    };
    static struct retro_core_option_v2_definition noDefs[] = {
        { NULL, NULL, NULL, NULL, NULL, NULL, {{NULL, NULL}}, NULL },
    };
    struct retro_core_options_v2 first = { firstCats, defs };
    struct retro_core_options_v2 second = { secondCats, noDefs };
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, &first);
    SDLTest_AssertCheck(SDL_Libretro_GetCategoryCount(lr) == 1, "Category registered");
    SDL_Libretro_AreOptionsDirty(lr);
    bool updated = false;
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated);

    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, &second);
    const SDL_LibretroCategory* cat = SDL_Libretro_GetCategory(lr, "re_cat");
    SDLTest_AssertCheck(SDL_Libretro_GetCategoryCount(lr) == 1, "Re-registration doesn't add a category");
    SDLTest_AssertCheck(cat && SDL_strcmp(cat->desc, "New Category") == 0, "Category description updated");
    SDLTest_AssertCheck(cat && SDL_strcmp(cat->info, "New info") == 0, "Category info updated");
    SDLTest_AssertCheck(lr->core.optionsDirtyCore == false, "Category text isn't an update to the core");
    SDLTest_AssertCheck(SDL_Libretro_AreOptionsDirty(lr) == true, "App told to refresh the category");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

/* Each new option set replaces the last: dropped options and categories go,
 * while options that remain keep their current value. */
static int SDLCALL test_OptionSetReplaced(void *arg) {
    (void)arg;
    SDL_Libretro* lr = SDL_Libretro_Create();

    static struct retro_core_option_v2_category firstCats[] = {
        { "set_cat", "Set Category", "Dropped with the first set" },
        { NULL, NULL, NULL },
    };
    static struct retro_core_option_v2_definition firstDefs[] = {
        { "set_a", "A", NULL, NULL, NULL, "set_cat",
          { {"a1", NULL}, {"a2", NULL}, {NULL, NULL} }, "a1" },
        { "set_b", "B", NULL, NULL, NULL, NULL,
          { {"b1", NULL}, {"b2", NULL}, {NULL, NULL} }, "b1" },
        { NULL, NULL, NULL, NULL, NULL, NULL, {{NULL, NULL}}, NULL },
    };
    static struct retro_core_option_v2_definition secondDefs[] = {
        { "set_b", "B", NULL, NULL, NULL, NULL,
          { {"b1", NULL}, {"b2", NULL}, {NULL, NULL} }, "b1" },
        { "set_c", "C", NULL, NULL, NULL, NULL,
          { {"c1", NULL}, {"c2", NULL}, {NULL, NULL} }, "c1" },
        { NULL, NULL, NULL, NULL, NULL, NULL, {{NULL, NULL}}, NULL },
    };
    struct retro_core_options_v2 first = { firstCats, firstDefs };
    struct retro_core_options_v2 second = { NULL, secondDefs };
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, &first);
    SDLTest_AssertCheck(SDL_Libretro_GetOptionCount(lr) == 2, "First set registered");
    SDLTest_AssertCheck(SDL_Libretro_SetOptionValue(lr, "set_b", "b2") == true, "Set B to a non-default value");
    SDL_Libretro_AreOptionsDirty(lr);
    bool updated = false;
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated);

    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, &second);
    SDLTest_AssertCheck(SDL_Libretro_GetOptionCount(lr) == 2, "Second set replaces the first");
    SDLTest_AssertCheck(SDL_Libretro_GetOption(lr, "set_a") == NULL, "Dropped option removed");
    SDLTest_AssertCheck(SDL_Libretro_GetCategoryCount(lr) == 0, "Dropped category removed");
    const char* c = SDL_Libretro_GetOptionValue(lr, "set_c");
    SDLTest_AssertCheck(c && SDL_strcmp(c, "c1") == 0, "New option registered with its default");
    const char* b = SDL_Libretro_GetOptionValue(lr, "set_b");
    SDLTest_AssertCheck(b && SDL_strcmp(b, "b2") == 0, "Remaining option keeps its value");
    SDLTest_AssertCheck(lr->core.optionsDirtyCore == false, "Kept value isn't an update to the core");
    SDLTest_AssertCheck(SDL_Libretro_AreOptionsDirty(lr) == true, "App told to refresh the options");

    // The legacy variables replace the set too.
    struct retro_variable vars[] = { { "set_c", "C; c2|c1" }, { NULL, NULL } };
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_VARIABLES, vars);
    SDLTest_AssertCheck(SDL_Libretro_GetOptionCount(lr) == 1, "SET_VARIABLES replaces the set");
    c = SDL_Libretro_GetOptionValue(lr, "set_c");
    SDLTest_AssertCheck(c && SDL_strcmp(c, "c1") == 0, "Remaining variable keeps its value over the new default");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

/* Language detection, the SetLanguage override, and the *_INTL core option merges. */
static int SDLCALL test_Language(void *arg) {
    SDL_Libretro* lr = SDL_Libretro_Create();

    // Locale mapping.
    SDLTest_AssertCheck(SDL_Libretro_LanguageFromLocale(NULL, NULL) == RETRO_LANGUAGE_ENGLISH, "NULL locale is English");
    SDLTest_AssertCheck(SDL_Libretro_LanguageFromLocale("xx", NULL) == RETRO_LANGUAGE_ENGLISH, "Unknown locale is English");
    SDLTest_AssertCheck(SDL_Libretro_LanguageFromLocale("en", "US") == RETRO_LANGUAGE_ENGLISH, "en_US is English");
    SDLTest_AssertCheck(SDL_Libretro_LanguageFromLocale("en", "GB") == RETRO_LANGUAGE_BRITISH_ENGLISH, "en_GB is British English");
    SDLTest_AssertCheck(SDL_Libretro_LanguageFromLocale("ja", "JP") == RETRO_LANGUAGE_JAPANESE, "ja is Japanese");
    SDLTest_AssertCheck(SDL_Libretro_LanguageFromLocale("FR", NULL) == RETRO_LANGUAGE_FRENCH, "Language codes are case-insensitive");
    SDLTest_AssertCheck(SDL_Libretro_LanguageFromLocale("pt", "BR") == RETRO_LANGUAGE_PORTUGUESE_BRAZIL, "pt_BR is Brazilian Portuguese");
    SDLTest_AssertCheck(SDL_Libretro_LanguageFromLocale("pt", "PT") == RETRO_LANGUAGE_PORTUGUESE_PORTUGAL, "pt_PT is European Portuguese");
    SDLTest_AssertCheck(SDL_Libretro_LanguageFromLocale("zh", "TW") == RETRO_LANGUAGE_CHINESE_TRADITIONAL, "zh_TW is Traditional Chinese");
    SDLTest_AssertCheck(SDL_Libretro_LanguageFromLocale("zh", "HK") == RETRO_LANGUAGE_CHINESE_TRADITIONAL, "zh_HK is Traditional Chinese");
    SDLTest_AssertCheck(SDL_Libretro_LanguageFromLocale("zh", "CN") == RETRO_LANGUAGE_CHINESE_SIMPLIFIED, "zh_CN is Simplified Chinese");
    SDLTest_AssertCheck(SDL_Libretro_LanguageFromLocale("ca", "ES") == RETRO_LANGUAGE_CATALAN, "ca is Catalan");
    SDLTest_AssertCheck(SDL_Libretro_LanguageFromLocale("ca", "ES-valencia") == RETRO_LANGUAGE_CATALAN_VALENCIA, "ca-ES-valencia is Valencian");
    SDLTest_AssertCheck(SDL_Libretro_LanguageFromLocale("nb", "NO") == RETRO_LANGUAGE_NORWEGIAN, "nb is Norwegian");
    SDLTest_AssertCheck(SDL_Libretro_LanguageFromLocale("ast", NULL) == RETRO_LANGUAGE_ASTURIAN, "ast is Asturian");
    SDLTest_AssertCheck(SDL_Libretro_LanguageFromLocale("th", NULL) == RETRO_LANGUAGE_THAI, "th is Thai");

    // Default is the detected language; the override wins until reset.
    int detected = SDL_Libretro_DetectLanguage();
    SDLTest_AssertCheck(SDL_Libretro_GetLanguage(lr) == detected, "Language defaults to the detected one");
    SDLTest_AssertCheck(SDL_Libretro_GetLanguage(NULL) == RETRO_LANGUAGE_ENGLISH, "GetLanguage(NULL) is English");
    SDL_Libretro_SetLanguage(NULL, RETRO_LANGUAGE_FRENCH);

    unsigned language = 0xFFFF;
    SDL_Libretro_SetLanguage(lr, RETRO_LANGUAGE_JAPANESE);
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_LANGUAGE, &language), "GET_LANGUAGE succeeds");
    SDLTest_AssertCheck(language == RETRO_LANGUAGE_JAPANESE, "GET_LANGUAGE reports the override, got %u", language);
    SDL_Libretro_SetLanguage(lr, RETRO_LANGUAGE_LAST);
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_LANGUAGE, &language);
    SDLTest_AssertCheck(language == (unsigned)detected, "RETRO_LANGUAGE_LAST resets to the detected language");
    SDL_Libretro_SetLanguage(lr, RETRO_LANGUAGE_GERMAN);
    SDL_Libretro_SetLanguage(lr, -1);
    SDLTest_AssertCheck(SDL_Libretro_GetLanguage(lr) == detected, "-1 resets to the detected language");

    // SET_CORE_OPTIONS_V2_INTL: local text overrides us, missing/NULL entries fall back, defaults come from us.
    static struct retro_core_option_v2_category usCats[] = {
        { "cat", "Category", "Category info" },
        { NULL, NULL, NULL },
    };
    static struct retro_core_option_v2_definition usDefs[] = {
        { "intl_a", "Option A", NULL, "Info A", NULL, "cat",
          { {"on", "On"}, {"off", "Off"}, {NULL, NULL} }, "on" },
        { "intl_b", "Option B", NULL, "Info B", NULL, NULL,
          { {"yes", NULL}, {"no", NULL}, {NULL, NULL} }, "yes" },
        { NULL, NULL, NULL, NULL, NULL, NULL, {{NULL, NULL}}, NULL },
    };
    static struct retro_core_option_v2_category localCats[] = {
        { "cat", "Categorie", NULL },
        { NULL, NULL, NULL },
    };
    static struct retro_core_option_v2_definition localDefs[] = {
        { "intl_a", "Option A (fr)", NULL, NULL, NULL, NULL,
          { {"off", "Desactive"}, {NULL, NULL} }, "off" },
        { NULL, NULL, NULL, NULL, NULL, NULL, {{NULL, NULL}}, NULL },
    };
    struct retro_core_options_v2 usOpts = { usCats, usDefs };
    struct retro_core_options_v2 localOpts = { localCats, localDefs };
    struct retro_core_options_v2_intl intl = { &usOpts, &localOpts };
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL, &intl), "SET_CORE_OPTIONS_V2_INTL succeeds");
    const SDL_LibretroOption* a = SDL_Libretro_GetOption(lr, "intl_a");
    SDLTest_AssertCheck(a && SDL_strcmp(a->desc, "Option A (fr)") == 0, "Local desc overrides us");
    SDLTest_AssertCheck(a && SDL_strcmp(a->info, "Info A") == 0, "NULL local info falls back to us");
    SDLTest_AssertCheck(a && SDL_strcmp(a->defaultValue, "on") == 0, "Default comes from us");
    SDLTest_AssertCheck(a && a->valuesCount == 2 && SDL_strcmp(a->values[0].label, "On") == 0, "Untranslated value label falls back to us");
    SDLTest_AssertCheck(a && a->valuesCount == 2 && SDL_strcmp(a->values[1].label, "Desactive") == 0, "Local value label overrides us");
    SDLTest_AssertCheck(a && SDL_strcmp(a->category, "cat") == 0, "Category membership comes from us");
    const SDL_LibretroOption* b = SDL_Libretro_GetOption(lr, "intl_b");
    SDLTest_AssertCheck(b && SDL_strcmp(b->desc, "Option B") == 0, "Option missing from local keeps us text");
    const SDL_LibretroCategory* cat = SDL_Libretro_GetCategory(lr, "cat");
    SDLTest_AssertCheck(cat && SDL_strcmp(cat->desc, "Categorie") == 0, "Local category desc overrides us");
    SDLTest_AssertCheck(cat && SDL_strcmp(cat->info, "Category info") == 0, "NULL local category info falls back to us");

    // SET_CORE_OPTIONS_INTL (v1) merges the same way.
    static struct retro_core_option_definition usV1[] = {
        { "intl_v1", "V1 Option", "V1 Info", { {"1", "One"}, {"2", "Two"}, {NULL, NULL} }, "2" },
        { "intl_v1b", "V1 Other", NULL, { {"x", NULL}, {NULL, NULL} }, "x" },
        { NULL, NULL, NULL, {{NULL, NULL}}, NULL },
    };
    static struct retro_core_option_definition localV1[] = {
        { "intl_v1", "Option V1", NULL, { {"1", "Un"}, {NULL, NULL} }, NULL },
        { NULL, NULL, NULL, {{NULL, NULL}}, NULL },
    };
    struct retro_core_options_intl intlV1 = { usV1, localV1 };
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL, &intlV1), "SET_CORE_OPTIONS_INTL succeeds");
    const SDL_LibretroOption* v1 = SDL_Libretro_GetOption(lr, "intl_v1");
    SDLTest_AssertCheck(v1 && SDL_strcmp(v1->desc, "Option V1") == 0, "v1 local desc overrides us");
    SDLTest_AssertCheck(v1 && SDL_strcmp(v1->info, "V1 Info") == 0, "v1 NULL local info falls back to us");
    SDLTest_AssertCheck(v1 && SDL_strcmp(v1->defaultValue, "2") == 0, "v1 default comes from us");
    SDLTest_AssertCheck(v1 && v1->valuesCount == 2 && SDL_strcmp(v1->values[0].label, "Un") == 0 && SDL_strcmp(v1->values[1].label, "Two") == 0,
        "v1 value labels merge per value");
    const SDL_LibretroOption* v1b = SDL_Libretro_GetOption(lr, "intl_v1b");
    SDLTest_AssertCheck(v1b && SDL_strcmp(v1b->desc, "V1 Other") == 0, "v1 option missing from local keeps us text");

    // A NULL local set uses us as-is.
    static struct retro_core_option_definition usOnly[] = {
        { "intl_us_only", "US Only", NULL, { {"a", NULL}, {NULL, NULL} }, "a" },
        { NULL, NULL, NULL, {{NULL, NULL}}, NULL },
    };
    struct retro_core_options_intl intlUs = { usOnly, NULL };
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL, &intlUs), "SET_CORE_OPTIONS_INTL with NULL local succeeds");
    const SDL_LibretroOption* usOpt = SDL_Libretro_GetOption(lr, "intl_us_only");
    SDLTest_AssertCheck(usOpt && SDL_strcmp(usOpt->desc, "US Only") == 0, "NULL local uses us text");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

/* Exercises the perf interface directly through a bare active context. */
static int SDLCALL test_PerfInterface(void *arg) {
    SDL_Libretro* lr = SDL_Libretro_Create();

    struct retro_perf_callback perf = {0};
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_PERF_INTERFACE, &perf), "GET_PERF_INTERFACE succeeds");
    SDLTest_AssertCheck(perf.get_cpu_features != NULL, "get_cpu_features provided");

    // CPU features mirror SDL's queries.
    if (perf.get_cpu_features) {
        uint64_t features = perf.get_cpu_features();
        SDLTest_AssertCheck(!SDL_HasNEON() || (features & RETRO_SIMD_NEON), "NEON reported when SDL_HasNEON()");
        SDLTest_AssertCheck(!SDL_HasSSE2() || (features & RETRO_SIMD_SSE2), "SSE2 reported when SDL_HasSSE2()");
        SDLTest_AssertCheck(!SDL_HasMMX() || (features & RETRO_SIMD_MMX), "MMX reported when SDL_HasMMX()");
        SDLTest_AssertCheck(!SDL_HasAltiVec() || (features & RETRO_SIMD_VMX), "VMX reported when SDL_HasAltiVec()");
        SDLTest_AssertCheck(!SDL_HasAVX512F() || (features & RETRO_SIMD_AVX512), "AVX512 reported when SDL_HasAVX512F()");
        SDLTest_AssertCheck(SDL_HasNEON() || !(features & RETRO_SIMD_NEON), "NEON not reported without SDL_HasNEON()");
#if defined(__aarch64__) || defined(_M_ARM64)
        // NEON is mandatory on AArch64.
        SDLTest_AssertCheck((features & RETRO_SIMD_NEON) && (features & RETRO_SIMD_ASIMD), "AArch64 reports NEON and ASIMD");
#endif
    }

    // perf_start counts calls and perf_stop accumulates the elapsed ticks.
    SDLTest_AssertCheck(perf.perf_register && perf.perf_start && perf.perf_stop && perf.perf_log, "Perf counter functions provided");
    if (perf.perf_register && perf.perf_start && perf.perf_stop && perf.perf_log) {
        struct retro_perf_counter counter = {0};
        counter.ident = "test_counter";
        perf.perf_register(&counter);
        SDLTest_AssertCheck(counter.registered, "Counter registered");
        for (int i = 0; i < 3; i++) {
            perf.perf_start(&counter);
            perf.perf_stop(&counter);
        }
        SDLTest_AssertCheck(counter.call_cnt == 3, "perf_start counted 3 calls, got %llu", (unsigned long long)counter.call_cnt);
        perf.perf_start(NULL);
        perf.perf_stop(NULL);
        perf.perf_log();

        // A counter that doesn't fit in the registry is still marked
        // registered, so the core doesn't register it again on every call.
        static struct retro_perf_counter extra[SDL_arraysize(lr->core.perfCounters) + 1];
        SDL_memset(extra, 0, sizeof(extra));
        for (size_t i = 0; i < SDL_arraysize(extra); i++) {
            extra[i].ident = "extra";
            perf.perf_register(&extra[i]);
        }
        SDLTest_AssertCheck(extra[SDL_arraysize(extra) - 1].registered, "A dropped counter is marked registered");
    }

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

static int SDLCALL test_Rewind(void *arg) {
    SDL_Libretro* lr = SDL_Libretro_Create();

    // Memory budget: a fresh context carries the default, and an explicit 0
    // (unbounded) must survive enabling rather than being reset to the default.
    SDLTest_AssertCheck(SDL_Libretro_GetRewindMemoryLimit(lr) > 0, "Fresh context has a default rewind budget");
    SDL_Libretro_SetRewindMemoryLimit(lr, 0);
    SDLTest_AssertCheck(SDL_Libretro_SetRewindEnabled(lr, true, 600, 2) == true, "Enable rewind (unbounded budget)");
    SDLTest_AssertCheck(SDL_Libretro_GetRewindMemoryLimit(lr) == 0, "Explicit unbounded budget survives enabling");
    SDL_Libretro_SetRewindEnabled(lr, false, 0, 0);

    SDLTest_AssertCheck(SDL_Libretro_SetRewindEnabled(lr, true, 600, 2) == true, "Enable rewind before core load");
    SDLTest_AssertCheck(lr->rewindEnabled == true, "Rewind enabled flag set");
    SDLTest_AssertCheck(lr->rewindCapacity == 600, "Rewind capacity stored");
    SDLTest_AssertCheck(lr->rewindCaptureInterval == 2, "Rewind capture interval stored");
    SDLTest_AssertCheck(lr->rewindReference == NULL, "Buffer not allocated without core");
    SDLTest_AssertCheck(SDL_Libretro_GetRewindRemaining(lr) == 0.0, "No rewind time without a core");

    SDLTest_AssertCheck(SDL_Libretro_SetRewindEnabled(lr, false, 0, 0) == true, "Disable rewind");
    SDLTest_AssertCheck(lr->rewindEnabled == false, "Rewind disabled");
    SDLTest_AssertCheck(SDL_Libretro_GetRewindMemoryUsage(lr) == 0, "No rewind memory while disabled");

    SDLTest_AssertCheck(SDL_Libretro_SetRewindEnabled(NULL, true, 100, 1) == false, "SetRewindEnabled(NULL) false");

    // Negative speed only accepted when there's a rewind buffer to step back through.
    SDL_Libretro_SetSpeed(lr, -1.0f);
    SDLTest_AssertCheck(lr->core.speed == 0.0f, "Negative speed clamped without rewind");
    SDL_Libretro_SetRewindEnabled(lr, true, 100, 1);
    SDL_Libretro_SetSpeed(lr, -1.0f);
    SDLTest_AssertCheck(lr->core.speed == 0.0f, "Negative speed clamped until a game is loaded");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

// Rewind

/**
 * Minimal stub core: serialize/unserialize just copy a small "RAM"
 * buffer, so the rewind capture/step path can run without loading
 * a real core.
 */
static unsigned char g_rewindState[32];

static void rewind_stub_run(void) {
    // Nothing.
}

static bool g_rewindStubReady = true;

static size_t rewind_stub_size(void) {
    // Like RETRO_SERIALIZATION_QUIRK_MUST_INITIALIZE cores, no size until ready.
    return g_rewindStubReady ? sizeof(g_rewindState) : 0;
}

static size_t rewind_stub_grown_size(void) {
    // Like RETRO_SERIALIZATION_QUIRK_CORE_VARIABLE_SIZE cores, a size that changed.
    return sizeof(g_rewindState) + 8;
}

static bool rewind_stub_serialize(void* data, size_t size) {
    if (size < sizeof(g_rewindState)) return false;
    SDL_memcpy(data, g_rewindState, sizeof(g_rewindState));
    return true;
}

static bool rewind_stub_unserialize(const void* data, size_t size) {
    if (size < sizeof(g_rewindState)) return false;
    SDL_memcpy(g_rewindState, data, sizeof(g_rewindState));
    return true;
}

static int SDLCALL test_RewindBuffer(void *arg) {
#ifdef SDL_LIBRETRO_ENABLE_REWIND_DELTA
    // Codec: encoding then decoding a delta reconstructs the older state.
    // (Full-state mode has no codec; the end-to-end checks below cover it.)
    unsigned char older[32], newer[32], work[32], enc[64];
    SDL_memset(older, 0xA5, sizeof(older));
    SDL_memcpy(newer, older, sizeof(newer));
    newer[0] = 0x00; newer[31] = 0xFF; // differ at both ends
    size_t encSize = SDL_Libretro_RewindEncodeDelta(newer, older, sizeof(newer), enc, sizeof(enc));
    SDL_memcpy(work, newer, sizeof(work));
    bool decoded = SDL_Libretro_RewindDecodeDelta(enc, encSize, work, sizeof(work));
    SDLTest_AssertCheck(decoded && SDL_memcmp(work, older, sizeof(work)) == 0,
        "Codec delta round-trip reconstructs the previous state");

    // Worst case: every byte differs over a buffer that spans several 128-byte
    // literal chunks. SDL_Libretro_RewindMaxEncodedSize must bound the output so
    // the capture path's single-pass encode never overflows its scratch (a
    // too-small buffer makes the encoder return 0 and silently drop the frame).
    {
        unsigned char wOld[300], wNew[300], wWork[300];
        SDL_memset(wOld, 0x00, sizeof(wOld));
        SDL_memset(wNew, 0xFF, sizeof(wNew)); // all bytes differ
        size_t cap = SDL_Libretro_RewindMaxEncodedSize(sizeof(wNew));
        unsigned char* wEnc = (unsigned char*)SDL_malloc(cap);
        size_t wEncSize = SDL_Libretro_RewindEncodeDelta(wNew, wOld, sizeof(wNew), wEnc, cap);
        SDLTest_AssertCheck(wEncSize > 0, "Worst-case delta fits the bounded scratch (got %zu of %zu)", wEncSize, cap);
        SDL_memcpy(wWork, wNew, sizeof(wWork));
        bool wDecoded = SDL_Libretro_RewindDecodeDelta(wEnc, wEncSize, wWork, sizeof(wWork));
        SDLTest_AssertCheck(wDecoded && SDL_memcmp(wWork, wOld, sizeof(wWork)) == 0,
            "Worst-case delta round-trips after a single-pass encode");
        SDL_free(wEnc);
    }
#endif /* SDL_LIBRETRO_ENABLE_REWIND_DELTA */

    // End-to-end: capture a few states through a stub core, then rewind.
    SDL_Libretro* lr = SDL_Libretro_Create();
    // Give the context a fake module handle so SDL_Libretro_IsCoreReady() is true
    // for the stub core below (cleared before Destroy so teardown is skipped).
    lr->core.symbols.handle = (SDL_SharedObject*)lr;
    lr->core.gameLoaded = true;
    lr->core.fps = 60.0;
    lr->core.symbols.retro_run = rewind_stub_run;
    lr->core.symbols.retro_serialize_size = rewind_stub_size;
    lr->core.symbols.retro_serialize = rewind_stub_serialize;
    lr->core.symbols.retro_unserialize = rewind_stub_unserialize;

    SDLTest_AssertCheck(SDL_Libretro_SetRewindEnabled(lr, true, 16, 1) == true, "Enable rewind with stub core");

    // State k is all-bytes==k. First capture only seeds the reference.
    for (int k = 0; k < 4; k++) {
        SDL_memset(g_rewindState, (unsigned char)k, sizeof(g_rewindState));
        SDL_Libretro_RewindCapture(lr);
    }
    SDLTest_AssertCheck(lr->rewindCount == 3, "Three deltas captured");
    // Three captures one frame apart at 60fps.
    SDLTest_AssertCheck(SDL_fabs(SDL_Libretro_GetRewindRemaining(lr) - 3.0 / 60.0) < 0.0001,
        "GetRewindRemaining is 3 frames, got %f", SDL_Libretro_GetRewindRemaining(lr));
    size_t fixedUsage = 2 * sizeof(g_rewindState) + 16 * sizeof(SDL_LibretroRewindDelta);
    size_t fullUsage = SDL_Libretro_GetRewindMemoryUsage(lr);
    SDLTest_AssertCheck(fullUsage > fixedUsage, "GetRewindMemoryUsage counts the history, got %zu", fullUsage);

    SDL_Libretro_RewindStep(lr);
    SDLTest_AssertCheck(g_rewindState[0] == 2, "Step back restores the previous state");
    SDL_Libretro_RewindStep(lr);
    SDLTest_AssertCheck(g_rewindState[0] == 1, "Step back again restores the earlier state");
    SDLTest_AssertCheck(SDL_fabs(SDL_Libretro_GetRewindRemaining(lr) - 1.0 / 60.0) < 0.0001,
        "GetRewindRemaining shrinks as it steps back");

    SDL_Libretro_ClearRewind(lr);
    SDLTest_AssertCheck(lr->rewindCount == 0, "ClearRewind empties the buffer");
    SDLTest_AssertCheck(SDL_Libretro_GetRewindRemaining(lr) == 0.0, "No rewind time once cleared");
    size_t clearedUsage = SDL_Libretro_GetRewindMemoryUsage(lr);
    SDLTest_AssertCheck(clearedUsage >= fixedUsage && clearedUsage < fullUsage, "Clearing drops the history but keeps the fixed buffers");

    // Duration-based budget: 1s at 60fps, interval 1, 32-byte state = 60 snapshots.
    SDLTest_AssertCheck(SDL_Libretro_SetRewindMemoryDuration(lr, 1.0) == true, "Set rewind budget by duration");
    SDLTest_AssertCheck(SDL_Libretro_GetRewindMemoryLimit(lr) == (size_t)60 * sizeof(g_rewindState), "Duration budget equals snapshots * state size");
    SDLTest_AssertCheck(SDL_Libretro_SetRewindMemoryDuration(lr, 0.0) == false, "Non-positive duration rejected");
    SDLTest_AssertCheck(SDL_Libretro_SetRewindMemoryDuration(NULL, 1.0) == false, "NULL context rejected");

    // With a buffer, negative speed rewinds; disabling rewind mid-rewind resumes play.
    SDL_Libretro_SetSpeed(lr, -1.0f);
    SDLTest_AssertCheck(lr->core.speed == -1.0f, "Negative speed accepted with a rewind buffer");
    SDL_Libretro_SetRewindEnabled(lr, false, 0, 0);
    SDLTest_AssertCheck(lr->core.speed == 1.0f, "Disabling rewind mid-rewind resumes normal speed");

    // A serialize size change whose reallocation fails turns rewind off,
    // rather than retrying the allocation on every capture.
    SDLTest_AssertCheck(SDL_Libretro_SetRewindEnabled(lr, true, 16, 1) == true, "Enable rewind before a size change");
    lr->core.symbols.retro_serialize_size = rewind_stub_grown_size;
    test_FailNthAllocation(1);
    SDL_Libretro_RewindCapture(lr);
    test_RestoreAllocations();
    SDLTest_AssertCheck(SDL_Libretro_GetRewindEnabled(lr) == false && lr->rewindReference == NULL, "A failed resize disables rewind");
    lr->core.symbols.retro_serialize_size = rewind_stub_size;

    // A size change that can be allocated resizes the buffer and keeps recording.
    SDLTest_AssertCheck(SDL_Libretro_SetRewindEnabled(lr, true, 16, 1) == true, "Rewind enables again after a failed resize");
    lr->core.symbols.retro_serialize_size = rewind_stub_grown_size;
    SDL_Libretro_RewindCapture(lr);
    SDLTest_AssertCheck(SDL_Libretro_GetRewindEnabled(lr) == true && lr->rewindSlotSize == sizeof(g_rewindState) + 8, "A resize that succeeds keeps rewind enabled");
    lr->core.symbols.retro_serialize_size = rewind_stub_size;
    SDL_Libretro_SetRewindEnabled(lr, false, 0, 0);

    // A core with no state size yet keeps rewind enabled, and gets its buffer
    // on the first capture once it reports one.
    SDL_Libretro_SetRewindMemoryLimit(lr, 0);
    g_rewindStubReady = false;
    SDLTest_AssertCheck(SDL_Libretro_SetRewindEnabled(lr, true, 16, 1) == false, "Enabling reports the missing state size");
    SDLTest_AssertCheck(SDL_Libretro_GetRewindEnabled(lr) == true, "Rewind stays enabled without a state size");
    SDLTest_AssertCheck(lr->rewindReference == NULL, "No buffer without a state size");
    SDL_Libretro_RewindCapture(lr);
    SDLTest_AssertCheck(lr->rewindReference == NULL, "Capture waits for a state size");
    g_rewindStubReady = true;
    SDL_Libretro_RewindCapture(lr);
    SDL_Libretro_RewindCapture(lr);
    SDLTest_AssertCheck(lr->rewindReference != NULL && lr->rewindCount == 1, "Capture allocates once the core reports a size");

    SDL_Libretro_SetRewindEnabled(lr, false, 0, 0);
    lr->core.symbols.handle = NULL; /* let Destroy skip core teardown (stub has no real module/symbols) */
    lr->core.gameLoaded = false;
    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

/* Rewind settings round-trip through the config file, and loading a config
   doesn't discard a snapshot count or interval the app already set. */
static int SDLCALL test_RewindConfig(void *arg) {
    (void)arg;
    const char* cfg = "rewind_test.cfg";
    SDL_RemovePath(cfg);

    // Enabled with custom settings.
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_InitConfigFile(lr, cfg);
    SDL_Libretro_SetRewindEnabled(lr, true, 600, 3);
    SDL_Libretro_Destroy(lr);

    lr = SDL_Libretro_Create();
    SDL_Libretro_InitConfigFile(lr, cfg);
    SDLTest_AssertCheck(SDL_Libretro_GetRewindEnabled(lr) == true, "Rewind enabled persists");
    SDLTest_AssertCheck(lr->rewindCapacity == 600, "Rewind frames persist");
    SDLTest_AssertCheck(lr->rewindCaptureInterval == 3, "Rewind interval persists");

    // Disabled settings are kept too, ready for re-enabling.
    SDL_Libretro_SetRewindEnabled(lr, true, 120, 2);
    SDL_Libretro_SetRewindEnabled(lr, false, lr->rewindCapacity, lr->rewindCaptureInterval);
    SDL_Libretro_Destroy(lr);

    lr = SDL_Libretro_Create();
    SDL_Libretro_InitConfigFile(lr, cfg);
    SDLTest_AssertCheck(SDL_Libretro_GetRewindEnabled(lr) == false, "Rewind disabled persists");
    SDLTest_AssertCheck(lr->rewindCapacity == 120, "Rewind frames persist while disabled");
    SDLTest_AssertCheck(lr->rewindCaptureInterval == 2, "Rewind interval persists while disabled");
    SDL_Libretro_Destroy(lr);

    // A config with only the enabled flag keeps what the app set.
    const char* text = "rewindenabled=true\n";
    SDLTest_AssertCheck(SDL_SaveFile(cfg, text, SDL_strlen(text)), "Write the config file");
    lr = SDL_Libretro_Create();
    SDL_Libretro_SetRewindEnabled(lr, true, 900, 4);
    SDL_Libretro_InitConfigFile(lr, cfg);
    SDLTest_AssertCheck(SDL_Libretro_GetRewindEnabled(lr) == true, "Rewind enabled from the config");
    SDLTest_AssertCheck(lr->rewindCapacity == 900, "App-set rewind frames kept");
    SDLTest_AssertCheck(lr->rewindCaptureInterval == 4, "App-set rewind interval kept");
    SDL_Libretro_Destroy(lr);

    SDL_RemovePath(cfg);
    return TEST_COMPLETED;
}

static int SDLCALL test_OptionVisibility(void *arg) {
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    // test_core registers test_option_a (visible) and test_option_b (hidden), both
    // under test_category. Both carry desc_categorized; info_categorized is unset.
    SDLTest_AssertCheck(SDL_Libretro_GetOptionCount(lr) == 2, "Two options registered by test_core");

    const SDL_LibretroOption* a = SDL_Libretro_GetOption(lr, "test_option_a");
    SDLTest_AssertCheck(a != NULL, "GetOption(test_option_a) non-NULL");
    SDLTest_AssertCheck(a && a->visible == true, "Option A visible");
    SDLTest_AssertCheck(a && SDL_strcmp(a->desc, "Option A Category") == 0, "Option A desc uses desc_categorized");
    SDLTest_AssertCheck(a && SDL_strcmp(a->info, "First test option") == 0, "Option A info falls back to info");
    SDLTest_AssertCheck(a && SDL_strcmp(a->value, "on") == 0, "Option A default value on");
    SDLTest_AssertCheck(a && SDL_strcmp(a->category, "test_category") == 0, "Option A category");
    SDLTest_AssertCheck(a && a->valuesCount == 2, "Option A has 2 values");

    const SDL_LibretroOption* b = SDL_Libretro_GetOption(lr, "test_option_b");
    SDLTest_AssertCheck(b && b->visible == false, "Option B hidden via SET_CORE_OPTIONS_DISPLAY");
    SDLTest_AssertCheck(SDL_Libretro_AreOptionsDirty(lr) == true, "optionsDirty set after display change");
    SDLTest_AssertCheck(lr->core.optionsDirtyCore == false, "Display change doesn't flag GET_VARIABLE_UPDATE");

    // Toggling visibility again must not make GET_VARIABLE_UPDATE report true.
    struct retro_core_option_display showB = {"test_option_b", true};
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &showB), "SET_CORE_OPTIONS_DISPLAY accepted");
    bool displayUpdated = true;
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &displayUpdated);
    SDLTest_AssertCheck(displayUpdated == false, "GET_VARIABLE_UPDATE false after display change");
    SDLTest_AssertCheck(b && b->visible == true, "Option B shown again");
    SDLTest_AssertCheck(SDL_Libretro_AreOptionsDirty(lr) == true, "App dirty after second display change");

    SDLTest_AssertCheck(SDL_Libretro_GetOptionByIndex(lr, 0) == a, "GetOptionByIndex(0) == GetOption(test_option_a)");
    SDLTest_AssertCheck(SDL_Libretro_GetOption(lr, "nope") == NULL, "Unknown option NULL");
    SDLTest_AssertCheck(SDL_Libretro_GetOptionByIndex(lr, 5) == NULL, "GetOptionByIndex out-of-range NULL");
    SDLTest_AssertCheck(SDL_Libretro_GetOption(NULL, "test_option_a") == NULL, "GetOption(NULL lr) NULL");

    // Values are part of the option (test_option_a has on|off, no per-value labels).
    SDLTest_AssertCheck(a && SDL_strcmp(a->values[0].value, "on") == 0, "Value 0 is on");
    SDLTest_AssertCheck(a && SDL_strcmp(a->values[1].value, "off") == 0, "Value 1 is off");
    SDLTest_AssertCheck(a && a->values[0].label == NULL, "Value 0 label NULL (none provided)");

    // Categories: one (test_category) with both options attached.
    SDLTest_AssertCheck(SDL_Libretro_GetCategoryCount(lr) == 1, "One category registered by test_core");
    const SDL_LibretroCategory* c = SDL_Libretro_GetCategory(lr, "test_category");
    SDLTest_AssertCheck(c && SDL_strcmp(c->key, "test_category") == 0, "Category key");
    SDLTest_AssertCheck(c && SDL_strcmp(c->desc, "Test Category") == 0, "Category desc");
    SDLTest_AssertCheck(c && SDL_strcmp(c->info, "Category for test options") == 0, "Category info");
    SDLTest_AssertCheck(SDL_Libretro_GetCategoryByIndex(lr, 0) == c, "GetCategoryByIndex(0) == GetCategory");
    SDLTest_AssertCheck(SDL_Libretro_GetCategoryCount(NULL) == 0, "GetCategoryCount(NULL) 0");
    SDLTest_AssertCheck(SDL_Libretro_GetCategoryByIndex(lr, 5) == NULL, "GetCategoryByIndex out-of-range NULL");
    SDLTest_AssertCheck(SDL_Libretro_GetCategory(lr, "nope") == NULL, "Unknown category NULL");
    SDLTest_AssertCheck(SDL_Libretro_GetCategory(NULL, "test_category") == NULL, "GetCategory(NULL lr) NULL");

    // SetOptionValue validation against declared values; updates show through the held pointer.
    SDLTest_AssertCheck(SDL_Libretro_SetOptionValue(lr, "test_option_a", "off") == true, "Set valid value succeeds");
    SDLTest_AssertCheck(a && SDL_strcmp(a->value, "off") == 0, "Held pointer reflects updated value");
    SDLTest_AssertCheck(SDL_Libretro_SetOptionValue(lr, "test_option_a", "bogus") == false, "Set invalid value rejected");
    SDLTest_AssertCheck(SDL_strstr(SDL_GetError(), "not a valid value") != NULL, "Rejected set reports an error");
    SDLTest_AssertCheck(a && SDL_strcmp(a->value, "off") == 0, "Value unchanged after rejected set");
    SDL_ClearError();
    SDLTest_AssertCheck(SDL_Libretro_SetOptionValue(lr, "nope", "on") == false, "Set unknown option fails");
    SDLTest_AssertCheck(SDL_strstr(SDL_GetError(), "No such option") != NULL, "Unknown option set reports an error");

    // GetOptionValueLabel falls back to the raw value when no label was supplied.
    SDLTest_AssertCheck(a && SDL_strcmp(SDL_Libretro_GetOptionValueLabel(lr, "test_option_a"), "off") == 0,
        "GetOptionValueLabel returns raw value when unlabeled");
    SDLTest_AssertCheck(SDL_Libretro_GetOptionValueLabel(lr, "nope") == NULL, "GetOptionValueLabel unknown NULL");

    // CycleOptionValue walks the declared values and wraps at the ends.
    SDL_Libretro_SetOptionValue(lr, "test_option_a", "on");
    SDLTest_AssertCheck(SDL_Libretro_CycleOptionValue(lr, "test_option_a", 1) == true, "Cycle forward succeeds");
    SDLTest_AssertCheck(a && SDL_strcmp(a->value, "off") == 0, "Cycle forward on -> off");
    SDLTest_AssertCheck(SDL_Libretro_CycleOptionValue(lr, "test_option_a", 1) == true, "Cycle forward wraps");
    SDLTest_AssertCheck(a && SDL_strcmp(a->value, "on") == 0, "Cycle forward off -> on (wrap)");
    SDL_Libretro_CycleOptionValue(lr, "test_option_a", -1);
    SDLTest_AssertCheck(a && SDL_strcmp(a->value, "off") == 0, "Cycle backward on -> off (wrap)");
    SDLTest_AssertCheck(SDL_Libretro_CycleOptionValue(lr, "test_option_a", 0) == false, "Cycle 0 direction fails");
    SDL_ClearError();
    SDLTest_AssertCheck(SDL_Libretro_CycleOptionValue(lr, "nope", 1) == false, "Cycle unknown option fails");
    SDLTest_AssertCheck(SDL_strstr(SDL_GetError(), "No such option") != NULL, "Cycle unknown option reports an error");

    // ResetAllOptions restores defaults and marks options dirty.
    SDL_Libretro_AreOptionsDirty(lr); // clear the dirty flag set by SetOptionValue
    SDL_Libretro_ResetAllOptions(lr);
    SDLTest_AssertCheck(a && SDL_strcmp(a->value, "on") == 0, "ResetAllOptions restores default");
    SDLTest_AssertCheck(SDL_Libretro_AreOptionsDirty(lr) == true, "ResetAllOptions marks options dirty");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_UpdateOptionVisibility(void *arg) {
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDLTest_AssertCheck(SDL_Libretro_UpdateOptionVisibility(NULL) == false, "UpdateOptionVisibility(NULL) false");

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDLTest_AssertCheck(SDL_Libretro_UpdateOptionVisibility(lr) == false, "UpdateOptionVisibility false without core");

    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    const SDL_LibretroOption* a = SDL_Libretro_GetOption(lr, "test_option_a");
    SDLTest_AssertCheck(a && a->visible == true, "Option A initially visible");

    // Set option B to "no", which should cause the callback to hide option A.
    SDL_Libretro_SetOptionValue(lr, "test_option_b", "no");
    SDLTest_AssertCheck(SDL_Libretro_UpdateOptionVisibility(lr) == true, "UpdateOptionVisibility returns true");
    SDLTest_AssertCheck(a && a->visible == false, "Option A hidden after update (B is no)");

    // Set option B back to "yes", option A should become visible again.
    SDL_Libretro_SetOptionValue(lr, "test_option_b", "yes");
    SDL_Libretro_UpdateOptionVisibility(lr);
    SDLTest_AssertCheck(a && a->visible == true, "Option A visible after update (B is yes)");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

/* Options a core registers after the core config was loaded (here, in
   retro_load_game) still pick up their saved value. */
static int SDLCALL test_LateOptionConfig(void *arg) {
    (void)arg;
#if !defined(TEST_CORE_PATH) || !defined(TEST_CONTENT_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH or TEST_CONTENT_PATH not defined");
    return TEST_COMPLETED;
#else
    const char* cfg = "late_option_test.cfg";
    const char* text = "[test_core]\ntest_option_a=off\ntest_option_late=late_b\ntest_option_bad=nope\n";
    SDL_RemovePath(cfg);
    SDLTest_AssertCheck(SDL_SaveFile(cfg, text, SDL_strlen(text)), "Write the config file");

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_InitConfigFile(lr, cfg);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetOptionValue(lr, "test_option_a"), "off") == 0,
        "Early option gets its saved value");
    SDLTest_AssertCheck(SDL_Libretro_GetOption(lr, "test_option_late") == NULL, "Late option not registered yet");
    SDLTest_AssertCheck(lr->core.optionsDirtyCore == false, "Saved values applied before the core reads its variables aren't an update");

    // Drain the dirty state from the core load.
    bool updated = false;
    SDL_Libretro_AreOptionsDirty(lr);
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated);

    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame succeeds");
    const char* late = SDL_Libretro_GetOptionValue(lr, "test_option_late");
    SDLTest_AssertCheck(late && SDL_strcmp(late, "late_b") == 0, "Late option gets its saved value");
    const unsigned char* probe = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SYSTEM_RAM, NULL);
    SDLTest_AssertCheck(probe && probe[24] == 1, "Core reads the saved value right after registering");
    SDLTest_AssertCheck(lr->core.optionsDirtyCore == false, "Applying a saved value at registration isn't an update");

    // A saved value the option doesn't declare is ignored in favour of the default.
    struct retro_variable vars[] = {
        { "test_option_bad", "Bad Option; first|second" },
        { NULL, NULL },
    };
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_VARIABLES, vars);
    const char* bad = SDL_Libretro_GetOptionValue(lr, "test_option_bad");
    SDLTest_AssertCheck(bad && SDL_strcmp(bad, "first") == 0, "Invalid saved value falls back to the default");

    SDL_Libretro_Destroy(lr);
    SDL_RemovePath(cfg);
    return TEST_COMPLETED;
#endif
}

/* A config file that exists but doesn't parse is left alone, rather than
   replaced with defaults when the context is destroyed. */
static int SDLCALL test_ConfigUnparseable(void *arg) {
    (void)arg;
    const char* cfg = "unparseable_test.cfg";
    const char* text = "volume = 0.5\n[gamepad1\nB = a\n";
    SDL_RemovePath(cfg);
    SDLTest_AssertCheck(SDL_SaveFile(cfg, text, SDL_strlen(text)), "Write a config with an unclosed section");

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDLTest_AssertCheck(SDL_Libretro_InitConfigFile(lr, cfg) == false, "InitConfigFile fails on an unparseable file");
    SDL_Libretro_Destroy(lr);

    size_t size = 0;
    char* data = (char*)SDL_LoadFile(cfg, &size);
    SDLTest_AssertCheck(data && size == SDL_strlen(text) && SDL_memcmp(data, text, size) == 0, "Unparseable config left untouched");
    SDL_free(data);

    // An empty file is a valid, empty config.
    SDLTest_AssertCheck(SDL_SaveFile(cfg, "", 0), "Write an empty config");
    lr = SDL_Libretro_Create();
    SDLTest_AssertCheck(SDL_Libretro_InitConfigFile(lr, cfg) == true, "InitConfigFile accepts an empty file");
    SDL_Libretro_Destroy(lr);
    SDL_PathInfo info;
    SDLTest_AssertCheck(SDL_GetPathInfo(cfg, &info) && info.size > 0, "Empty config saved on destroy");

    SDL_RemovePath(cfg);
    return TEST_COMPLETED;
}

/* SDL_Libretro_SaveConfig() writes the config before the context is
   destroyed, and a game unloading saves it too. */
static int SDLCALL test_SaveConfig(void *arg) {
    (void)arg;
    const char* cfg = "save_config_test.cfg";
    SDL_RemovePath(cfg);

    SDLTest_AssertCheck(SDL_Libretro_SaveConfig(NULL) == false, "SaveConfig(NULL) fails");
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDLTest_AssertCheck(SDL_Libretro_SaveConfig(lr) == false, "SaveConfig fails without a config file");
    SDL_Libretro_Destroy(lr);

    lr = SDL_Libretro_Create();
    SDL_Libretro_InitConfigFile(lr, cfg);
    SDL_Libretro_SetVolume(lr, 0.25f);
    SDL_Libretro_SetFitMode(lr, SDL_LIBRETRO_FIT_STRETCH);
    SDLTest_AssertCheck(SDL_Libretro_SaveConfig(lr) == true, "SaveConfig writes the file");
    SDLTest_AssertCheck(SDL_Libretro_SaveConfig(lr) == true, "SaveConfig can be called again");

    // Read the file back while the context is still alive.
    SDL_ini* saved = INI_Load(cfg);
    SDLTest_AssertCheck(saved != NULL, "Saved config loads");
    SDLTest_AssertCheck(saved && SDL_fabsf(INI_GetFloat(saved, NULL, "volume", 0.0f) - 0.25f) < 0.001f, "Volume saved before Destroy");
    SDLTest_AssertCheck(saved && INI_GetInt(saved, NULL, "fitmode", -1) == (Sint64)SDL_LIBRETRO_FIT_STRETCH, "Fit mode saved before Destroy");
    INI_Destroy(saved);

#if defined(TEST_CORE_PATH) && defined(TEST_CONTENT_PATH)
    // Unloading a game saves the core's current options, and leaves them for the core unload.
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame succeeds");
    SDL_Libretro_SetOptionValue(lr, "test_option_a", "off");
    SDL_Libretro_UnloadGame(lr);
    saved = INI_Load(cfg);
    const char* option = saved ? INI_GetString(saved, "test_core", "test_option_a", NULL) : NULL;
    SDLTest_AssertCheck(option && SDL_strcmp(option, "off") == 0, "UnloadGame saves the core options");
    INI_Destroy(saved);
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetOptionValue(lr, "test_option_a"), "off") == 0, "Saving keeps the option value");
#endif
    SDL_Libretro_Destroy(lr);

    SDL_RemovePath(cfg);
    return TEST_COMPLETED;
}

/* SDL_Libretro_InitConfig() puts the config in the pref path, which is
   pointed at a scratch directory so the user's real config is never touched. */
static int SDLCALL test_InitConfig(void *arg) {
    (void)arg;
    SDLTest_AssertCheck(SDL_Libretro_InitConfig(NULL, "SDL_libretro_test", "initconfig") == false, "InitConfig(NULL) false");

#ifdef SDL_PLATFORM_LINUX
    char scratch[1024], expected[1024];
    SDL_snprintf(scratch, sizeof(scratch), "%sinit_config_test", SDL_GetBasePath());
    SDL_Libretro_RemoveTree(scratch);
    SDL_Environment* env = SDL_GetEnvironment();
    const char* oldValue = SDL_GetEnvironmentVariable(env, "XDG_DATA_HOME");
    char* oldXdg = oldValue ? SDL_strdup(oldValue) : NULL;
    SDL_SetEnvironmentVariable(env, "XDG_DATA_HOME", scratch, true);

    char* pref = SDL_GetPrefPath("SDL_libretro_test", "initconfig");
    bool isolated = pref && SDL_strncmp(pref, scratch, SDL_strlen(scratch)) == 0;
    SDLTest_AssertCheck(isolated, "Pref path is in the scratch directory, got '%s'", pref ? pref : "(null)");
    if (isolated) {
        SDL_snprintf(expected, sizeof(expected), "%sinitconfig.cfg", pref);
        SDL_Libretro* lr = SDL_Libretro_Create();
        SDLTest_AssertCheck(SDL_Libretro_InitConfig(lr, "SDL_libretro_test", "initconfig") == true, "InitConfig succeeds");
        SDLTest_AssertCheck(lr->iniFile && SDL_strcmp(lr->iniFile, expected) == 0, "Config is '<pref><app>.cfg', got '%s'", lr->iniFile ? lr->iniFile : "(null)");
        SDL_Libretro_SetVolume(lr, 0.5f);
        SDLTest_AssertCheck(SDL_Libretro_SaveConfig(lr) == true, "SaveConfig writes the pref config");
        SDL_Libretro_Destroy(lr);
        SDLTest_AssertCheck(SDL_GetPathInfo(expected, NULL) == true, "Config file written to the pref path");

        lr = SDL_Libretro_Create();
        SDLTest_AssertCheck(SDL_Libretro_InitConfig(lr, "SDL_libretro_test", "initconfig") == true, "InitConfig loads the saved config");
        SDLTest_AssertCheck(SDL_fabsf(SDL_Libretro_GetVolume(lr) - 0.5f) < 0.001f, "Volume loaded from the pref config");
        SDL_Libretro_Destroy(lr);

        // NULL or empty names fall back to SDL_libretro.
        SDL_snprintf(expected, sizeof(expected), "%s/SDL_libretro/SDL_libretro/SDL_libretro.cfg", scratch);
        lr = SDL_Libretro_Create();
        SDLTest_AssertCheck(SDL_Libretro_InitConfig(lr, NULL, "") == true, "InitConfig with default names succeeds");
        SDLTest_AssertCheck(lr->iniFile && SDL_strcmp(lr->iniFile, expected) == 0, "Default config is '%s', got '%s'", expected, lr->iniFile ? lr->iniFile : "(null)");
        SDL_Libretro_Destroy(lr);
    }
    SDL_free(pref);

    if (oldXdg) {
        SDL_SetEnvironmentVariable(env, "XDG_DATA_HOME", oldXdg, true);
        SDL_free(oldXdg);
    }
    else {
        SDL_UnsetEnvironmentVariable(env, "XDG_DATA_HOME");
    }
    SDL_Libretro_RemoveTree(scratch);
#endif
    return TEST_COMPLETED;
}

static int SDLCALL test_OptionsDirtyIndependent(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    // Drain both consumers of the dirty state left over from core load.
    bool updated = false;
    SDL_Libretro_AreOptionsDirty(lr);
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated);

    // App polls first; the core must still see the update.
    SDLTest_AssertCheck(SDL_Libretro_SetOptionValue(lr, "test_option_a", "off") == true, "SetOptionValue succeeds");
    SDLTest_AssertCheck(SDL_Libretro_AreOptionsDirty(lr) == true, "App sees dirty flag");
    updated = false;
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated);
    SDLTest_AssertCheck(updated == true, "Core still sees update after app poll");

    // Core polls first; the app must still see the update.
    SDLTest_AssertCheck(SDL_Libretro_SetOptionValue(lr, "test_option_a", "on") == true, "SetOptionValue back succeeds");
    updated = false;
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated);
    SDLTest_AssertCheck(updated == true, "Core sees update first");
    SDLTest_AssertCheck(SDL_Libretro_AreOptionsDirty(lr) == true, "App still sees dirty after core poll");

    // Each consumer clears only its own flag.
    SDLTest_AssertCheck(SDL_Libretro_AreOptionsDirty(lr) == false, "App flag cleared after poll");
    updated = true;
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE, &updated);
    SDLTest_AssertCheck(updated == false, "Core flag cleared after poll");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_LoadCore(void *arg) {
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_Libretro* lr = SDL_Libretro_Create();

    SDLTest_AssertCheck(SDL_Libretro_LoadCore(lr, "nonexistent.so") == false, "LoadCore fails for missing file");
    SDLTest_AssertCheck(SDL_Libretro_IsCoreReady(lr) == false, "Not ready after failed load");

    // LoadCore ensures the save and system directories exist before the core
    // needs them.
    SDL_RemovePath("/tmp/sdl_libretro_test_saves");
    SDL_RemovePath("/tmp/sdl_libretro_test_system");
    SDL_Libretro_SetSaveDirectory(lr, "/tmp/sdl_libretro_test_saves");
    SDL_Libretro_SetSystemDirectory(lr, "/tmp/sdl_libretro_test_system");
    SDLTest_AssertCheck(SDL_GetPathInfo("/tmp/sdl_libretro_test_saves", NULL) == false, "Save directory absent before LoadCore");
    SDLTest_AssertCheck(SDL_GetPathInfo("/tmp/sdl_libretro_test_system", NULL) == false, "System directory absent before LoadCore");

    SDLTest_AssertCheck(SDL_Libretro_LoadCore(lr, TEST_CORE_PATH) == true, "LoadCore succeeds for test_core");
    SDLTest_AssertCheck(SDL_GetPathInfo("/tmp/sdl_libretro_test_saves", NULL) == true, "LoadCore creates the save directory");
    SDLTest_AssertCheck(SDL_GetPathInfo("/tmp/sdl_libretro_test_system", NULL) == true, "LoadCore creates the system directory");
    SDLTest_AssertCheck(SDL_Libretro_IsCoreReady(lr) == true, "Core is ready after load");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetCoreName(lr), "test_core") == 0, "Core name is test_core");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetCoreVersion(lr), "1.0") == 0, "Core version is 1.0");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetValidExtensions(lr), "txt|vfs|cue") == 0, "Valid extensions is txt|vfs|cue");
    SDLTest_AssertCheck(SDL_Libretro_GetPerformanceLevel(lr) == 2, "Performance level reported by core is 2");
    SDLTest_AssertCheck(SDL_Libretro_GetPerformanceLevel(NULL) == 0, "GetPerformanceLevel(NULL) 0");
    SDLTest_AssertCheck(SDL_Libretro_GetSavestateContext(lr) == RETRO_SAVESTATE_CONTEXT_NORMAL, "Savestate context defaults to NORMAL");
    SDL_Libretro_SetSavestateContext(lr, RETRO_SAVESTATE_CONTEXT_RUNAHEAD_SAME_INSTANCE);
    SDLTest_AssertCheck(SDL_Libretro_GetSavestateContext(lr) == RETRO_SAVESTATE_CONTEXT_RUNAHEAD_SAME_INSTANCE, "Savestate context set to RUNAHEAD");
    SDL_Libretro_SetSavestateContext(lr, RETRO_SAVESTATE_CONTEXT_NORMAL);
    SDLTest_AssertCheck(SDL_Libretro_GetSavestateContext(lr) == RETRO_SAVESTATE_CONTEXT_NORMAL, "Savestate context restored to NORMAL");
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_SAVESTATE_CONTEXT, NULL) == true, "GET_SAVESTATE_CONTEXT with NULL data reports support");

    // With a core loaded but no game, game-state operations no-op safely.
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == false, "Game not ready with core but no game");
    SDLTest_AssertCheck(SDL_Libretro_GetStateSize(lr) == 0, "GetStateSize 0 without a game");
    SDLTest_AssertCheck(SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, NULL) == NULL, "GetMemoryData NULL without a game");
    SDLTest_AssertCheck(SDL_Libretro_GetMemoryMapCount(lr) == 0, "No memory map without a game");
    SDLTest_AssertCheck(SDL_Libretro_Reset(lr) == false, "Reset fails without a game");
    SDLTest_AssertCheck(SDL_Libretro_SaveState(lr, "should_not_exist.state") == false, "SaveState fails without a game");

    // The LoadCore content-name default makes GetSavePath usable before a game loads.
    char buf[256];
    SDLTest_AssertCheck(SDL_Libretro_GetSavePath(lr, ".srm", buf, sizeof(buf)) > 0, "GetSavePath uses core name before a game loads");

    SDL_Libretro_Destroy(lr);
    SDL_RemovePath("/tmp/sdl_libretro_test_saves");
    SDL_RemovePath("/tmp/sdl_libretro_test_system");
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_Subsystem(void *arg) {
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    SDLTest_AssertCheck(lr->core.subsystemCount == 1, "One subsystem registered");
    SDLTest_AssertCheck(SDL_Libretro_GetSubsystemById(lr, 999) == NULL, "GetSubsystemById unknown NULL");

    const struct retro_subsystem_info* sub = SDL_Libretro_GetSubsystemById(lr, 1);
    SDLTest_AssertCheck(sub != NULL, "GetSubsystemById(1) found");
    if (sub) {
        SDLTest_AssertCheck(SDL_strcmp(sub->desc, "Super Game Boy") == 0, "Subsystem desc matches");
        SDLTest_AssertCheck(SDL_strcmp(sub->ident, "sgb") == 0, "Subsystem ident matches");
        SDLTest_AssertCheck(sub->num_roms == 2, "Subsystem has 2 roms");
        SDLTest_AssertCheck(sub == SDL_Libretro_GetSubsystemByName(lr, "sgb"), "ByName matches ident");
        SDLTest_AssertCheck(sub == SDL_Libretro_GetSubsystemByName(lr, "Super Game Boy"), "ByName matches description");
        SDLTest_AssertCheck(SDL_Libretro_GetSubsystemByName(lr, "nope") == NULL, "GetSubsystemByName unknown NULL");
        SDLTest_AssertCheck(SDL_Libretro_GetSubsystemByName(lr, NULL) == NULL, "GetSubsystemByName NULL NULL");

        // First ROM carries a single memory descriptor (srm / 0x100).
        SDLTest_AssertCheck(sub->roms[0].required == true, "Rom 0 required");
        SDLTest_AssertCheck(sub->roms[0].need_fullpath == false, "Rom 0 need_fullpath false");
        SDLTest_AssertCheck(sub->roms[0].num_memory == 1, "Rom 0 has 1 memory region");
        if (sub->roms[0].num_memory == 1) {
            SDLTest_AssertCheck(SDL_strcmp(sub->roms[0].memory[0].extension, "srm") == 0, "Rom 0 memory extension srm");
            SDLTest_AssertCheck(sub->roms[0].memory[0].type == 0x100, "Rom 0 memory type 0x100");
        }

        // Second ROM has no memory descriptors.
        SDLTest_AssertCheck(sub->roms[1].need_fullpath == true, "Rom 1 need_fullpath true");
        SDLTest_AssertCheck(sub->roms[1].num_memory == 0, "Rom 1 has no memory regions");
        SDLTest_AssertCheck(sub->roms[1].memory == NULL, "Rom 1 memory NULL");
    }

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_LoadGame(void *arg) {
#if !defined(TEST_CORE_PATH) || !defined(TEST_CONTENT_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH or TEST_CONTENT_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame succeeds with test content");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Game is ready after load");

    int w = 0, h = 0;
    SDL_Libretro_GetSize(lr, &w, &h);
    SDLTest_AssertCheck(w == 320 && h == 240, "Core reports 320x240, got %dx%d", w, h);
    SDLTest_AssertCheck(SDL_Libretro_GetFPS(lr) == 60.0, "FPS is 60.0");
    SDLTest_AssertCheck(SDL_Libretro_GetTexture(lr) != NULL, "Texture created");
    SDLTest_AssertCheck(SDL_Libretro_GetStateSize(lr) == 128, "Serialize size is 128");

    SDL_Libretro_Update(lr);
    SDL_Libretro_Update(lr);

    SDLTest_AssertCheck(SDL_Libretro_SaveState(lr, "test_state.state") == true, "SaveState succeeds");
    SDLTest_AssertCheck(SDL_Libretro_LoadState(lr, "test_state.state") == true, "LoadState succeeds");
    SDLTest_AssertCheck(SDL_GetPathInfo("test_state.state.tmp", NULL) == false, "SaveState leaves no temp file");

    // A failed save leaves the previous one intact.
    bool (*serialize)(void*, size_t) = lr->core.symbols.retro_serialize;
    lr->core.symbols.retro_serialize = test_FailSerialize;
    SDLTest_AssertCheck(SDL_Libretro_SaveState(lr, "test_state.state") == false, "SaveState fails when the core can't serialize");
    lr->core.symbols.retro_serialize = serialize;
    SDL_PathInfo stateInfo;
    SDLTest_AssertCheck(SDL_GetPathInfo("test_state.state", &stateInfo) && stateInfo.size == 128, "Failed save keeps the previous state");
    SDLTest_AssertCheck(SDL_GetPathInfo("test_state.state.tmp", NULL) == false, "Failed save removes its temp file");
    SDLTest_AssertCheck(SDL_Libretro_LoadState(lr, "test_state.state") == true, "Previous state still loads");
    SDL_RemovePath("test_state.state");

    // Texture scale mode applies to the live texture and reads back.
    SDLTest_AssertCheck(SDL_Libretro_SetScaleMode(NULL, SDL_SCALEMODE_LINEAR) == false, "SetScaleMode(NULL) fails");
    SDLTest_AssertCheck(SDL_Libretro_SetScaleMode(lr, SDL_SCALEMODE_LINEAR) == true, "SetScaleMode(LINEAR) succeeds");
    SDLTest_AssertCheck(SDL_Libretro_GetScaleMode(lr) == SDL_SCALEMODE_LINEAR, "GetScaleMode returns LINEAR");

    // Rumble persists across frames until the core stops it, and is cleared on unload.
    struct retro_rumble_interface rumble = {0};
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_RUMBLE_INTERFACE, &rumble) && rumble.set_rumble_state, "Rumble interface provided");
    if (rumble.set_rumble_state) {
        rumble.set_rumble_state(0, RETRO_RUMBLE_STRONG, 65535);
        SDL_Libretro_Update(lr);
        SDLTest_AssertCheck(lr->core.rumbleStrong[0] == 1.0f, "Rumble kept across frames");
        rumble.set_rumble_state(0, RETRO_RUMBLE_STRONG, 0);
        SDLTest_AssertCheck(lr->core.rumbleStrong[0] == 0.0f, "Rumble stopped by core");
        rumble.set_rumble_state(0, RETRO_RUMBLE_WEAK, 32768);
        SDL_Libretro_UnloadGame(lr);
        SDLTest_AssertCheck(lr->core.rumbleWeak[0] == 0.0f, "Rumble cleared on UnloadGame");
    }

    // get_time_usec reports microseconds on the SDL_GetTicksNS() clock.
    struct retro_perf_callback perf = {0};
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_PERF_INTERFACE, &perf) && perf.get_time_usec, "Perf interface provided");
    if (perf.get_time_usec) {
        retro_time_t before = (retro_time_t)(SDL_GetTicksNS() / 1000);
        retro_time_t usec = perf.get_time_usec();
        retro_time_t after = (retro_time_t)(SDL_GetTicksNS() / 1000);
        SDLTest_AssertCheck(usec >= before && usec <= after, "get_time_usec matches SDL_GetTicksNS");
    }

    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

// Records the deltas the frame-time callback receives.
static retro_usec_t test_frameTimes[16];
static int test_frameTimeCount;

static void RETRO_CALLCONV test_FrameTimeCallback(retro_usec_t usec) {
    if (test_frameTimeCount < (int)SDL_arraysize(test_frameTimes)) {
        test_frameTimes[test_frameTimeCount] = usec;
    }
    test_frameTimeCount++;
}

static bool test_FrameTimesAll(retro_usec_t expected) {
    if (test_frameTimeCount <= 0) return false;
    for (int i = 0; i < test_frameTimeCount && i < (int)SDL_arraysize(test_frameTimes); i++) {
        if (test_frameTimes[i] != expected) return false;
    }
    return true;
}

static int SDLCALL test_FrameTime(void *arg) {
#if !defined(TEST_CORE_PATH) || !defined(TEST_CONTENT_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH or TEST_CONTENT_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame succeeds with test content");

    // Drive the pacing clock by hand, so the test is immune to scheduling.
    test_fakeTicksNS = 1000 * SDL_NS_PER_SECOND;

    // A reference deliberately unlike 1/60s, so it can't be confused with the idealized frame period.
    const retro_usec_t coreReference = 12345;
    struct retro_frame_time_callback ftcb = { test_FrameTimeCallback, coreReference };
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_FRAME_TIME_CALLBACK, &ftcb), "SET_FRAME_TIME_CALLBACK succeeds");

    // First tick has no measured cadence: the core's reference.
    test_frameTimeCount = 0;
    SDL_Libretro_Update(lr);
    SDLTest_AssertCheck(test_frameTimeCount == 1 && test_frameTimes[0] == coreReference,
        "First tick reports the core reference, got %d calls, %lld", test_frameTimeCount, (long long)test_frameTimes[0]);

    // At 1x, a 40ms stall runs two catch-up ticks that share the measured time.
    test_frameTimeCount = 0;
    test_fakeTicksNS += 40 * SDL_NS_PER_MS;
    SDL_Libretro_Update(lr);
    SDLTest_AssertCheck(test_frameTimeCount == 2, "40ms stall runs two catch-up ticks, got %d", test_frameTimeCount);
    SDLTest_AssertCheck(test_FrameTimesAll(20000),
        "Catch-up ticks report their share of the measured time, got %lld", (long long)test_frameTimes[0]);

    // Off 1x speed the core's reference is reported, so game time follows the tick rate.
    SDL_Libretro_SetSpeed(lr, 4.0f);
    test_frameTimeCount = 0;
    test_fakeTicksNS += 20 * SDL_NS_PER_MS;
    SDL_Libretro_Update(lr);
    SDLTest_AssertCheck(test_frameTimeCount > 1 && test_FrameTimesAll(coreReference), "Fast-forward reports the core reference %lld, got %d calls, first %lld",
        (long long)coreReference, test_frameTimeCount, (long long)test_frameTimes[0]);

    SDL_Libretro_SetSpeed(lr, 0.5f);
    test_frameTimeCount = 0;
    test_fakeTicksNS += 40 * SDL_NS_PER_MS;
    SDL_Libretro_Update(lr);
    SDLTest_AssertCheck(test_frameTimeCount > 0 && test_FrameTimesAll(coreReference), "Slow-motion reports the core reference %lld, got %d calls, first %lld",
        (long long)coreReference, test_frameTimeCount, (long long)test_frameTimes[0]);

    // Pausing restarts the clock, so the pause isn't reported as one long frame.
    SDL_Libretro_SetSpeed(lr, 0.0f);
    SDL_Libretro_Update(lr);
    SDL_Libretro_SetSpeed(lr, 1.0f);
    test_frameTimeCount = 0;
    test_fakeTicksNS += 30 * SDL_NS_PER_MS;
    SDL_Libretro_Update(lr);
    SDLTest_AssertCheck(test_FrameTimesAll(coreReference), "First tick after a pause reports the core reference");

    // A reset restarts the clock too.
    SDLTest_AssertCheck(SDL_Libretro_Reset(lr), "Reset succeeds");
    test_frameTimeCount = 0;
    test_fakeTicksNS += 30 * SDL_NS_PER_MS;
    SDL_Libretro_Update(lr);
    SDLTest_AssertCheck(test_FrameTimesAll(coreReference), "First tick after a reset reports the core reference");

    // Once running, a single 1x tick reports the measured time, not the idealized 16666us.
    test_frameTimeCount = 0;
    test_fakeTicksNS += 16 * SDL_NS_PER_MS;
    SDL_Libretro_Update(lr);
    SDLTest_AssertCheck(test_frameTimeCount == 1 && test_frameTimes[0] == 16000,
        "1x tick reports measured time, got %d calls, %lld", test_frameTimeCount, (long long)test_frameTimes[0]);

    // Not calling Update() for a while (an open menu) is a pause too, not a 30s frame.
    test_frameTimeCount = 0;
    test_fakeTicksNS += 30 * SDL_NS_PER_SECOND;
    SDL_Libretro_Update(lr);
    SDLTest_AssertCheck(test_frameTimeCount > 0 && test_FrameTimesAll(coreReference),
        "First tick after an Update() gap reports the core reference, got %d calls, first %lld", test_frameTimeCount, (long long)test_frameTimes[0]);

    test_fakeTicksNS = 0;
    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

/* Runs `updates` Updates `stepNS` apart from a freshly seeded pacing clock and returns the ticks run. Reports the fewest and most ticks any one Update ran. */
static int test_RunPacedLoop(SDL_Libretro* lr, int updates, Uint64 stepNS, int* minTicks, int* maxTicks) {
    lr->core.lastTickNS = 0;
    lr->core.speedAccumulator = 0.0;
    SDL_Libretro_Update(lr);

    int total = 0;
    *minTicks = SDL_MAX_SINT32;
    *maxTicks = 0;
    for (int i = 0; i < updates; i++) {
        test_frameTimeCount = 0;
        test_fakeTicksNS += stepNS;
        SDL_Libretro_Update(lr);
        total += test_frameTimeCount;
        *minTicks = SDL_min(*minTicks, test_frameTimeCount);
        *maxTicks = SDL_max(*maxTicks, test_frameTimeCount);
    }
    return total;
}

/* The core keeps its own frame rate whatever the application's loop rate is. */
static int SDLCALL test_FramePacing(void *arg) {
    (void)arg;
#if !defined(TEST_CORE_PATH) || !defined(TEST_CONTENT_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH or TEST_CONTENT_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame succeeds with test content");

    // Count ticks through the frame-time callback, on a hand-driven clock.
    test_fakeTicksNS = 1000 * SDL_NS_PER_SECOND;
    struct retro_frame_time_callback ftcb = { test_FrameTimeCallback, 16666 };
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_FRAME_TIME_CALLBACK, &ftcb), "SET_FRAME_TIME_CALLBACK succeeds");

    const Uint64 loop60NS = SDL_NS_PER_SECOND / 60;
    int minTicks, maxTicks;

    // Cores within what audio rate control absorbs run one tick per 60 Hz frame, with no judder.
    lr->core.fps = 59.94;
    int ticks = test_RunPacedLoop(lr, 600, loop60NS, &minTicks, &maxTicks);
    SDLTest_AssertCheck(ticks == 600 && minTicks == 1 && maxTicks == 1, "59.94 fps core runs one tick per 60 Hz frame, got %d ticks (%d..%d per Update)", ticks, minTicks, maxTicks);
    lr->core.fps = 60.1;
    ticks = test_RunPacedLoop(lr, 600, loop60NS, &minTicks, &maxTicks);
    SDLTest_AssertCheck(ticks == 600 && minTicks == 1 && maxTicks == 1, "60.1 fps core runs one tick per 60 Hz frame, got %d ticks (%d..%d per Update)", ticks, minTicks, maxTicks);

    // Cores further off keep their own rate (within that 0.5%) instead of locking to the loop's: 10 seconds is 575 and 547 frames, not 600.
    lr->core.fps = 57.5;
    ticks = test_RunPacedLoop(lr, 600, loop60NS, &minTicks, &maxTicks);
    SDLTest_AssertCheck(ticks >= 574 && ticks <= 579 && maxTicks == 1, "57.5 fps core runs ~575 ticks in 10s of a 60 Hz loop, got %d (%d..%d per Update)", ticks, minTicks, maxTicks);
    lr->core.fps = 54.7;
    ticks = test_RunPacedLoop(lr, 600, loop60NS, &minTicks, &maxTicks);
    SDLTest_AssertCheck(ticks >= 546 && ticks <= 551 && maxTicks == 1, "54.7 fps core runs ~547 ticks in 10s of a 60 Hz loop, got %d (%d..%d per Update)", ticks, minTicks, maxTicks);
    lr->core.fps = 62.5;
    ticks = test_RunPacedLoop(lr, 600, loop60NS, &minTicks, &maxTicks);
    SDLTest_AssertCheck(ticks >= 621 && ticks <= 626 && minTicks == 1, "62.5 fps core runs ~625 ticks in 10s of a 60 Hz loop, got %d (%d..%d per Update)", ticks, minTicks, maxTicks);

    // A loop slower than half the core's rate still keeps the core at full speed.
    lr->core.fps = 60.0;
    ticks = test_RunPacedLoop(lr, 250, 40 * SDL_NS_PER_MS, &minTicks, &maxTicks);
    SDLTest_AssertCheck(ticks >= 599 && ticks <= 601, "60 fps core runs ~600 ticks in 10s of a 25 fps loop, got %d (%d..%d per Update)", ticks, minTicks, maxTicks);

    // A stall is caught up with a few ticks at most, and a long one, being a pause, with none.
    ticks = test_RunPacedLoop(lr, 1, 200 * SDL_NS_PER_MS, &minTicks, &maxTicks);
    SDLTest_AssertCheck(ticks == 4, "A 200ms stall runs 4 ticks, got %d", ticks);
    ticks = test_RunPacedLoop(lr, 1, 10 * SDL_NS_PER_SECOND, &minTicks, &maxTicks);
    SDLTest_AssertCheck(ticks == 1, "A 10s stall runs one tick, got %d", ticks);
    ticks = test_RunPacedLoop(lr, 60, loop60NS, &minTicks, &maxTicks) - 60;
    SDLTest_AssertCheck(ticks == 0, "No backlog is left after a stall, got %d extra ticks", ticks);

    // Fast-forward is capped per Update too.
    SDL_Libretro_SetSpeed(lr, SDL_LIBRETRO_MAX_SPEED);
    ticks = test_RunPacedLoop(lr, 1, 200 * SDL_NS_PER_MS, &minTicks, &maxTicks);
    SDLTest_AssertCheck(ticks >= (int)SDL_LIBRETRO_MAX_SPEED && ticks <= (int)SDL_LIBRETRO_MAX_SPEED + 4, "A stall at the maximum speed stays bounded, got %d ticks", ticks);
    SDL_Libretro_SetSpeed(lr, 1.0f);
    test_RunPacedLoop(lr, 2, loop60NS, &minTicks, &maxTicks);

    // Time spent paused isn't caught up on resume: one tick, then the usual cadence.
    SDL_Libretro_SetSpeed(lr, 0.0f);
    test_frameTimeCount = 0;
    for (int i = 0; i < 300; i++) {
        test_fakeTicksNS += loop60NS;
        SDL_Libretro_Update(lr);
    }
    SDLTest_AssertCheck(test_frameTimeCount == 0, "Nothing runs while paused, got %d ticks", test_frameTimeCount);
    SDL_Libretro_SetSpeed(lr, 1.0f);
    test_fakeTicksNS += loop60NS;
    SDL_Libretro_Update(lr);
    SDLTest_AssertCheck(test_frameTimeCount == 1, "Resuming from a 5s pause runs one tick, got %d", test_frameTimeCount);
    test_frameTimeCount = 0;
    test_fakeTicksNS += loop60NS;
    SDL_Libretro_Update(lr);
    SDLTest_AssertCheck(test_frameTimeCount == 1, "The Update after resuming runs one tick, got %d", test_frameTimeCount);

    test_fakeTicksNS = 0;
    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

/* A core's shutdown request stops it running, and doesn't outlive its game. */
static int SDLCALL test_Shutdown(void *arg) {
    (void)arg;
#if !defined(TEST_CORE_PATH) || !defined(TEST_CONTENT_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH or TEST_CONTENT_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame succeeds");
    struct retro_frame_time_callback ftcb = { test_FrameTimeCallback, 16666 };
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_FRAME_TIME_CALLBACK, &ftcb);

    SDLTest_AssertCheck(SDL_Libretro_ShouldQuit(lr) == false, "No shutdown requested yet");
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SHUTDOWN, NULL) == true, "SHUTDOWN accepted");
    SDLTest_AssertCheck(SDL_Libretro_ShouldQuit(lr) == true, "ShouldQuit after the core's request");

    test_frameTimeCount = 0;
    SDL_Libretro_Update(lr);
    SDLTest_AssertCheck(test_frameTimeCount == 0, "The core doesn't run after requesting shutdown");

    SDL_Libretro_UnloadGame(lr);
    SDLTest_AssertCheck(SDL_Libretro_ShouldQuit(lr) == false, "Unloading the game clears the request");
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "Another game loads");
    SDLTest_AssertCheck(SDL_Libretro_ShouldQuit(lr) == false, "The new game runs");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_UnloadGameRunState(void *arg) {
    (void)arg;
#if !defined(TEST_CORE_PATH) || !defined(TEST_CONTENT_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH or TEST_CONTENT_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRewindEnabled(lr, true, 100, 1);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame succeeds");
    SDL_Libretro_Update(lr);
    SDL_Libretro_SetSpeed(lr, -1.0f);
    SDLTest_AssertCheck(lr->core.speed < 0.0f, "Rewinding before the game unloads");
    SDL_Libretro_Update(lr);
    lr->core.singleSampleCount = 5;

    // Swapping games mid-rewind used to leave the new game stuck rewinding an empty buffer.
    SDL_Libretro_UnloadGame(lr);
    SDLTest_AssertCheck(lr->core.speed == 1.0f, "Unloading drops rewind back to normal speed");
    SDLTest_AssertCheck(lr->core.lastTickNS == 0, "Unloading restarts the run-loop clock");
    SDLTest_AssertCheck(lr->core.speedAccumulator == 0.0, "Unloading clears the run-loop accumulator");
    SDLTest_AssertCheck(lr->core.singleSampleCount == 0, "Unloading drops batched single samples");

    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "Another game loads");
    SDL_Libretro_Update(lr);
    SDLTest_AssertCheck(lr->core.frameRun == true, "The new game runs a frame");

    // Pause and fast-forward are the user's choice, so they carry over.
    SDL_Libretro_SetSpeed(lr, 2.0f);
    SDL_Libretro_UnloadGame(lr);
    SDLTest_AssertCheck(lr->core.speed == 2.0f, "Fast-forward survives unloading");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_GameInfoExt(void *arg) {
#if !defined(TEST_CORE_PATH) || !defined(TEST_CONTENT_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH or TEST_CONTENT_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH);

    // The test core probes GET_GAME_INFO_EXT during load and exposes the result
    // via SYSTEM_RAM, verifying the frontend populated the extended game info.
    size_t sz = 0;
    const Uint8* probe = (const Uint8*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SYSTEM_RAM, &sz);
    SDLTest_AssertCheck(probe != NULL && sz >= 18, "GET_GAME_INFO_EXT probe region available (size %zu)", sz);
    if (probe) {
        SDLTest_AssertCheck(SDL_strcmp((const char*)probe, "txt") == 0,
            "GET_GAME_INFO_EXT reports lower-case ext 'txt', got '%s'", (const char*)probe);
        SDLTest_AssertCheck(probe[16] == 1, "content-info override set persistent_data");
        SDLTest_AssertCheck(probe[17] == 1, "content data buffer present (need_fullpath false)");
        SDLTest_AssertCheck(probe[18] == 1, "GET_INPUT_MAX_USERS supported");
        SDLTest_AssertCheck(probe[19] == SDL_LIBRETRO_MAX_USERS,
            "GET_INPUT_MAX_USERS reports SDL_LIBRETRO_MAX_USERS (%d), got %d",
            SDL_LIBRETRO_MAX_USERS, (int)probe[19]);
    }

    // A NULL override list is a support query and leaves the overrides alone.
    unsigned overrideCount = lr->core.contentInfoOverrideCount;
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CONTENT_INFO_OVERRIDE, NULL) == true, "SET_CONTENT_INFO_OVERRIDE with NULL data reports support");
    SDLTest_AssertCheck(overrideCount > 0 && lr->core.contentInfoOverrideCount == overrideCount, "SET_CONTENT_INFO_OVERRIDE with NULL data keeps the overrides");

    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_LoadGameNoContent(void *arg) {
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    // The test core opts into no-content, so a NULL load runs.
    SDLTest_AssertCheck(SDL_Libretro_IsGameRequired(lr) == false, "Core does not require content");
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, NULL) == true, "LoadGame succeeds with NULL content");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Game ready with no content");

    SDL_Libretro_Update(lr);
    SDL_Libretro_UnloadGame(lr);

    // A core that requires content must reject a NULL load (and not disturb state).
    lr->core.supportNoGame = false;
    SDLTest_AssertCheck(SDL_Libretro_IsGameRequired(lr) == true, "Core now reports content required");
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, NULL) == false, "LoadGame(NULL) rejected when content is required");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == false, "Game not ready after a rejected NULL load");

    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_LoadGameSpecial(void *arg) {
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    // The "sgb" subsystem expects two ROMs. ROM 0 (need_fullpath=false) is read
    // into memory by the frontend; ROM 1 (need_fullpath=true) is passed by path.
    const char* rom0 = "test_sgb_rom0.gb";
    const char* rom1 = "test_sgb_rom1.sfc";
    const unsigned char rom0Bytes[] = { 0xDE, 0xAD, 0xBE, 0xEF };
    SDL_IOStream* io0 = SDL_IOFromFile(rom0, "wb");
    SDL_WriteIO(io0, rom0Bytes, sizeof(rom0Bytes));
    SDL_CloseIO(io0);
    SDL_IOStream* io1 = SDL_IOFromFile(rom1, "wb");
    SDL_WriteIO(io1, "bios", 4);
    SDL_CloseIO(io1);

    const char* paths[] = { rom0, rom1 };

    // Bad arguments and unknown subsystems are rejected without loading anything.
    SDLTest_AssertCheck(SDL_Libretro_LoadGameSpecial(lr, "nope", paths, 2) == false, "Unknown subsystem name rejected");
    SDLTest_AssertCheck(SDL_Libretro_LoadGameSpecialById(lr, 999, paths, 2) == false, "Unknown subsystem id rejected");
    SDLTest_AssertCheck(SDL_Libretro_LoadGameSpecial(lr, "sgb", NULL, 2) == false, "NULL paths rejected");
    SDLTest_AssertCheck(SDL_Libretro_LoadGameSpecial(lr, "sgb", paths, 0) == false, "Zero paths rejected");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == false, "No game loaded after rejected calls");

    // Load by ident.
    SDLTest_AssertCheck(SDL_Libretro_LoadGameSpecial(lr, "sgb", paths, 2) == true, "LoadGameSpecial by ident succeeds");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Game ready after special load");
    // ROM 0 was loaded into memory and copied into SAVE_RAM by the core.
    size_t sramSize = 0;
    const unsigned char* sram = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(sram != NULL && sramSize >= sizeof(rom0Bytes), "SAVE_RAM available");
    if (sram && sramSize >= sizeof(rom0Bytes)) {
        SDLTest_AssertCheck(SDL_memcmp(sram, rom0Bytes, sizeof(rom0Bytes)) == 0, "ROM 0 bytes reached the core in memory");
    }
    // The core probed GET_GAME_INFO_EXT during the load; SYSTEM_RAM exposes the result.
    const unsigned char* probe = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SYSTEM_RAM, NULL);
    SDLTest_AssertCheck(probe != NULL, "GET_GAME_INFO_EXT probe available");
    if (probe) {
        SDLTest_AssertCheck(SDL_strcmp((const char*)probe, "gb") == 0, "Core saw primary ROM ext 'gb', got '%s'", (const char*)probe);
        SDLTest_AssertCheck(probe[17] == 1, "Core saw non-NULL game info data");
        // GET_GAME_INFO_EXT is an array with an entry per ROM, in subsystem order.
        SDLTest_AssertCheck(SDL_strcmp((const char*)probe + 32, "test_sgb_rom1") == 0, "Second entry name is 'test_sgb_rom1', got '%s'", (const char*)probe + 32);
        SDLTest_AssertCheck(SDL_strcmp((const char*)probe + 48, "sfc") == 0, "Second entry ext is 'sfc', got '%s'", (const char*)probe + 48);
        SDLTest_AssertCheck(probe[56] == 0, "Second entry (need_fullpath) has no data");
        SDLTest_AssertCheck(probe[57] == 1, "Second entry full_path matches its path");
        SDLTest_AssertCheck(probe[58] == 1, "Second entry has a dir");
    }
    SDLTest_AssertCheck(lr->core.gameInfoExtCount == 2, "Two GET_GAME_INFO_EXT entries kept, got %u", lr->core.gameInfoExtCount);
    SDLTest_AssertCheck(lr->core.gameInfoExtArray && lr->core.gameInfoExtArray[0].data == NULL, "Entry data cleared after the load");
    SDL_Libretro_UnloadGame(lr);
    SDLTest_AssertCheck(lr->core.gameInfoExtArray == NULL && lr->core.gameInfoExtCount == 0, "Entries freed on unload");

    // Load by description resolves to the same subsystem.
    SDLTest_AssertCheck(SDL_Libretro_LoadGameSpecial(lr, "Super Game Boy", paths, 2) == true, "LoadGameSpecial by description succeeds");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Game ready after description load");
    SDL_Libretro_UnloadGame(lr);

    // Load by numeric id.
    SDLTest_AssertCheck(SDL_Libretro_LoadGameSpecialById(lr, 1, paths, 2) == true, "LoadGameSpecialById succeeds");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Game ready after id load");

    // The paths must match the subsystem's ROMs, and a rejected or failed
    // request leaves the running game alone.
    SDLTest_AssertCheck(SDL_Libretro_LoadGameSpecial(lr, "sgb", paths, 1) == false, "Too few ROMs rejected");
    SDLTest_AssertCheck(SDL_strstr(SDL_GetError(), "expects 2 ROM(s) (2 required), got 1") != NULL, "The error explains the ROM count: %s", SDL_GetError());
    const char* tooMany[] = { rom0, rom1, rom1 };
    SDLTest_AssertCheck(SDL_Libretro_LoadGameSpecial(lr, "sgb", tooMany, 3) == false, "Too many ROMs rejected");
    const char* missingRequired[] = { rom0, NULL };
    SDLTest_AssertCheck(SDL_Libretro_LoadGameSpecial(lr, "sgb", missingRequired, 2) == false, "A NULL required ROM rejected");
    const char* missingFiles[] = { rom0, "definitely_missing.sfc" };
    SDLTest_AssertCheck(SDL_Libretro_LoadGameSpecial(lr, "sgb", missingFiles, 2) == false, "A missing ROM file fails");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Rejected special loads keep the running game");

    // Running out of memory for the GET_GAME_INFO_EXT entries (the third allocation) fails the load and keeps the running game.
    test_FailNthAllocation(3);
    bool oomLoaded = SDL_Libretro_LoadGameSpecial(lr, "sgb", paths, 2);
    test_RestoreAllocations();
    SDLTest_AssertCheck(oomLoaded == false, "Special load fails when the info-ext array can't be allocated");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "A failed info-ext allocation keeps the running game");

    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_RemovePath(rom0);
    SDL_RemovePath(rom1);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

/* Env commands that copy core data report false, and keep no partial copy, when an allocation fails. */
static int SDLCALL test_EnvCopyAllocFailure(void *arg) {
    (void)arg;
    SDL_Libretro* lr = SDL_Libretro_Create();
    bool ok;

    // SET_MEMORY_MAPS: the descriptor array is the first allocation.
    struct retro_memory_descriptor descs[1];
    SDL_zeroa(descs);
    descs[0].len = 16;
    struct retro_memory_map map = { descs, 1 };
    test_FailNthAllocation(1);
    ok = SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_MEMORY_MAPS, &map);
    test_RestoreAllocations();
    SDLTest_AssertCheck(!ok, "SET_MEMORY_MAPS fails when the copy can't be allocated");
    SDLTest_AssertCheck(lr->core.memoryMapDescriptors == NULL && lr->core.memoryMapDescriptorCount == 0, "SET_MEMORY_MAPS keeps no partial copy");
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_MEMORY_MAPS, &map) && lr->core.memoryMapDescriptorCount == 1, "SET_MEMORY_MAPS succeeds with memory");

    // SET_SUBSYSTEM_INFO: subsystem array (1st), then desc and ident, then the rom array (4th), then rom strings, then the memory array (7th).
    struct retro_subsystem_memory_info mem[] = { { "srm", 0x101 } };
    struct retro_subsystem_rom_info roms[] = { { "Rom", "gb", false, false, true, mem, 1 } };
    struct retro_subsystem_info subs[] = { { "Sub", "sub", roms, 1, 1 }, { NULL, NULL, NULL, 0, 0 } };
    const int subsFail[] = { 1, 4, 7 };
    for (unsigned i = 0; i < SDL_arraysize(subsFail); i++) {
        test_FailNthAllocation(subsFail[i]);
        ok = SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_SUBSYSTEM_INFO, subs);
        test_RestoreAllocations();
        SDLTest_AssertCheck(!ok, "SET_SUBSYSTEM_INFO fails when allocation %d fails", subsFail[i]);
        SDLTest_AssertCheck(lr->core.subsystems == NULL && lr->core.subsystemCount == 0, "SET_SUBSYSTEM_INFO keeps no partial copy after allocation %d fails", subsFail[i]);
    }
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_SUBSYSTEM_INFO, subs) && lr->core.subsystemCount == 1 &&
        lr->core.subsystems[0].num_roms == 1 && lr->core.subsystems[0].roms[0].num_memory == 1, "SET_SUBSYSTEM_INFO succeeds with memory");

    // SET_CONTROLLER_INFO: info array (1st), then the type array (2nd).
    struct retro_controller_description types[] = { { "Pad", RETRO_DEVICE_JOYPAD } };
    struct retro_controller_info ctrl[] = { { types, 1 }, { NULL, 0 } };
    const int ctrlFail[] = { 1, 2 };
    for (unsigned i = 0; i < SDL_arraysize(ctrlFail); i++) {
        test_FailNthAllocation(ctrlFail[i]);
        ok = SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CONTROLLER_INFO, ctrl);
        test_RestoreAllocations();
        SDLTest_AssertCheck(!ok, "SET_CONTROLLER_INFO fails when allocation %d fails", ctrlFail[i]);
        SDLTest_AssertCheck(lr->core.controllerInfo == NULL && lr->core.controllerInfoCount == 0, "SET_CONTROLLER_INFO keeps no partial copy after allocation %d fails", ctrlFail[i]);
    }
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CONTROLLER_INFO, ctrl) && lr->core.controllerInfoCount == 1 &&
        lr->core.controllerInfo[0].num_types == 1, "SET_CONTROLLER_INFO succeeds with memory");

    // SET_CONTENT_INFO_OVERRIDE: override array (1st), then the extensions string (2nd).
    struct retro_system_content_info_override overrides[] = { { "txt", false, true }, { NULL, false, false } };
    const int overrideFail[] = { 1, 2 };
    for (unsigned i = 0; i < SDL_arraysize(overrideFail); i++) {
        test_FailNthAllocation(overrideFail[i]);
        ok = SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CONTENT_INFO_OVERRIDE, overrides);
        test_RestoreAllocations();
        SDLTest_AssertCheck(!ok, "SET_CONTENT_INFO_OVERRIDE fails when allocation %d fails", overrideFail[i]);
        SDLTest_AssertCheck(lr->core.contentInfoOverrides == NULL && lr->core.contentInfoOverrideCount == 0, "SET_CONTENT_INFO_OVERRIDE keeps no partial copy after allocation %d fails", overrideFail[i]);
    }
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CONTENT_INFO_OVERRIDE, overrides) && lr->core.contentInfoOverrideCount == 1, "SET_CONTENT_INFO_OVERRIDE succeeds with memory");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

static int SDLCALL test_LoadGameFailure(void *arg) {
#if !defined(TEST_CORE_PATH) || !defined(TEST_CONTENT_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH or TEST_CONTENT_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    // A missing ".txt" file fails the load (the core wants the data buffer).
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, "definitely_missing.txt") == false,
        "LoadGame fails for a missing content file");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == false, "Game not ready after a failed load");

    // The partial content identity is reset: extension cleared, and the content
    // name falls back to the core-name default so GetSavePath still works.
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(lr), "") == 0,
        "Content extension cleared after a failed load");
    char path[256];
    SDLTest_AssertCheck(SDL_Libretro_GetSavePath(lr, ".srm", path, sizeof(path)) > 0,
        "GetSavePath still works (core-name default) after a failed load");
    SDLTest_AssertCheck(SDL_strstr(path, "test_core") != NULL,
        "Save path falls back to the core name, not the failed content: %s", path);

    // The context still works: a real load afterward succeeds.
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true,
        "LoadGame succeeds after a prior failure");

    // A load that can't work leaves the running game alone, whether the core
    // wants the bytes (.txt) or the path (.vfs).
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, "definitely_missing.txt") == false, "Missing data content fails");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Missing data content keeps the running game");
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, "definitely_missing.vfs") == false, "Missing full-path content fails");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Missing full-path content keeps the running game");
    SDLTest_AssertCheck(SDL_strstr(SDL_Libretro_GetGameName(lr), "test_content") != NULL, "The running game is still the same one");

    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_LoadGameIO(void *arg) {
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    // Invalid arguments are rejected (and the stream still closed).
    SDLTest_AssertCheck(SDL_Libretro_LoadGame_IO(lr, NULL, "x.txt", true) == false, "NULL stream rejected");
    const unsigned char bytes[] = { 0xDE, 0xAD, 0xBE, 0xEF };
    SDL_IOStream* io = SDL_IOFromConstMem(bytes, sizeof(bytes));
    SDLTest_AssertCheck(SDL_Libretro_LoadGame_IO(lr, io, NULL, true) == false, "NULL path rejected");

    // The ".txt" content is byte-oriented, so the stream is handed to the
    // core as a data buffer; the path is only the content identity.
    io = SDL_IOFromConstMem(bytes, sizeof(bytes));
    SDLTest_AssertCheck(SDL_Libretro_LoadGame_IO(lr, io, "virtual_game.txt", true) == true,
        "LoadGame_IO succeeds from a memory stream");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Game ready after IO load");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(lr), "txt") == 0,
        "Content extension comes from the virtual path");

    // The core copied the stream bytes into SAVE_RAM.
    size_t sramSize = 0;
    const unsigned char* sram = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(sram != NULL && sramSize >= sizeof(bytes), "SAVE_RAM available");
    if (sram && sramSize >= sizeof(bytes)) {
        SDLTest_AssertCheck(SDL_memcmp(sram, bytes, sizeof(bytes)) == 0, "Stream bytes reached the core");
    }

    // GET_GAME_INFO_EXT saw a data buffer with the txt override's persistence.
    const unsigned char* probe = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SYSTEM_RAM, NULL);
    SDLTest_AssertCheck(probe != NULL, "GET_GAME_INFO_EXT probe available");
    if (probe) {
        SDLTest_AssertCheck(SDL_strcmp((const char*)probe, "txt") == 0, "Core saw ext 'txt', got '%s'", (const char*)probe);
        SDLTest_AssertCheck(probe[16] == 1, "Content-info override kept the buffer persistent");
        SDLTest_AssertCheck(probe[17] == 1, "Core received a data buffer");
    }

    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_LoadGameIOFullpath(void *arg) {
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_SetSaveDirectory(lr, NULL);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    const char* saveDir = SDL_Libretro_GetSaveDirectory(lr);
    SDLTest_AssertCheck(saveDir != NULL, "Default save directory applied");

    // The ".vfs" override requires a full path, so the stream is spilled to
    // the "<save>/tmp" directory, loaded from there, and the file removed
    // again on unload. A file already at the natural name forces a
    // uniquified temp name, which must not leak into the content identity.
    char tmpDir[1024], keepPath[1024], spillPath[1024];
    SDL_snprintf(tmpDir, sizeof(tmpDir), "%s/tmp", saveDir ? saveDir : ".");
    SDL_snprintf(keepPath, sizeof(keepPath), "%s/test_io_content.vfs", tmpDir);
    SDL_snprintf(spillPath, sizeof(spillPath), "%s/test_io_content-1.vfs", tmpDir);
    SDL_CreateDirectory(tmpDir);
    SDL_RemovePath(spillPath);
    SDLTest_AssertCheck(SDL_SaveFile(keepPath, "KEEP", 4) == true, "Pre-existing temp file created");

    const unsigned char bytes[] = { 'V', 'F', 'S', 'D', 'A', 'T', 'A', '1' };
    SDL_IOStream* io = SDL_IOFromConstMem(bytes, sizeof(bytes));
    SDLTest_AssertCheck(SDL_Libretro_LoadGame_IO(lr, io, "some/dir/test_io_content.vfs", true) == true,
        "LoadGame_IO spills need_fullpath content to disk");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Game ready after spilled load");
    SDL_PathInfo info;
    SDLTest_AssertCheck(SDL_GetPathInfo(spillPath, &info) == true, "Spilled file exists in the temp directory while loaded");
    SDLTest_AssertCheck(SDL_strcmp(lr->core.contentTempPath, spillPath) == 0,
        "Temp path is '%s', got '%s'", spillPath, lr->core.contentTempPath);
    SDLTest_AssertCheck(SDL_strcmp(lr->core.contentPath, spillPath) == 0, "Core was handed the temp file");

    // The content identity comes from the path the caller gave.
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetGameName(lr), "test_io_content") == 0,
        "Game name from the original path, got '%s'", SDL_Libretro_GetGameName(lr));
    SDLTest_AssertCheck(SDL_strcmp(lr->core.contentDir, "some/dir") == 0,
        "Content dir from the original path, got '%s'", lr->core.contentDir);
    char srmPath[1024], expectedSrm[1024];
    SDL_Libretro_GetSavePath(lr, ".srm", srmPath, sizeof(srmPath));
    SDL_snprintf(expectedSrm, sizeof(expectedSrm), "%s/test_io_content.srm", saveDir ? saveDir : ".");
    SDLTest_AssertCheck(SDL_strcmp(srmPath, expectedSrm) == 0, "Save path is '%s', got '%s'", expectedSrm, srmPath);

    // The core received a path (no data buffer) and read it back through the VFS.
    const unsigned char* probe = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SYSTEM_RAM, NULL);
    SDLTest_AssertCheck(probe != NULL, "GET_GAME_INFO_EXT probe available");
    if (probe) {
        SDLTest_AssertCheck(SDL_strcmp((const char*)probe, "vfs") == 0, "Core saw ext 'vfs', got '%s'", (const char*)probe);
        SDLTest_AssertCheck(probe[17] == 0, "Core received a path, not a data buffer");
    }
#ifndef SDL_LIBRETRO_DISABLE_VFS
    size_t sramSize = 0;
    const unsigned char* sram = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(sram != NULL && sramSize >= sizeof(bytes), "SAVE_RAM available");
    if (sram && sramSize >= sizeof(bytes)) {
        SDLTest_AssertCheck(SDL_memcmp(sram, bytes, sizeof(bytes)) == 0, "Core read the spilled file via the VFS");
    }
#endif

    SDL_Libretro_UnloadGame(lr);
    SDLTest_AssertCheck(SDL_GetPathInfo(spillPath, &info) == false, "Spilled file removed on unload");
    SDLTest_AssertCheck(SDL_GetPathInfo(keepPath, &info) == true, "Pre-existing temp file untouched");
    SDL_RemovePath(keepPath);

    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

#ifdef TEST_CONTENT_ZIP_PATH
static int SDLCALL test_PhysFSLoadGameZip(void *arg) {
#if !defined(TEST_CORE_PATH) || !defined(TEST_CONTENT_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH or TEST_CONTENT_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    // The zip's base name matches the .txt inside; the loader mounts the
    // archive, picks it, and hands the extracted bytes to the core.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_CONTENT_ZIP_PATH) == true,
        "PhysFS_LoadGame succeeds with a zip");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Game ready after zip load");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(lr), "txt") == 0,
        "Content extension is the file inside the zip, got '%s'", SDL_Libretro_GetContentExtension(lr));

    // The core received the file's bytes, not the archive's.
    size_t expectedSize = 0;
    unsigned char* expected = (unsigned char*)SDL_LoadFile(TEST_CONTENT_PATH, &expectedSize);
    size_t sramSize = 0;
    const unsigned char* sram = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(expected != NULL && sram != NULL && sramSize >= expectedSize, "SAVE_RAM and expected content available");
    if (expected && sram && sramSize >= expectedSize) {
        SDLTest_AssertCheck(SDL_memcmp(sram, expected, expectedSize) == 0, "Extracted bytes reached the core");
    }
    SDL_free(expected);

    SDL_Libretro_Update(lr);
    SDL_Libretro_Update(lr);

    SDL_Libretro_PhysFS_Quit(lr);
    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

#ifdef TEST_CONTENT_7Z_PATH
static int SDLCALL test_PhysFSLoadGame7z(void *arg) {
#if !defined(TEST_CORE_PATH) || !defined(TEST_CONTENT_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH or TEST_CONTENT_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    // Any archive type PhysFS can mount loads like a .zip, through the plain
    // SDL_Libretro_LoadGame() too.
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_7Z_PATH) == true,
        "LoadGame succeeds with a 7z");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Game ready after 7z load");
    SDLTest_AssertCheck(SDL_strcmp(lr->physfsMountSource, TEST_CONTENT_7Z_PATH) == 0,
        "The 7z was mounted, got '%s'", lr->physfsMountSource);
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(lr), "txt") == 0,
        "Content extension is the file inside the 7z, got '%s'", SDL_Libretro_GetContentExtension(lr));

    // The core received the file's bytes, not the archive's.
    size_t expectedSize = 0;
    unsigned char* expected = (unsigned char*)SDL_LoadFile(TEST_CONTENT_PATH, &expectedSize);
    size_t sramSize = 0;
    const unsigned char* sram = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(expected != NULL && sram != NULL && sramSize >= expectedSize, "SAVE_RAM and expected content available");
    if (expected && sram && sramSize >= expectedSize) {
        SDLTest_AssertCheck(SDL_memcmp(sram, expected, expectedSize) == 0, "Extracted bytes reached the core");
    }
    SDL_free(expected);

    SDL_Libretro_Update(lr);
    SDL_Libretro_Update(lr);

    SDL_Libretro_PhysFS_Quit(lr);
    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}
#endif

static int SDLCALL test_PhysFSLoadGameZipFullpath(void *arg) {
#if !defined(TEST_CORE_PATH) || !defined(TEST_FULLPATH_ZIP_PATH) || !defined(TEST_CONTENT_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH, TEST_FULLPATH_ZIP_PATH, or TEST_CONTENT_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    // The zip holds a ".vfs" file, which requires a full path: the loader
    // passes the virtual path and the core reads it through the
    // PhysFS-backed VFS straight out of the mounted archive.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_FULLPATH_ZIP_PATH) == true,
        "PhysFS_LoadGame succeeds with a need_fullpath zip");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Game ready after fullpath zip load");
    SDLTest_AssertCheck(lr->core.usedVFS == true, "Core requested the VFS early");
    SDLTest_AssertCheck(lr->core.contentTempPath[0] == '\0',
        "Content served by its virtual path, not spilled to disk");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(lr), "vfs") == 0,
        "Content extension is the file inside the zip, got '%s'", SDL_Libretro_GetContentExtension(lr));

    // The zip holds "game.vfs", a name other archives share: the content, and
    // so its save files, are named after the archive instead.
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetGameName(lr), "test_fullpath") == 0,
        "Game name is the archive's, got '%s'", SDL_Libretro_GetGameName(lr));
    char srmPath[1024];
    SDL_Libretro_GetSavePath(lr, ".srm", srmPath, sizeof(srmPath));
    SDLTest_AssertCheck(SDL_strstr(srmPath, "test_fullpath.srm") != NULL && SDL_strstr(srmPath, "game.srm") == NULL,
        "Save path is keyed on the archive, got '%s'", srmPath);

    const unsigned char* probe = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SYSTEM_RAM, NULL);
    SDLTest_AssertCheck(probe != NULL, "GET_GAME_INFO_EXT probe available");
    if (probe) {
        SDLTest_AssertCheck(probe[17] == 0, "Core received a path, not a data buffer");
    }

    // A full-path core is handed a file, not an archive: GET_GAME_INFO_EXT
    // names the content after that file, whatever the save files are called.
    const struct retro_game_info_ext* ext = NULL;
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_GAME_INFO_EXT, &ext) == true && ext != NULL,
        "GET_GAME_INFO_EXT available");
    if (ext) {
        SDLTest_AssertCheck(ext->file_in_archive == false && ext->archive_path == NULL && ext->archive_file == NULL,
            "No archive reported to a full-path core");
        SDLTest_AssertCheck(ext->full_path != NULL && SDL_strcmp(ext->full_path, lr->core.contentPath) == 0,
            "full_path is the path the core was handed");
        SDLTest_AssertCheck(ext->name != NULL && SDL_strcmp(ext->name, "game") == 0,
            "name is the content file's base name, got '%s'", ext->name ? ext->name : "(null)");
    }

    // The core read the virtual path through the VFS; the bytes match the
    // file that was zipped up.
    size_t expectedSize = 0;
    unsigned char* expected = (unsigned char*)SDL_LoadFile(TEST_CONTENT_PATH, &expectedSize);
    size_t sramSize = 0;
    const unsigned char* sram = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(expected != NULL && sram != NULL && sramSize >= expectedSize, "SAVE_RAM and expected content available");
    if (expected && sram && sramSize >= expectedSize) {
        SDLTest_AssertCheck(SDL_memcmp(sram, expected, expectedSize) == 0, "Core read the zipped file via the PhysFS VFS");
    }
    SDL_free(expected);

    // A mode with neither READ nor WRITE opens nothing, not even from the archive.
    SDLTest_AssertCheck(lr->vfs_interface.open(lr->core.contentPath, 0, 0) == NULL,
        "PhysFS VFS open without READ or WRITE fails");

    SDL_Libretro_PhysFS_Quit(lr);
    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_PhysFSForeignMount(void *arg) {
#if !defined(TEST_CORE_PATH) || !defined(TEST_CONTENT_ZIP_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH or TEST_CONTENT_ZIP_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    // The application has the archive mounted already.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_Init(lr) == true, "PhysFS_Init succeeds");
    SDLTest_AssertCheck(SDL_PhysFS_Mount(TEST_CONTENT_ZIP_PATH, "app", true) == true, "Application mounts the zip");

    // PhysFS would report success without mounting anything: the load fails,
    // frees the stream's buffer, and leaves the application's mount alone.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame_IO(lr, SDL_IOFromFile(TEST_CONTENT_ZIP_PATH, "rb"), TEST_CONTENT_ZIP_PATH, true) == false,
        "PhysFS_LoadGame_IO fails for an archive mounted by someone else");
    SDLTest_AssertCheck(SDL_strstr(SDL_GetError(), "already mounted") != NULL, "Error names the cause, got '%s'", SDL_GetError());
    SDLTest_AssertCheck(lr->physfsMountSource[0] == '\0', "The foreign mount is not recorded as the context's");
    SDLTest_AssertCheck(SDL_PhysFS_GetMountPoint(TEST_CONTENT_ZIP_PATH) != NULL, "The application's mount survives a stream load");

    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_CONTENT_ZIP_PATH) == false,
        "PhysFS_LoadGame fails for an archive mounted by someone else");
    SDLTest_AssertCheck(lr->physfsMountSource[0] == '\0', "The foreign mount is still not recorded");
    SDLTest_AssertCheck(SDL_PhysFS_GetMountPoint(TEST_CONTENT_ZIP_PATH) != NULL, "The application's mount survives a path load");

#ifdef SDL_LIBRETRO_ENABLE_MENU
    // The menu's peek doesn't unmount it either.
    char inner[SDL_LIBRETRO_MAX_PATH];
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_PeekContent(lr, TEST_CONTENT_ZIP_PATH, "", inner, sizeof(inner)) == false,
        "PeekContent leaves an archive mounted by someone else alone");
    SDLTest_AssertCheck(SDL_PhysFS_GetMountPoint(TEST_CONTENT_ZIP_PATH) != NULL, "The application's mount survives a peek");
#endif

    // Once the application lets go of it, the archive loads as usual.
    SDLTest_AssertCheck(SDL_PhysFS_Unmount(TEST_CONTENT_ZIP_PATH) == true, "Application unmounts the zip");
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_CONTENT_ZIP_PATH) == true,
        "PhysFS_LoadGame succeeds once the archive is free");
    SDLTest_AssertCheck(SDL_strcmp(lr->physfsMountSource, TEST_CONTENT_ZIP_PATH) == 0,
        "Mount source is the zip, got '%s'", lr->physfsMountSource);

    SDL_Libretro_PhysFS_Quit(lr);
    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_PhysFSVFSNewer(void *arg) {
    (void)arg;
#if !defined(TEST_CORE_PATH) || !defined(TEST_FULLPATH_ZIP_PATH) || !defined(TEST_CONTENT_PATH) || defined(SDL_LIBRETRO_DISABLE_VFS)
    return TEST_SKIPPED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_FULLPATH_ZIP_PATH) == true, "PhysFS_LoadGame succeeds");

    // The PhysFS overrides still make up a whole v6 interface.
    const struct retro_vfs_interface* vfs = &lr->vfs_interface;
    struct retro_vfs_interface_info info = { 6, NULL };
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VFS_INTERFACE, &info) == true && info.required_interface_version == 6,
        "The PhysFS VFS is answered with v6, got v%u", info.required_interface_version);

    const char* entry = SDL_LIBRETRO_PHYSFS_MOUNT_POINT "/game.vfs";
    size_t expectedSize = 0;
    void* expected = SDL_LoadFile(TEST_CONTENT_PATH, &expectedSize);
    SDLTest_AssertCheck(expected != NULL, "Expected content available");

    // Archive entries are read-only, and stay that way.
    int64_t size = -1, mtime = -1;
    SDLTest_AssertCheck(vfs->stat_64(entry, &size) == (RETRO_VFS_STAT_IS_VALID | RETRO_VFS_STAT_IS_READONLY) && size == (int64_t)expectedSize,
        "stat_64 reports the archive entry read-only");
    SDLTest_AssertCheck(vfs->get_mtime(entry, &mtime) == 0 && mtime > 0, "get_mtime reports the entry's time, got %" SDL_PRIs64, mtime);
    SDLTest_AssertCheck(vfs->set_readonly(entry, 0) == -1, "set_readonly fails on an archive entry");
    SDLTest_AssertCheck(vfs->set_mtime(entry, 1000000000) == -1, "set_mtime fails on an archive entry");

    // dirent_stat stats the entry inside the archive.
    struct retro_vfs_dir_handle* d = vfs->opendir(SDL_LIBRETRO_PHYSFS_MOUNT_POINT, false);
    SDLTest_AssertCheck(d != NULL && vfs->readdir(d) == true, "The mount point lists an entry");
    if (d) {
        int64_t entrySize = -1, entryTime = -1;
        SDLTest_AssertCheck(SDL_strcmp(vfs->dirent_get_name(d), "game.vfs") == 0, "The entry is game.vfs");
        SDLTest_AssertCheck(vfs->dirent_stat(d, &entrySize, &entryTime) == (RETRO_VFS_STAT_IS_VALID | RETRO_VFS_STAT_IS_READONLY),
            "dirent_stat reports the archive entry read-only");
        SDLTest_AssertCheck(entrySize == (int64_t)expectedSize && entryTime == mtime, "dirent_stat reports the entry's size and time");
        vfs->closedir(d);
    }

    // There is no descriptor behind an archive entry: the core seeks and reads.
    struct retro_vfs_file_handle* h = vfs->open(entry, RETRO_VFS_FILE_ACCESS_READ, 0);
    char buf[4];
    SDLTest_AssertCheck(h != NULL && vfs->read_at(h, buf, sizeof(buf), 0) == -1, "read_at fails on an archive entry");
    SDLTest_AssertCheck(h != NULL && vfs->write_at(h, "a", 1, 0) == -1, "write_at fails on an archive entry");
    SDLTest_AssertCheck(h != NULL && vfs->read(h, buf, sizeof(buf)) == (int64_t)sizeof(buf), "read still works on it");
    if (h) vfs->close(h);

    // An entry can be copied out of the archive, but not onto itself.
    char dst[1024];
    SDL_snprintf(dst, sizeof(dst), "%stest_physfs_copy.bin", SDL_GetBasePath());
    SDL_RemovePath(dst);
    SDLTest_AssertCheck(vfs->copy_begin(entry, entry, RETRO_VFS_COPY_OVERWRITE) == NULL, "copy_begin of an entry onto itself fails");
    struct retro_vfs_copy_handle* copy = vfs->copy_begin(entry, dst, 0);
    int64_t done = -1, total = -1;
    SDLTest_AssertCheck(copy != NULL && vfs->copy_step(copy, 0, &done, &total) == RETRO_VFS_COPY_DONE, "The entry copies out of the archive");
    SDLTest_AssertCheck(done == (int64_t)expectedSize && total == (int64_t)expectedSize, "The whole entry was copied");
    SDLTest_AssertCheck(vfs->copy_close(copy) == 0, "copy_close reports the finished copy");
    size_t copiedSize = 0;
    void* copied = SDL_LoadFile(dst, &copiedSize);
    SDLTest_AssertCheck(copied != NULL && expected != NULL && copiedSize == expectedSize && SDL_memcmp(copied, expected, expectedSize) == 0,
        "The copy matches the zipped file");
    SDL_free(copied);
    SDL_free(expected);
    SDL_RemovePath(dst);

    SDL_Libretro_PhysFS_Quit(lr);
    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_PhysFSBlockExtract(void *arg) {
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);

    SDLTest_AssertCheck(SDL_Libretro_GetBlockExtract(NULL) == false, "GetBlockExtract(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_GetBlockExtract(lr) == false, "GetBlockExtract false with no core");

    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDLTest_AssertCheck(SDL_Libretro_GetBlockExtract(lr) == false, "Test core does not block extraction");

    // A block_extract core receives the raw archive, not the contents.
    lr->core.blockExtract = true;
    SDLTest_AssertCheck(SDL_Libretro_GetBlockExtract(lr) == true, "GetBlockExtract reflects the core flag");
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_CONTENT_ZIP_PATH) == true,
        "PhysFS_LoadGame with block_extract succeeds");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(lr), "zip") == 0,
        "Content extension stays 'zip', got '%s'", SDL_Libretro_GetContentExtension(lr));
    size_t sramSize = 0;
    const unsigned char* sram = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(sram != NULL && sramSize >= 2, "SAVE_RAM available");
    if (sram && sramSize >= 2) {
        SDLTest_AssertCheck(sram[0] == 'P' && sram[1] == 'K', "Core received the raw zip (PK magic)");
    }

    SDL_Libretro_PhysFS_Quit(lr);
    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_PhysFSNonZip(void *arg) {
#if !defined(TEST_CORE_PATH) || !defined(TEST_CONTENT_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH or TEST_CONTENT_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    // Non-archive content passes straight through to the plain loader.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_CONTENT_PATH) == true,
        "PhysFS_LoadGame passes non-zip content through");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(lr), "txt") == 0,
        "Content extension is 'txt', got '%s'", SDL_Libretro_GetContentExtension(lr));
    const struct retro_game_info_ext* ext = NULL;
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_GAME_INFO_EXT, &ext) == true && ext != NULL,
        "GET_GAME_INFO_EXT available");
    if (ext) {
        SDLTest_AssertCheck(ext->file_in_archive == false && ext->archive_path == NULL && ext->archive_file == NULL,
            "No archive reported for plain content");
        SDLTest_AssertCheck(ext->full_path != NULL && SDL_strcmp(ext->full_path, TEST_CONTENT_PATH) == 0,
            "full_path is the content file, got '%s'", ext->full_path ? ext->full_path : "(null)");
        SDLTest_AssertCheck(ext->name != NULL && SDL_strcmp(ext->name, "test_content") == 0,
            "name is the content file's base name, got '%s'", ext->name ? ext->name : "(null)");
        SDLTest_AssertCheck(ext->dir != NULL && SDL_strncmp(ext->dir, TEST_CONTENT_PATH, SDL_strlen(ext->dir)) == 0 &&
            SDL_strcmp(TEST_CONTENT_PATH + SDL_strlen(ext->dir), "/test_content.txt") == 0,
            "dir is the content file's directory, got '%s'", ext->dir ? ext->dir : "(null)");
    }
    SDL_Libretro_UnloadGame(lr);

    // So does a content-less load.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, NULL) == true,
        "PhysFS_LoadGame passes NULL content through");

    SDL_Libretro_PhysFS_Quit(lr);
    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_PhysFSLoadGameIO(void *arg) {
#if !defined(TEST_CORE_PATH) || !defined(TEST_CONTENT_PATH) || !defined(TEST_FULLPATH_ZIP_PATH) || !defined(TEST_CONTENT_ZIP_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH, TEST_CONTENT_PATH, TEST_FULLPATH_ZIP_PATH, or TEST_CONTENT_ZIP_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    // Invalid arguments fail cleanly, closing the stream when asked.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame_IO(lr, NULL, "x.zip", true) == false, "NULL stream rejected");
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame_IO(lr, SDL_IOFromFile(TEST_CONTENT_ZIP_PATH, "rb"), NULL, true) == false,
        "NULL path rejected");
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame_IO(NULL, SDL_IOFromFile(TEST_CONTENT_ZIP_PATH, "rb"), "x.zip", true) == false,
        "NULL context rejected");

    // A zip stream is mounted and the content inside handed to the core.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame_IO(lr, SDL_IOFromFile(TEST_CONTENT_ZIP_PATH, "rb"), TEST_CONTENT_ZIP_PATH, true) == true,
        "PhysFS_LoadGame_IO succeeds with a zip stream");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Game ready after zip stream load");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(lr), "txt") == 0,
        "Content extension is the file inside the zip, got '%s'", SDL_Libretro_GetContentExtension(lr));
    SDLTest_AssertCheck(SDL_strcmp(lr->physfsMountSource, TEST_CONTENT_ZIP_PATH) == 0,
        "Mount source is the stream's path, got '%s'", lr->physfsMountSource);

    // An archive read from a stream may not exist on disk, so the core isn't
    // pointed at one.
    const struct retro_game_info_ext* ext = NULL;
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_GAME_INFO_EXT, &ext) == true && ext != NULL,
        "GET_GAME_INFO_EXT available");
    if (ext) {
        SDLTest_AssertCheck(ext->file_in_archive == false && ext->archive_path == NULL && ext->archive_file == NULL,
            "No archive reported for a zip stream");
        SDLTest_AssertCheck(ext->name != NULL && SDL_strcmp(ext->name, "test_content") == 0,
            "name is the content file's base name, got '%s'", ext->name ? ext->name : "(null)");
    }

    size_t expectedSize = 0;
    unsigned char* expected = (unsigned char*)SDL_LoadFile(TEST_CONTENT_PATH, &expectedSize);
    size_t sramSize = 0;
    const unsigned char* sram = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(expected != NULL && sram != NULL && sramSize >= expectedSize, "SAVE_RAM and expected content available");
    if (expected && sram && sramSize >= expectedSize) {
        SDLTest_AssertCheck(SDL_memcmp(sram, expected, expectedSize) == 0, "Extracted bytes reached the core");
    }
    SDL_free(expected);

    // The mount outlives the stream and its memory: a need_fullpath zip read
    // from a memory stream that's freed afterwards is still served by the VFS.
    size_t zipSize = 0;
    void* zip = SDL_LoadFile(TEST_FULLPATH_ZIP_PATH, &zipSize);
    SDLTest_AssertCheck(zip != NULL, "Fullpath zip read into memory");
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame_IO(lr, SDL_IOFromConstMem(zip, zipSize), "memory/fullpath.zip", true) == true,
        "PhysFS_LoadGame_IO succeeds with a need_fullpath zip in memory");
    SDL_free(zip);
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(lr), "vfs") == 0,
        "Content extension is the file inside the zip, got '%s'", SDL_Libretro_GetContentExtension(lr));
    SDLTest_AssertCheck(SDL_PhysFS_GetPathInfo(lr->core.contentPath, NULL) == true,
        "Content still readable from the mount after the stream is gone");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetGameName(lr), "fullpath") == 0,
        "Game name is the archive stream's, got '%s'", SDL_Libretro_GetGameName(lr));
    SDL_Libretro_UnloadGame(lr);
    SDLTest_AssertCheck(lr->physfsMountSource[0] == '\0', "Unloading the game unmounts the archive");

    // Non-archive streams pass straight through to SDL_Libretro_LoadGame_IO().
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame_IO(lr, SDL_IOFromFile(TEST_CONTENT_PATH, "rb"), TEST_CONTENT_PATH, true) == true,
        "PhysFS_LoadGame_IO passes non-zip content through");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(lr), "txt") == 0,
        "Content extension is 'txt', got '%s'", SDL_Libretro_GetContentExtension(lr));
    SDLTest_AssertCheck(lr->physfsMountSource[0] == '\0', "Nothing mounted for non-zip content");

    // closeio=false leaves the stream open for the caller.
    SDL_IOStream* io = SDL_IOFromFile(TEST_CONTENT_ZIP_PATH, "rb");
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame_IO(lr, io, TEST_CONTENT_ZIP_PATH, false) == true,
        "PhysFS_LoadGame_IO succeeds without closing the stream");
    SDLTest_AssertCheck(SDL_SeekIO(io, 0, SDL_IO_SEEK_SET) == 0, "Stream still usable after closeio=false");
    SDL_CloseIO(io);

    SDL_Libretro_PhysFS_Quit(lr);
    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_PhysFSPickPriority(void *arg) {
#if !defined(TEST_CORE_PATH) || !defined(TEST_PRIORITY_ZIP_PATH) || !defined(TEST_DISC_ZIP_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH, TEST_PRIORITY_ZIP_PATH, or TEST_DISC_ZIP_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    // test_priority.zip holds "aaa.txt" and "test_priority.txt"; the entry
    // whose base name matches the archive's must win over the other
    // extension-valid candidate.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_PRIORITY_ZIP_PATH) == true,
        "PhysFS_LoadGame succeeds with the priority zip");
    size_t sramSize = 0;
    const char* sram = (const char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(sram != NULL && sramSize >= 13, "SAVE_RAM available");
    if (sram && sramSize >= 13) {
        SDLTest_AssertCheck(SDL_memcmp(sram, "PRIORITY PICK", 13) == 0,
            "Base-name match beats the other candidate, got '%.13s'", sram);
    }

#ifdef TEST_BASENAME_ZIP_PATH
    // test_basename.zip holds "test_basename.nfo" and "test_basename.txt"; the
    // .nfo sorts first and matches the archive's base name, but the core can't
    // load it.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_BASENAME_ZIP_PATH) == true,
        "PhysFS_LoadGame succeeds with the base-name zip");
    sram = (const char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(sram != NULL && sramSize >= 13 && SDL_memcmp(sram, "BASENAME PICK", 13) == 0,
        "Base-name match skips an extension the core can't load, got '%.14s'", sram ? sram : "");
#endif

#ifdef TEST_JUNK_ZIP_PATH
    // test_junk.zip holds "__MACOSX/._zelda.txt" and "._zelda.txt", which both
    // sort before the "zelda.txt" beside them.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_JUNK_ZIP_PATH) == true, "PhysFS_LoadGame succeeds with the junk zip");
    sram = (const char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(sram != NULL && sramSize >= 9 && SDL_memcmp(sram, "ROOT PICK", 9) == 0, "Content beats the macOS clutter, got '%.16s'", sram ? sram : "");
#endif

    // test_disc.zip holds "data.txt" and "disc.cue"; the core supports "cue",
    // so the disc metadata must win over the plain candidate.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_DISC_ZIP_PATH) == true,
        "PhysFS_LoadGame succeeds with the disc zip");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(lr), "cue") == 0,
        "Cue sheet picked over the plain candidate, got '%s'", SDL_Libretro_GetContentExtension(lr));
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetGameName(lr), "test_disc") == 0,
        "Game name is the archive's, not the cue sheet's, got '%s'", SDL_Libretro_GetGameName(lr));
    sram = (const char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(sram != NULL && sramSize >= 14, "SAVE_RAM available");
    if (sram && sramSize >= 14) {
        SDLTest_AssertCheck(SDL_memcmp(sram, "CUE SHEET PICK", 14) == 0,
            "Cue sheet bytes reached the core, got '%.14s'", sram);
    }

    SDL_Libretro_PhysFS_Quit(lr);
    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_PhysFSNestedDir(void *arg) {
#if !defined(TEST_CORE_PATH) || !defined(TEST_NESTED_ZIP_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH or TEST_NESTED_ZIP_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    // test_nested.zip only holds "sub/dir/nested.txt"; the recursive search
    // must find it.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_NESTED_ZIP_PATH) == true,
        "PhysFS_LoadGame finds content in a subdirectory");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(lr), "txt") == 0,
        "Content extension is 'txt', got '%s'", SDL_Libretro_GetContentExtension(lr));
    size_t sramSize = 0;
    const char* sram = (const char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(sram != NULL && sramSize >= 11, "SAVE_RAM available");
    if (sram && sramSize >= 11) {
        SDLTest_AssertCheck(SDL_memcmp(sram, "NESTED PICK", 11) == 0,
            "Nested bytes reached the core, got '%.11s'", sram);
    }

    // A byte-oriented core is told the content sits in an archive: named after
    // the archive, in the archive's directory, with the file's path inside it.
    const struct retro_game_info_ext* ext = NULL;
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_GAME_INFO_EXT, &ext) == true && ext != NULL,
        "GET_GAME_INFO_EXT available");
    if (ext) {
        char zipDir[1024];
        SDL_strlcpy(zipDir, TEST_NESTED_ZIP_PATH, sizeof(zipDir));
        char* slash = SDL_strrchr(zipDir, '/');
        if (slash) *slash = '\0';
        SDLTest_AssertCheck(ext->file_in_archive == true, "file_in_archive set for a zip loaded from a path");
        SDLTest_AssertCheck(ext->archive_path != NULL && SDL_strcmp(ext->archive_path, TEST_NESTED_ZIP_PATH) == 0,
            "archive_path is the zip, got '%s'", ext->archive_path ? ext->archive_path : "(null)");
        SDLTest_AssertCheck(ext->archive_file != NULL && SDL_strcmp(ext->archive_file, "sub/dir/nested.txt") == 0,
            "archive_file is the path inside the zip, got '%s'", ext->archive_file ? ext->archive_file : "(null)");
        SDLTest_AssertCheck(ext->dir != NULL && SDL_strcmp(ext->dir, zipDir) == 0,
            "dir is the zip's directory, got '%s'", ext->dir ? ext->dir : "(null)");
        SDLTest_AssertCheck(ext->name != NULL && SDL_strcmp(ext->name, "test_nested") == 0,
            "name is the zip's base name, got '%s'", ext->name ? ext->name : "(null)");
        SDLTest_AssertCheck(ext->ext != NULL && SDL_strcmp(ext->ext, "txt") == 0,
            "ext is the inner file's, got '%s'", ext->ext ? ext->ext : "(null)");
    }

    SDL_Libretro_PhysFS_Quit(lr);
    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_PhysFSLoadSecondZip(void *arg) {
#if !defined(TEST_CORE_PATH) || !defined(TEST_SECOND_ZIP_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH or TEST_SECOND_ZIP_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    // Load zip A, then zip B on the same core without unloading in between.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_CONTENT_ZIP_PATH) == true,
        "First zip loads");
    SDLTest_AssertCheck(SDL_strcmp(lr->physfsMountSource, TEST_CONTENT_ZIP_PATH) == 0,
        "Mount source is the first zip");

    // B holds need_fullpath content served by its virtual path, so the core
    // can only read it if B is still mounted when retro_load_game runs.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_SECOND_ZIP_PATH) == true,
        "Second zip loads over the first");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Game ready after second zip load");
    SDLTest_AssertCheck(SDL_strcmp(lr->physfsMountSource, TEST_SECOND_ZIP_PATH) == 0,
        "Mount source is the second zip, got '%s'", lr->physfsMountSource);

    const char expected[] = "SECOND ZIP PICK";
    size_t sramSize = 0;
    const unsigned char* sram = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(sram != NULL && sramSize >= sizeof(expected) - 1, "SAVE_RAM available");
    if (sram && sramSize >= sizeof(expected) - 1) {
        SDLTest_AssertCheck(SDL_memcmp(sram, expected, sizeof(expected) - 1) == 0,
            "Core read the second zip's file via the PhysFS VFS");
    }

    // PhysFS won't unmount an archive with a file still open. The next
    // archive must then fail to load, rather than load the stale one's files.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_CONTENT_ZIP_PATH) == true, "First zip loads again");
    SDL_IOStream* held = SDL_PhysFS_IOFromFile(SDL_LIBRETRO_PHYSFS_MOUNT_POINT "/test_content.txt", NULL);
    SDLTest_AssertCheck(held != NULL, "Opened a file in the mounted archive");
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_SECOND_ZIP_PATH) == false, "Loading over an archive that can't be unmounted fails");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == false, "No game is loaded after the failed load");
    SDLTest_AssertCheck(SDL_strcmp(lr->physfsMountSource, TEST_CONTENT_ZIP_PATH) == 0, "The stale mount is still on record, got '%s'", lr->physfsMountSource);
    if (held) SDL_CloseIO(held);
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_SECOND_ZIP_PATH) == true, "The next archive loads once the file is closed");
    SDLTest_AssertCheck(SDL_strcmp(lr->physfsMountSource, TEST_SECOND_ZIP_PATH) == 0, "Mount source is the second zip again, got '%s'", lr->physfsMountSource);
    sram = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(sram != NULL && sramSize >= sizeof(expected) - 1 && SDL_memcmp(sram, expected, sizeof(expected) - 1) == 0, "Core read the second zip's file, not the stale archive's");

    // An archive path too long to keep on record couldn't be unmounted again.
    char* longPath = (char*)SDL_malloc(SDL_LIBRETRO_MAX_PATH + 8);
    if (longPath) {
        SDL_memset(longPath, 'a', SDL_LIBRETRO_MAX_PATH);
        SDL_strlcpy(longPath + SDL_LIBRETRO_MAX_PATH, ".zip", 8);
        SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, longPath) == false, "An over-long archive path is rejected");
        SDLTest_AssertCheck(lr->physfsMountSource[0] == '\0', "Nothing is mounted for an over-long archive path");
        SDL_free(longPath);
    }

    SDL_Libretro_PhysFS_Quit(lr);
    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_PhysFSSpillFallback(void *arg) {
#if !defined(TEST_CORE_NOVFS_PATH) || !defined(TEST_FULLPATH_ZIP_PATH) || !defined(TEST_CONTENT_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_NOVFS_PATH, TEST_FULLPATH_ZIP_PATH, or TEST_CONTENT_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);

    // Opt into the default save directory (<pref>/saves) before loading the
    // core, so LoadCore creates it; the spill lands there.
    SDL_Libretro_SetSaveDirectory(lr, NULL);
    const char* saveDir = SDL_Libretro_GetSaveDirectory(lr);
    SDLTest_AssertCheck(saveDir != NULL, "SetSaveDirectory(NULL) applies the pref-path default");

    // This core build skips the early GET_VFS_INTERFACE probe, so the loader
    // must not hand it a virtual path.
    SDL_Libretro_LoadCore(lr, TEST_CORE_NOVFS_PATH);
    SDLTest_AssertCheck(lr->core.usedVFS == false, "Core has not requested the VFS before load");
    SDLTest_AssertCheck(SDL_GetPathInfo(saveDir, NULL) == true, "LoadCore created the default save directory");

    // A directory already sitting at the extraction's name was left behind by
    // a run that didn't unload its game: it's replaced, not extracted beside.
    char staleDir[1024], stalePath[1024], extractDir[1024], extractedPath[1024];
    SDL_snprintf(staleDir, sizeof(staleDir), "%s/tmp/test_fullpath/stale", saveDir);
    SDL_snprintf(stalePath, sizeof(stalePath), "%s/stale.txt", staleDir);
    SDL_snprintf(extractDir, sizeof(extractDir), "%s/tmp/test_fullpath/", saveDir);
    SDL_snprintf(extractedPath, sizeof(extractedPath), "%sgame.vfs", extractDir);
    SDL_CreateDirectory(staleDir);
    SDLTest_AssertCheck(SDL_SaveFile(stalePath, "STALE", 5) == true, "Leftover 'test_fullpath' directory created");

    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_FULLPATH_ZIP_PATH) == true,
        "PhysFS_LoadGame succeeds for a full-path core that doesn't use the VFS");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Game ready after extraction load");
    SDLTest_AssertCheck(SDL_strcmp(lr->core.contentTempDir, extractDir) == 0,
        "Extraction reused the leftover directory: %s", lr->core.contentTempDir);
    SDLTest_AssertCheck(SDL_GetPathInfo(staleDir, NULL) == false, "Leftover files were removed");
    SDLTest_AssertCheck(SDL_GetPathInfo(extractedPath, NULL) == true, "Content was extracted to a real file, not served virtually");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetGameName(lr), "test_fullpath") == 0,
        "Game name is the archive's, got '%s'", SDL_Libretro_GetGameName(lr));
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(lr), "vfs") == 0,
        "Content extension is the file inside the zip, got '%s'", SDL_Libretro_GetContentExtension(lr));

    // The core read the spilled file; the bytes match the file that was zipped.
    size_t expectedSize = 0;
    unsigned char* expected = (unsigned char*)SDL_LoadFile(TEST_CONTENT_PATH, &expectedSize);
    size_t sramSize = 0;
    const unsigned char* sram = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(expected != NULL && sram != NULL && sramSize >= expectedSize, "SAVE_RAM and expected content available");
    if (expected && sram && sramSize >= expectedSize) {
        SDLTest_AssertCheck(SDL_memcmp(sram, expected, expectedSize) == 0, "Core read the spilled file");
    }
    SDL_free(expected);

    SDL_Libretro_UnloadGame(lr);
    SDLTest_AssertCheck(SDL_GetPathInfo(extractDir, NULL) == false, "Extracted archive removed on unload");

#ifdef TEST_SIBLINGS_ZIP_PATH
    // Content that refers to other files in the archive finds them, like a
    // .cue sheet's tracks, here in a subdirectory. Reload the core, since
    // loading path-only content had it ask for the VFS.
    SDL_Libretro_LoadCore(lr, TEST_CORE_NOVFS_PATH);
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_SIBLINGS_ZIP_PATH) == true,
        "PhysFS_LoadGame succeeds with content beside other files");
    char siblingPath[1024];
    SDL_snprintf(siblingPath, sizeof(siblingPath), "%sdata/track.bin", lr->core.contentTempDir);
    size_t siblingSize = 0;
    char* sibling = (char*)SDL_LoadFile(siblingPath, &siblingSize);
    SDLTest_AssertCheck(sibling && siblingSize == 5 && SDL_memcmp(sibling, "TRACK", 5) == 0,
        "The rest of the archive was extracted beside the content: %s", siblingPath);
    SDL_free(sibling);
    char siblingsDir[1024];
    SDL_strlcpy(siblingsDir, lr->core.contentTempDir, sizeof(siblingsDir));
    SDL_Libretro_UnloadGame(lr);
    SDLTest_AssertCheck(SDL_GetPathInfo(siblingsDir, NULL) == false, "The whole extracted tree is removed on unload");
#endif

#ifdef TEST_FOPEN_ZIP_PATH
    // A core that asked for the VFS may still open files itself: when it can't
    // load the virtual path, the archive is extracted and the load retried.
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDLTest_AssertCheck(lr->core.usedVFS == true, "Core requested the VFS early");
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_FOPEN_ZIP_PATH) == true,
        "PhysFS_LoadGame falls back to extraction when the virtual path fails to load");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Game ready after the retry");
    SDLTest_AssertCheck(lr->core.contentTempDir[0] != '\0' && SDL_GetPathInfo(lr->core.contentPath, NULL) == true,
        "Content was loaded from the extracted file: %s", lr->core.contentPath);
    SDLTest_AssertCheck(SDL_strcmp(lr->physfsMountSource, TEST_FOPEN_ZIP_PATH) == 0, "The archive stays mounted");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetGameName(lr), "test_fopen") == 0,
        "Game name is the archive's, got '%s'", SDL_Libretro_GetGameName(lr));
    sram = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(sram != NULL && sramSize >= 10 && SDL_memcmp(sram, "FOPEN PICK", 10) == 0,
        "Core read the extracted file with stdio");
    char fopenDir[1024];
    SDL_strlcpy(fopenDir, lr->core.contentTempDir, sizeof(fopenDir));
    SDL_Libretro_UnloadGame(lr);
    SDLTest_AssertCheck(SDL_GetPathInfo(fopenDir, NULL) == false, "Extracted archive removed on unload");
    SDLTest_AssertCheck(lr->physfsMountSource[0] == '\0', "Unloading the game unmounts the archive");
#endif

    SDL_Libretro_PhysFS_Quit(lr);
    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}
static int SDLCALL test_PhysFSBlockExtractLibrary(void *arg) {
#if !defined(TEST_CORE_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    const char* dir = "/tmp/sdl_libretro_block_extract_cores";
    test_RemoveCoreDir(dir);
    SDL_CreateDirectory(dir);

    // "Arcade" sorts first and claims zips; "Text" handles what's inside.
    char arcade[SDL_LIBRETRO_MAX_PATH], text[SDL_LIBRETRO_MAX_PATH];
    SDL_snprintf(arcade, sizeof(arcade), "%s/arcade%s", dir, SDL_LIBRETRO_CORE_EXTENSION);
    SDL_snprintf(text, sizeof(text), "%s/text%s", dir, SDL_LIBRETRO_CORE_EXTENSION);
    SDL_CopyFile(TEST_CORE_PATH, arcade);
    SDL_CopyFile(TEST_CORE_PATH, text);
    test_WriteCoreInfo(dir, "arcade", "Arcade", "zip", "block_extract = \"true\"\n");
    test_WriteCoreInfo(dir, "text", "Text", "txt", NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetCoreDirectory(lr, dir);
    SDLTest_AssertCheck(lr->coreLibraryCount == 2 && lr->coreLibrary[0].block_extract, "Library holds the block_extract core first");

    // No core loaded: the block_extract zip core gets the raw archive.
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_ZIP_PATH) == true, "LoadGame with a block_extract library core succeeds");
    SDLTest_AssertCheck(SDL_strcmp(lr->core.corePath, arcade) == 0, "The block_extract core was loaded, got '%s'", lr->core.corePath);
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(lr), "zip") == 0,
        "Content extension stays 'zip', got '%s'", SDL_Libretro_GetContentExtension(lr));
    size_t sramSize = 0;
    const unsigned char* sram = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(sram && sramSize >= 2 && sram[0] == 'P' && sram[1] == 'K', "Core received the raw zip (PK magic)");
    SDLTest_AssertCheck(lr->physfsMountSource[0] == '\0', "The archive was not mounted");
    SDL_Libretro_UnloadCore(lr);

#ifdef TEST_CONTENT_ZIP_PATH
    // So does a zip stream, read out of the mounted buffer before unmounting.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame_IO(lr, SDL_IOFromFile(TEST_CONTENT_ZIP_PATH, "rb"), TEST_CONTENT_ZIP_PATH, true) == true,
        "PhysFS_LoadGame_IO with a block_extract library core succeeds");
    SDLTest_AssertCheck(SDL_strcmp(lr->core.corePath, arcade) == 0, "The block_extract core was loaded, got '%s'", lr->core.corePath);
    sram = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(sram && sramSize >= 2 && sram[0] == 'P' && sram[1] == 'K', "Core received the raw zip stream (PK magic)");
    SDLTest_AssertCheck(lr->physfsMountSource[0] == '\0', "The zip stream was not left mounted");

    // A loaded block_extract core gets the raw stream without a mount.
    lr->core.blockExtract = true;
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame_IO(lr, SDL_IOFromFile(TEST_CONTENT_ZIP_PATH, "rb"), TEST_CONTENT_ZIP_PATH, true) == true,
        "PhysFS_LoadGame_IO with a loaded block_extract core succeeds");
    sram = (const unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sramSize);
    SDLTest_AssertCheck(sram && sramSize >= 2 && sram[0] == 'P' && sram[1] == 'K', "Loaded core received the raw zip stream (PK magic)");
    SDLTest_AssertCheck(lr->physfsMountSource[0] == '\0', "The zip stream was not mounted");
    SDL_Libretro_UnloadCore(lr);
#endif

    // Without block_extract, the archive is still mounted and its content picked.
    test_WriteCoreInfo(dir, "arcade", "Arcade", "zip", NULL);
    SDL_Libretro_SetCoreDirectory(lr, dir);
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_ZIP_PATH) == true, "LoadGame without block_extract succeeds");
    SDLTest_AssertCheck(SDL_strcmp(lr->core.corePath, text) == 0, "The core for the content inside was loaded, got '%s'", lr->core.corePath);
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(lr), "txt") == 0,
        "Content extension is the file inside the zip, got '%s'", SDL_Libretro_GetContentExtension(lr));

    SDL_Libretro_PhysFS_Quit(lr);
    SDL_Libretro_Destroy(lr);
    test_RemoveCoreDir(dir);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

/* An application VFS with its own open() and size(), counting opens. */
static int test_appVFSOpenCalls = 0;
static struct retro_vfs_file_handle* test_AppVFSOpen(const char* path, unsigned mode, unsigned hints) {
    test_appVFSOpenCalls++;
    return SDL_Libretro_VFS_Open(path, mode, hints);
}
static int64_t test_AppVFSSize(struct retro_vfs_file_handle* stream) {
    return SDL_Libretro_VFS_Size(stream);
}

static int SDLCALL test_PhysFSLeavesAppVFS(void *arg) {
    (void)arg;
#if !defined(TEST_CONTENT_PATH)
    SDLTest_AssertCheck(false, "TEST_CONTENT_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_Libretro* lr = SDL_Libretro_Create();
    struct retro_vfs_interface app = {0};
    app.open = test_AppVFSOpen;
    app.size = test_AppVFSSize;
    SDL_Libretro_SetVFS(lr, &app);
    test_appVFSOpenCalls = 0;

    // PhysFS leaves the application's open alone, and only overrides what is
    // still the SDL VFS's own.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_Init(lr) == true, "PhysFS_Init succeeds");
    SDLTest_AssertCheck(lr->vfs_interface.open == test_AppVFSOpen, "The app's open is kept");
    SDLTest_AssertCheck(lr->vfs_interface.size == test_AppVFSSize, "The app's size is kept");
    SDLTest_AssertCheck(lr->vfs_interface.stat_64 == SDL_Libretro_PhysFS_VFS_Stat64, "The SDL VFS's stat is overridden");
    struct retro_vfs_file_handle* h = lr->vfs_interface.open(TEST_CONTENT_PATH, RETRO_VFS_FILE_ACCESS_READ, 0);
    SDLTest_AssertCheck(h != NULL && test_appVFSOpenCalls == 1, "Opens reach the app's VFS");
    lr->vfs_interface.close(h);

    // Quitting leaves the application's VFS as it was.
    SDL_Libretro_PhysFS_Quit(lr);
    SDLTest_AssertCheck(lr->vfs_interface.open == test_AppVFSOpen, "App open kept after PhysFS_Quit");
    SDLTest_AssertCheck(lr->vfs_interface.stat_64 == SDL_Libretro_VFS_Stat64, "SDL stat restored after PhysFS_Quit");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

#endif /* TEST_CONTENT_ZIP_PATH */

/* SRAM auto-save loads the game's .srm on load and writes it on unload. */
static int SDLCALL test_SRAMAutoSave(void *arg) {
    (void)arg;
#if !defined(TEST_CORE_PATH) || !defined(TEST_CONTENT_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH or TEST_CONTENT_PATH not defined");
    return TEST_COMPLETED;
#else
    char saveDir[1024], srmPath[1024];
    SDL_snprintf(saveDir, sizeof(saveDir), "%ssram_autosave_test", SDL_GetBasePath());
    SDL_snprintf(srmPath, sizeof(srmPath), "%s/test_content.srm", saveDir);
    SDL_RemovePath(srmPath);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDLTest_AssertCheck(SDL_Libretro_GetSRAMAutoSave(lr) == false, "SRAM auto-save starts off");
    SDL_Libretro_SetSRAMAutoSave(lr, true);
    SDLTest_AssertCheck(SDL_Libretro_GetSRAMAutoSave(lr) == true, "SRAM auto-save turns on");
    SDL_Libretro_SetSaveDirectory(lr, saveDir);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    // Nothing to load the first time; unloading writes the game's SRAM.
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame succeeds");
    size_t size = 0;
    unsigned char* sram = (unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &size);
    SDLTest_AssertCheck(sram != NULL && size >= 4, "SAVE_RAM available");
    if (sram && size >= 4) SDL_memcpy(sram, "SAVE", 4);
    SDL_Libretro_UnloadGame(lr);
    size_t fileSize = 0;
    char* file = (char*)SDL_LoadFile(srmPath, &fileSize);
    SDLTest_AssertCheck(file && fileSize == size && SDL_memcmp(file, "SAVE", 4) == 0, "Unloading the game saves SRAM to %s", srmPath);
    SDL_free(file);

    // Loading the game again restores it, over what the core started with.
    test_fakeTicksNS = 1000 * SDL_NS_PER_SECOND;
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame succeeds again");
    sram = (unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &size);
    SDLTest_AssertCheck(sram && size >= 4 && SDL_memcmp(sram, "SAVE", 4) == 0, "Loading the game restores SRAM");

    // The interval saves changed SRAM while the game runs, once it passes.
    SDLTest_AssertCheck(SDL_Libretro_GetSRAMAutoSaveInterval(lr) == 0, "SRAM auto-save interval starts off");
    SDL_Libretro_SetSRAMAutoSaveInterval(lr, 30);
    SDLTest_AssertCheck(SDL_Libretro_GetSRAMAutoSaveInterval(lr) == 30, "SRAM auto-save interval is set");
    SDL_RemovePath(srmPath);
    if (sram && size >= 4) SDL_memcpy(sram, "TICK", 4);
    test_fakeTicksNS += 20 * SDL_NS_PER_SECOND;
    SDL_Libretro_Update(lr);
    SDLTest_AssertCheck(!SDL_GetPathInfo(srmPath, NULL), "SRAM isn't saved before the interval passes");
    test_fakeTicksNS += 15 * SDL_NS_PER_SECOND;
    SDL_Libretro_Update(lr);
    file = (char*)SDL_LoadFile(srmPath, &fileSize);
    SDLTest_AssertCheck(file && fileSize == size && SDL_memcmp(file, "TICK", 4) == 0, "Changed SRAM is saved once the interval passes");
    SDL_free(file);

    // Unchanged SRAM isn't rewritten.
    SDL_RemovePath(srmPath);
    test_fakeTicksNS += 35 * SDL_NS_PER_SECOND;
    SDL_Libretro_Update(lr);
    SDLTest_AssertCheck(!SDL_GetPathInfo(srmPath, NULL), "Unchanged SRAM isn't saved again");
    test_fakeTicksNS = 0;

#ifdef TEST_FULLPATH_ZIP_PATH
    // A zip's save used to be named after the file inside it ("game.vfs"). One
    // left from then still loads, and is saved under the archive's name.
    char legacyPath[1024], archivePath[1024];
    SDL_snprintf(legacyPath, sizeof(legacyPath), "%s/game.srm", saveDir);
    SDL_snprintf(archivePath, sizeof(archivePath), "%s/test_fullpath.srm", saveDir);
    SDL_RemovePath(archivePath);
    SDL_SaveFile(legacyPath, "OLD!", 4);
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_FULLPATH_ZIP_PATH) == true, "PhysFS_LoadGame succeeds");
    sram = (unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &size);
    SDLTest_AssertCheck(sram && size >= 4 && SDL_memcmp(sram, "OLD!", 4) == 0, "SRAM saved under the inner file's name is restored");
    if (sram && size >= 4) SDL_memcpy(sram, "NEW!", 4);
    SDL_Libretro_UnloadGame(lr);
    SDLTest_AssertCheck(SDL_GetPathInfo(archivePath, NULL), "SRAM is saved under the archive's name");

    // The archive's own save wins once there is one.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_LoadGame(lr, TEST_FULLPATH_ZIP_PATH) == true, "PhysFS_LoadGame succeeds again");
    sram = (unsigned char*)SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &size);
    SDLTest_AssertCheck(sram && size >= 4 && SDL_memcmp(sram, "NEW!", 4) == 0, "The archive's save is preferred over the older one");
    SDL_Libretro_UnloadGame(lr);
    SDL_Libretro_PhysFS_Quit(lr);
    SDL_RemovePath(legacyPath);
    SDL_RemovePath(archivePath);
#endif

    SDL_Libretro_Destroy(lr);
    SDL_RemovePath(srmPath);
    SDL_RemovePath(saveDir);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_Memory(void *arg) {
#if !defined(TEST_CORE_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    // NULL / no-core safety.
    SDLTest_AssertCheck(SDL_Libretro_GetMemoryData(NULL, RETRO_MEMORY_SAVE_RAM, NULL) == NULL, "GetMemoryData(NULL) NULL");
    SDLTest_AssertCheck(SDL_Libretro_SetMemoryData(NULL, RETRO_MEMORY_SAVE_RAM, "x", 1) == false, "SetMemoryData(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_GetMemoryMapCount(NULL) == 0, "GetMemoryMapCount(NULL) 0");
    SDLTest_AssertCheck(SDL_Libretro_GetMemoryMapDescriptor(NULL, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL) == false, "GetMemoryMapDescriptor(NULL) false");
    SDL_IOStream* nullIO = SDL_IOFromDynamicMem();
    SDLTest_AssertCheck(SDL_Libretro_SaveMemory_IO(NULL, RETRO_MEMORY_SAVE_RAM, nullIO, false) == false, "SaveMemory_IO(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_LoadMemory_IO(NULL, RETRO_MEMORY_SAVE_RAM, nullIO, false) == false, "LoadMemory_IO(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_SaveSRAM_IO(NULL, nullIO, false) == false, "SaveSRAM_IO(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_LoadSRAM_IO(NULL, nullIO, false) == false, "LoadSRAM_IO(NULL) false");
    SDLTest_AssertCheck(SDL_GetIOSize(nullIO) == 0, "Nothing written without a context");
    // closeio closes the stream even when the call fails.
    SDLTest_AssertCheck(SDL_Libretro_SaveSRAM_IO(NULL, nullIO, true) == false, "SaveSRAM_IO(NULL) closes the stream");

    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDL_Libretro_LoadGame(lr, NULL);

    // GetMemoryData: SAVE_RAM is exposed at 64 bytes; an unsupported type is not.
    size_t sz = 123;
    void* mem = SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, &sz);
    SDLTest_AssertCheck(mem != NULL, "GetMemoryData(SAVE_RAM) non-NULL");
    SDLTest_AssertCheck(sz == 64, "GetMemoryData(SAVE_RAM) size 64, got %zu", sz);
    sz = 123;
    SDLTest_AssertCheck(SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_VIDEO_RAM, &sz) == NULL, "GetMemoryData(VIDEO_RAM) NULL");
    SDLTest_AssertCheck(sz == 0, "GetMemoryData(VIDEO_RAM) size 0");

    // SetMemoryData writes through to the live buffer; oversized input clamps.
    unsigned char pattern[64];
    for (int i = 0; i < 64; i++) pattern[i] = (unsigned char)(i + 1);
    SDLTest_AssertCheck(SDL_Libretro_SetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, pattern, 64) == true, "SetMemoryData(SAVE_RAM) true");
    SDLTest_AssertCheck(SDL_memcmp(mem, pattern, 64) == 0, "SetMemoryData wrote through to live buffer");
    unsigned char big[100];
    SDL_memset(big, 0x55, sizeof(big));
    SDLTest_AssertCheck(SDL_Libretro_SetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, big, sizeof(big)) == true, "SetMemoryData clamps oversized input");
    SDLTest_AssertCheck(((unsigned char*)mem)[63] == 0x55, "SetMemoryData wrote up to capacity");
    SDLTest_AssertCheck(SDL_Libretro_SetMemoryData(lr, RETRO_MEMORY_VIDEO_RAM, pattern, 64) == false, "SetMemoryData(VIDEO_RAM) false");
    SDLTest_AssertCheck(SDL_Libretro_SetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, NULL, 1) == false, "SetMemoryData(NULL data) false");

    // Save/Load round-trip: persist pattern, scribble over it, restore.
    SDL_Libretro_SetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, pattern, 64);
    SDLTest_AssertCheck(SDL_Libretro_SaveMemory(lr, RETRO_MEMORY_SAVE_RAM, "test_mem.srm") == true, "SaveMemory(SAVE_RAM) true");
    SDL_memset(mem, 0, 64);
    SDLTest_AssertCheck(SDL_Libretro_LoadMemory(lr, RETRO_MEMORY_SAVE_RAM, "test_mem.srm") == true, "LoadMemory(SAVE_RAM) true");
    SDLTest_AssertCheck(SDL_memcmp(mem, pattern, 64) == 0, "LoadMemory restores saved bytes");

    // Unavailable type: save is a no-op success, load fails.
    SDLTest_AssertCheck(SDL_Libretro_SaveMemory(lr, RETRO_MEMORY_VIDEO_RAM, "test_vram.srm") == true, "SaveMemory(VIDEO_RAM) true (nothing to save)");
    SDLTest_AssertCheck(SDL_Libretro_LoadMemory(lr, RETRO_MEMORY_VIDEO_RAM, "test_mem.srm") == false, "LoadMemory(VIDEO_RAM) false");

    // SRAM wrappers route to the same path.
    SDLTest_AssertCheck(SDL_Libretro_SaveSRAM(lr, "test_sram.srm") == true, "SaveSRAM true");
    SDL_memset(mem, 0, 64);
    SDLTest_AssertCheck(SDL_Libretro_LoadSRAM(lr, "test_sram.srm") == true, "LoadSRAM true");
    SDLTest_AssertCheck(SDL_memcmp(mem, pattern, 64) == 0, "LoadSRAM restores saved bytes");

    // Stream round-trips through the _IO variants.
    SDL_IOStream* io = SDL_IOFromDynamicMem();
    SDLTest_AssertCheck(SDL_Libretro_SaveMemory_IO(lr, RETRO_MEMORY_SAVE_RAM, io, false) == true, "SaveMemory_IO(SAVE_RAM) true");
    SDLTest_AssertCheck(SDL_GetIOSize(io) == 64, "SaveMemory_IO wrote 64 bytes");
    SDL_memset(mem, 0, 64);
    SDL_SeekIO(io, 0, SDL_IO_SEEK_SET);
    SDLTest_AssertCheck(SDL_Libretro_LoadMemory_IO(lr, RETRO_MEMORY_SAVE_RAM, io, true) == true, "LoadMemory_IO(SAVE_RAM) true");
    SDLTest_AssertCheck(SDL_memcmp(mem, pattern, 64) == 0, "LoadMemory_IO restores saved bytes");

    io = SDL_IOFromDynamicMem();
    SDLTest_AssertCheck(SDL_Libretro_SaveSRAM_IO(lr, io, false) == true, "SaveSRAM_IO true");
    SDLTest_AssertCheck(SDL_GetIOSize(io) == 64, "SaveSRAM_IO wrote 64 bytes");
    SDL_memset(mem, 0, 64);
    SDL_SeekIO(io, 0, SDL_IO_SEEK_SET);
    SDLTest_AssertCheck(SDL_Libretro_LoadSRAM_IO(lr, io, true) == true, "LoadSRAM_IO true");
    SDLTest_AssertCheck(SDL_memcmp(mem, pattern, 64) == 0, "LoadSRAM_IO restores saved bytes");

    // A shorter stream only overwrites the bytes it has.
    SDLTest_AssertCheck(SDL_Libretro_LoadSRAM_IO(lr, SDL_IOFromConstMem("ABCD", 4), true) == true, "LoadSRAM_IO with a short stream true");
    SDLTest_AssertCheck(SDL_memcmp(mem, "ABCD", 4) == 0 && SDL_memcmp((Uint8*)mem + 4, pattern + 4, 60) == 0,
        "Short stream loads only the overlapping bytes");

    // Unavailable type: save writes nothing and succeeds, load fails.
    io = SDL_IOFromDynamicMem();
    SDLTest_AssertCheck(SDL_Libretro_SaveMemory_IO(lr, RETRO_MEMORY_VIDEO_RAM, io, false) == true, "SaveMemory_IO(VIDEO_RAM) true");
    SDLTest_AssertCheck(SDL_GetIOSize(io) == 0, "SaveMemory_IO(VIDEO_RAM) wrote nothing");
    SDLTest_AssertCheck(SDL_Libretro_LoadMemory_IO(lr, RETRO_MEMORY_VIDEO_RAM, SDL_IOFromConstMem(pattern, 64), true) == false,
        "LoadMemory_IO(VIDEO_RAM) false");

    // NULL streams are rejected.
    SDLTest_AssertCheck(SDL_Libretro_SaveMemory_IO(lr, RETRO_MEMORY_SAVE_RAM, NULL, true) == false, "SaveMemory_IO(NULL stream) false");
    SDLTest_AssertCheck(SDL_Libretro_LoadMemory_IO(lr, RETRO_MEMORY_SAVE_RAM, NULL, true) == false, "LoadMemory_IO(NULL stream) false");
    SDLTest_AssertCheck(SDL_Libretro_SaveSRAM_IO(lr, NULL, true) == false, "SaveSRAM_IO(NULL stream) false");
    SDLTest_AssertCheck(SDL_Libretro_LoadSRAM_IO(lr, NULL, true) == false, "LoadSRAM_IO(NULL stream) false");
    SDL_CloseIO(io);

    // Memory map descriptors.
    SDLTest_AssertCheck(SDL_Libretro_GetMemoryMapCount(lr) == 1, "GetMemoryMapCount 1");
    Uint64 flags = 0; void* ptr = NULL; size_t off = 9, start = 9, sel = 9, dis = 9, len = 0; const char* as = NULL;
    SDLTest_AssertCheck(SDL_Libretro_GetMemoryMapDescriptor(lr, 0, &flags, &ptr, &off, &start, &sel, &dis, &len, &as) == true, "GetMemoryMapDescriptor(0) true");
    SDLTest_AssertCheck(ptr == mem, "Descriptor ptr matches SAVE_RAM region");
    SDLTest_AssertCheck(len == 64, "Descriptor len 64, got %zu", len);
    SDLTest_AssertCheck(as != NULL && SDL_strcmp(as, "WRAM") == 0, "Descriptor addrspace is WRAM");
    SDLTest_AssertCheck(SDL_Libretro_GetMemoryMapDescriptor(lr, 1, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL) == false, "GetMemoryMapDescriptor out-of-range false");

    // Guest -> host address translation through the map.
    size_t rem = 0;
    SDLTest_AssertCheck(SDL_Libretro_GetMapAddress(lr, 0, &rem) == mem, "MapAddress(0) resolves to the SAVE_RAM base");
    SDLTest_AssertCheck(rem == 64, "MapAddress remaining 64 at base, got %zu", rem);
    SDLTest_AssertCheck(SDL_Libretro_GetMapAddress(lr, 10, &rem) == (void*)((Uint8*)mem + 10), "MapAddress(10) offsets into the region");
    SDLTest_AssertCheck(rem == 54, "MapAddress remaining 54 at offset 10, got %zu", rem);
    SDLTest_AssertCheck(SDL_Libretro_GetMapAddress(lr, 64, NULL) == NULL, "MapAddress past the region is NULL");
    SDLTest_AssertCheck(SDL_Libretro_GetMapAddress(NULL, 0, NULL) == NULL, "MapAddress(NULL) NULL");

    // Unloading the game drops its map: the descriptors point into game memory.
    SDL_Libretro_UnloadGame(lr);
    SDLTest_AssertCheck(lr->core.memoryMapDescriptors == NULL, "UnloadGame frees the memory map");
    SDLTest_AssertCheck(lr->core.memoryMapDescriptorCount == 0, "UnloadGame resets the memory map count");
    SDLTest_AssertCheck(SDL_Libretro_GetMemoryMapCount(lr) == 0, "GetMemoryMapCount 0 after UnloadGame");
    SDLTest_AssertCheck(SDL_Libretro_GetMemoryMapDescriptor(lr, 0, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL) == false, "GetMemoryMapDescriptor false after UnloadGame");
    SDLTest_AssertCheck(SDL_Libretro_GetMapAddress(lr, 0, NULL) == NULL, "MapAddress NULL after UnloadGame");
    io = SDL_IOFromDynamicMem();
    SDLTest_AssertCheck(SDL_Libretro_SaveSRAM_IO(lr, io, false) == false, "SaveSRAM_IO false without a game");
    SDLTest_AssertCheck(SDL_GetIOSize(io) == 0, "Nothing written without a game");
    SDL_CloseIO(io);
    SDLTest_AssertCheck(SDL_Libretro_LoadSRAM_IO(lr, SDL_IOFromConstMem(pattern, 64), true) == false, "LoadSRAM_IO false without a game");

    // Reloading the game republishes a fresh map.
    SDL_Libretro_LoadGame(lr, NULL);
    SDLTest_AssertCheck(SDL_Libretro_GetMemoryMapCount(lr) == 1, "GetMemoryMapCount 1 after reload");
    SDLTest_AssertCheck(SDL_Libretro_GetMapAddress(lr, 0, NULL) == SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, NULL), "MapAddress(0) resolves after reload");

    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();

    SDL_RemovePath("test_mem.srm");
    SDL_RemovePath("test_sram.srm");
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_PathHelpers(void *arg) {
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    char name[64];

    // The base name follows whichever separator comes last.
    SDLTest_AssertCheck(SDL_Libretro_GetFileName(name, sizeof(name), "C:/roms\\game.gb", false) == 4 && SDL_strcmp(name, "game") == 0,
        "Mixed separators: backslash last, got '%s'", name);
    SDLTest_AssertCheck(SDL_Libretro_GetFileName(name, sizeof(name), "C:\\roms/game.gb", true) == 7 && SDL_strcmp(name, "game.gb") == 0,
        "Mixed separators: slash last, got '%s'", name);
    SDLTest_AssertCheck(SDL_Libretro_GetFileName(name, sizeof(name), "game.gb", false) == 4 && SDL_strcmp(name, "game") == 0,
        "No separator, got '%s'", name);
    SDLTest_AssertCheck(SDL_Libretro_GetFileName(name, sizeof(name), "roms/", true) == 0 && name[0] == '\0', "Trailing separator has no file name");

    // The extension is stripped from the source rather than the truncated copy.
    char tiny[6];
    SDLTest_AssertCheck(SDL_Libretro_GetFileName(tiny, sizeof(tiny), "/roms/a.long name.gb", false) == 5 && SDL_strcmp(tiny, "a.lon") == 0,
        "Truncated name keeps its stem, got '%s'", tiny);

    // Only the base name is searched for an extension.
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetExtension("/home/u/.local/roms/game"), "") == 0, "No extension under a dotted directory");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetExtension("C:\\roms.old\\game"), "") == 0, "No extension under a dotted backslash directory");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetExtension("/home/u/.local/roms/game.GB"), "GB") == 0, "Extension of the base name");

    // Content identity uses the same split.
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetContentIdentity(lr, "C:/roms\\game.gb", NULL, NULL, NULL);
    SDLTest_AssertCheck(SDL_strcmp(lr->core.contentName, "game") == 0 && SDL_strcmp(lr->core.contentDir, "C:/roms") == 0 && SDL_strcmp(lr->core.contentExt, "gb") == 0,
        "Mixed separators identity, got '%s' in '%s' (%s)", lr->core.contentName, lr->core.contentDir, lr->core.contentExt);
    SDL_Libretro_SetContentIdentity(lr, "/home/u/.local/roms/game", NULL, NULL, NULL);
    SDLTest_AssertCheck(SDL_strcmp(lr->core.contentName, "game") == 0 && lr->core.contentExt[0] == '\0',
        "Extensionless content under a dotted directory, got '%s' (%s)", lr->core.contentName, lr->core.contentExt);
    SDL_memset(&lr->core, 0, sizeof(lr->core));

    // A core whose name contains a dot is still found by name.
    const char* dir = "/tmp/sdl_libretro_dotted_cores";
    test_RemoveCoreDir(dir);
    SDL_CreateDirectory(dir);
    char core[SDL_LIBRETRO_MAX_PATH];
    SDL_snprintf(core, sizeof(core), "%s/dotted%s", dir, SDL_LIBRETRO_CORE_EXTENSION);
    SDL_CopyFile(TEST_CORE_PATH, core);
    test_WriteCoreInfo(dir, "dotted", "Dotted 2003 (0.78)", "none", NULL);
    SDL_Libretro_SetCoreDirectory(lr, dir);
    SDLTest_AssertCheck(SDL_Libretro_LoadCore(lr, "Dotted 2003 (0.78)") == true, "LoadCore by a name containing a dot: %s", SDL_GetError());
    SDLTest_AssertCheck(SDL_strcmp(lr->core.corePath, core) == 0, "Name resolved to the library path, got '%s'", lr->core.corePath);
    SDL_Libretro_UnloadCore(lr);

    // Anything that is not a library name is still treated as a path.
    SDLTest_AssertCheck(SDL_Libretro_LoadCore(lr, core) == true, "LoadCore by path: %s", SDL_GetError());

    SDL_Libretro_Destroy(lr);
    test_RemoveCoreDir(dir);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_SavePath(void *arg) {
#if !defined(TEST_CORE_PATH) || !defined(TEST_CONTENT_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH or TEST_CONTENT_PATH not defined");
    return TEST_COMPLETED;
#else
    char path[256];

    // GetSavePath edge cases (no content, no context).
    SDLTest_AssertCheck(SDL_Libretro_GetSavePath(NULL, ".srm", path, sizeof(path)) == 0, "GetSavePath(NULL) 0");
    SDL_Libretro* fresh = SDL_Libretro_Create();
    SDLTest_AssertCheck(SDL_Libretro_GetSavePath(fresh, ".srm", path, sizeof(path)) == 0, "GetSavePath with no content 0");
    SDL_Libretro_Destroy(fresh);

    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_SetSaveDirectory(lr, "test_saves");
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH);

    SDLTest_AssertCheck(SDL_Libretro_GetSavePath(lr, ".srm", path, sizeof(path)) > 0, "GetSavePath derives a path with content");
    SDLTest_AssertCheck(SDL_strstr(path, "test_saves") != NULL && SDL_strstr(path, ".srm") != NULL, "Derived path uses save dir and extension: %s", path);

    // A path that does not fit fails rather than naming a different file.
    char small[12];
    SDL_ClearError();
    SDLTest_AssertCheck(SDL_Libretro_GetSavePath(lr, ".srm", small, sizeof(small)) == 0 && small[0] == '\0', "GetSavePath fails when truncated");
    SDLTest_AssertCheck(SDL_GetError()[0] != '\0', "GetSavePath truncation sets an error");
    SDL_RemovePath("test_saves"); // created by SetSaveDirectory above

    // LoadGame again should unload the existing game and reload cleanly.
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame again succeeds (reloads over existing game)");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Game ready after reload");

    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_ContentExtension(void *arg) {
    SDL_Libretro* lr = SDL_Libretro_Create();

    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(lr), "") == 0,
        "GetContentExtension empty without content");
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(NULL), "") == 0,
        "GetContentExtension(NULL) empty");

    SDL_strlcpy(lr->core.contentPath, "/path/to/game.sfc", sizeof(lr->core.contentPath));
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(lr), "sfc") == 0,
        "GetContentExtension returns 'sfc' for game.sfc");

    SDL_strlcpy(lr->core.contentPath, "/path/to/rom.nes", sizeof(lr->core.contentPath));
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(lr), "nes") == 0,
        "GetContentExtension returns 'nes' for rom.nes");

    SDL_strlcpy(lr->core.contentPath, "/path/to/noext", sizeof(lr->core.contentPath));
    SDLTest_AssertCheck(SDL_strcmp(SDL_Libretro_GetContentExtension(lr), "") == 0,
        "GetContentExtension empty for file without extension");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

static int SDLCALL test_ExtensionInList(void *arg) {
    SDLTest_AssertCheck(SDL_Libretro_ExtensionInList("sfc", "sfc|smc|bs") == true,
        "sfc found at start of list");
    SDLTest_AssertCheck(SDL_Libretro_ExtensionInList("smc", "sfc|smc|bs") == true,
        "smc found in middle of list");
    SDLTest_AssertCheck(SDL_Libretro_ExtensionInList("bs", "sfc|smc|bs") == true,
        "bs found at end of list");
    SDLTest_AssertCheck(SDL_Libretro_ExtensionInList("gb", "sfc|smc|bs") == false,
        "gb not in list");
    SDLTest_AssertCheck(SDL_Libretro_ExtensionInList("sfc", "sfc") == true,
        "sfc found in single-entry list");
    SDLTest_AssertCheck(SDL_Libretro_ExtensionInList("SFC", "sfc|smc") == true,
        "Case-insensitive match");
    SDLTest_AssertCheck(SDL_Libretro_ExtensionInList(NULL, "sfc") == false,
        "NULL ext returns false");
    SDLTest_AssertCheck(SDL_Libretro_ExtensionInList("sfc", NULL) == false,
        "NULL list returns false");

    return TEST_COMPLETED;
}

static int SDLCALL test_LoadGameNoRenderer(void *arg) {
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);

    // Load a game with NO renderer set: the game runs and video is deferred.
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    SDLTest_AssertCheck(SDL_Libretro_GetRenderer(lr) == NULL, "No renderer set initially");
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, NULL) == true, "LoadGame succeeds without a renderer");
    SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Game ready after renderer-less load");
    SDLTest_AssertCheck(SDL_Libretro_GetTexture(lr) == NULL, "No texture until a renderer is set");
    SDLTest_AssertCheck(SDL_Libretro_Render(lr, NULL, NULL) == false, "Render fails with a NULL renderer");

    // The core still runs with no video attached.
    SDL_Libretro_Update(lr);
    SDL_Libretro_Update(lr);

    // Rendering with a renderer adopts it and builds the texture (deferred init).
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);
    SDLTest_AssertCheck(SDL_Libretro_Render(lr, renderer, NULL) == true, "Render adopts the renderer and draws");
    SDLTest_AssertCheck(SDL_Libretro_GetRenderer(lr) == renderer, "Render stored the renderer");
    SDLTest_AssertCheck(SDL_Libretro_GetTexture(lr) != NULL, "Texture created via Render's deferred init");

    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

// Drive the pointer input callback for a rotation and assert POINTER_X/Y map as
// expected (within a rounding unit). renderDstRect and the mouse must be set first.
static void CheckPointer(SDL_Libretro* lr, int rot, int16_t expectX, int16_t expectY) {
    lr->core.rotation = rot;
    int16_t x = SDL_Libretro_InputState(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_X);
    int16_t y = SDL_Libretro_InputState(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_Y);
    SDLTest_AssertCheck(SDL_abs(x - expectX) <= 2, "rot %d POINTER_X ~%d, got %d", rot, expectX, x);
    SDLTest_AssertCheck(SDL_abs(y - expectY) <= 2, "rot %d POINTER_Y ~%d, got %d", rot, expectY, y);
}

static void PushMouseMotion(SDL_Libretro* lr, float x, float y, float xrel, float yrel) {
    SDL_Event e;
    SDL_zero(e);
    e.type = SDL_EVENT_MOUSE_MOTION;
    e.motion.x = x;
    e.motion.y = y;
    e.motion.xrel = xrel;
    e.motion.yrel = yrel;
    SDL_Libretro_HandleEvent(lr, &e);
}

static int SDLCALL test_MouseMotion(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    // Relative motion accumulates between polls, even when the absolute
    // position doesn't change (pinned at a window edge or in relative mode).
    PushMouseMotion(lr, 0.0f, 0.0f, -5.0f, 3.0f);
    PushMouseMotion(lr, 0.0f, 0.0f, -7.0f, 4.0f);
    SDL_Libretro_InputPoll();
    int16_t dx = SDL_Libretro_InputState(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_X);
    int16_t dy = SDL_Libretro_InputState(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_Y);
    SDLTest_AssertCheck(dx == -12, "MOUSE_X sums xrel, got %d", dx);
    SDLTest_AssertCheck(dy == 7, "MOUSE_Y sums yrel, got %d", dy);

    // Reading again within the same frame reports the same delta.
    dx = SDL_Libretro_InputState(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_X);
    SDLTest_AssertCheck(dx == -12, "MOUSE_X stable within a frame, got %d", dx);

    // The next poll with no motion reports zero.
    SDL_Libretro_InputPoll();
    dx = SDL_Libretro_InputState(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_X);
    dy = SDL_Libretro_InputState(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_Y);
    SDLTest_AssertCheck(dx == 0 && dy == 0, "No motion reports zero, got %d,%d", dx, dy);

    SDL_Libretro_Destroy(lr);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_MousePort(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    // Defaults, NULL handling, and bounds.
    SDLTest_AssertCheck(SDL_Libretro_GetMousePort(lr) == 0, "Mouse port defaults to 0");
    SDLTest_AssertCheck(SDL_Libretro_GetMousePort(NULL) == 0, "GetMousePort(NULL) reports 0");
    SDL_Libretro_SetMousePort(NULL, 1);
    SDL_Libretro_SetMousePort(lr, SDL_LIBRETRO_MAX_USERS);
    SDLTest_AssertCheck(SDL_Libretro_GetMousePort(lr) == 0, "SetMousePort rejects out-of-range ports");

    // With no render rect the pointer and lightgun report offscreen (1), and
    // relative motion drives MOUSE_X; only the mouse port answers.
    PushMouseMotion(lr, 0.0f, 0.0f, 9.0f, 0.0f);
    SDL_Libretro_InputPoll();
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_X) == 9, "Port 0 answers the mouse");
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_IS_OFFSCREEN) == 1, "Port 0 answers the lightgun");
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_IS_OFFSCREEN) == 1, "Port 0 answers the pointer");
    SDLTest_AssertCheck(SDL_Libretro_InputState(1, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_X) == 0, "Port 1 ignores the mouse");
    SDLTest_AssertCheck(SDL_Libretro_InputState(1, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_IS_OFFSCREEN) == 0, "Port 1 ignores the lightgun");
    SDLTest_AssertCheck(SDL_Libretro_InputState(1, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_IS_OFFSCREEN) == 0, "Port 1 ignores the pointer");

    // Moving the mouse to port 1 swaps which port answers.
    SDL_Libretro_SetMousePort(lr, 1);
    SDLTest_AssertCheck(SDL_Libretro_GetMousePort(lr) == 1, "SetMousePort applies");
    SDLTest_AssertCheck(SDL_Libretro_InputState(1, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_X) == 9, "Port 1 now answers the mouse");
    SDLTest_AssertCheck(SDL_Libretro_InputState(1, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_IS_OFFSCREEN) == 1, "Port 1 now answers the lightgun");
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_X) == 0, "Port 0 now ignores the mouse");
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_IS_OFFSCREEN) == 0, "Port 0 now ignores the lightgun");

    SDL_Libretro_Destroy(lr);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

/* The pointer only presses inside the image, the lightgun reports -0x8000 out
   of bounds and relative motion on its deprecated ids, the wheel honours a
   flipped direction, stick ids are validated, and mouse deltas made while the
   core isn't running are dropped. */
static int SDLCALL test_PointerLightgun(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    // Created before the gamepad subsystem is up, so port 0 is the virtual
    // gamepad whatever is plugged into the machine.
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD);

    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.naxes = SDL_GAMEPAD_AXIS_COUNT;
    desc.nbuttons = SDL_GAMEPAD_BUTTON_COUNT;
    SDL_Event added;
    SDL_zero(added);
    added.type = SDL_EVENT_GAMEPAD_ADDED;
    added.gdevice.which = SDL_AttachVirtualJoystick(&desc);
    SDL_Libretro_HandleEvent(lr, &added);

    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    // The image is letterboxed: 100..300 across, the full 200 down.
    lr->core.renderDstRect = (SDL_FRect){ 100.0f, 0.0f, 200.0f, 200.0f };

    // Inside the image, with the left button held.
    lr->core.inputMouseX = 150.0f;
    lr->core.inputMouseY = 150.0f;
    lr->core.inputMouseButtons = SDL_BUTTON_LMASK;
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_PRESSED) == 1, "Pointer pressed inside the image");
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_COUNT) == 1, "Pointer count 1 inside the image");
    int16_t gx = SDL_Libretro_InputState(0, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_SCREEN_X);
    int16_t gy = SDL_Libretro_InputState(0, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_SCREEN_Y);
    SDLTest_AssertCheck(SDL_abs(gx - (-16383)) <= 2 && SDL_abs(gy - 16383) <= 2, "Lightgun aims inside the image, got %d,%d", gx, gy);
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_TRIGGER) == 1, "Lightgun trigger follows the left button");
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_RELOAD) == 0, "No reload while aiming on screen");

    // On the letterbox bar: the pointer clamps to the edge but isn't pressed,
    // and the lightgun is out of bounds.
    lr->core.inputMouseX = 50.0f;
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_X) == -0x7FFF, "Pointer clamps to the edge off screen");
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_PRESSED) == 0, "Pointer not pressed on the letterbox");
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_COUNT) == 0, "Pointer count 0 on the letterbox");
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_SCREEN_X) == -0x8000, "Lightgun X out of bounds is -0x8000");
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_SCREEN_Y) == -0x8000, "Lightgun Y out of bounds is -0x8000");
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_RELOAD) == 1, "Offscreen trigger pull reloads");

    // Released inside the image.
    lr->core.inputMouseX = 150.0f;
    lr->core.inputMouseButtons = 0;
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_POINTER, 0, RETRO_DEVICE_ID_POINTER_PRESSED) == 0, "Pointer not pressed without the button");

    // The deprecated lightgun ids are relative, like the mouse.
    PushMouseMotion(lr, 150.0f, 150.0f, 6.0f, -4.0f);
    SDL_Libretro_InputPoll();
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_X) == 6, "LIGHTGUN_X is the frame's motion");
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_Y) == -4, "LIGHTGUN_Y is the frame's motion");
    SDL_Libretro_InputPoll();
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_LIGHTGUN, 0, RETRO_DEVICE_ID_LIGHTGUN_X) == 0, "LIGHTGUN_X is zero without motion");

    // A flipped wheel is turned back around.
    SDL_Event wheel;
    SDL_zero(wheel);
    wheel.type = SDL_EVENT_MOUSE_WHEEL;
    wheel.wheel.y = 1.0f;
    wheel.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
    SDL_Libretro_HandleEvent(lr, &wheel);
    SDL_Libretro_InputPoll();
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_WHEELUP) == 1, "Normal wheel scrolls up");
    wheel.wheel.direction = SDL_MOUSEWHEEL_FLIPPED;
    SDL_Libretro_HandleEvent(lr, &wheel);
    SDL_Libretro_InputPoll();
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_WHEELDOWN) == 1, "Flipped wheel scrolls down");
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_WHEELUP) == 0, "Flipped wheel doesn't scroll up");

    // Only the X and Y ids exist on a stick.
    SDLTest_AssertCheck(lr->gamepads[0] != NULL, "Virtual gamepad is on port 0");
    if (lr->gamepads[0]) {
        SDL_SetJoystickVirtualAxis(SDL_GetGamepadJoystick(lr->gamepads[0]), SDL_GAMEPAD_AXIS_LEFTY, 12345);
        SDL_UpdateJoysticks();
        int16_t ay = SDL_Libretro_InputState(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, RETRO_DEVICE_ID_ANALOG_Y);
        SDLTest_AssertCheck(ay == 12345, "ANALOG_Y reads the stick, got %d", ay);
        SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_ANALOG, RETRO_DEVICE_INDEX_ANALOG_LEFT, 2) == 0, "Unknown stick id reports 0");
    }

    // Motion and wheel from before the game loaded aren't delivered to it.
    PushMouseMotion(lr, 0.0f, 0.0f, 40.0f, 40.0f);
    SDL_Libretro_HandleEvent(lr, &wheel);
    SDL_Libretro_LoadGame(lr, NULL);
    SDL_Libretro_InputPoll();
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_X) == 0, "Motion before the game load is dropped");
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_WHEELDOWN) == 0, "Wheel before the game load is dropped");

    // Nor is what happens while paused.
    SDL_Libretro_SetSpeed(lr, 0.0f);
    PushMouseMotion(lr, 0.0f, 0.0f, 40.0f, 40.0f);
    SDL_Libretro_HandleEvent(lr, &wheel);
    SDL_Libretro_Update(lr);
    SDL_Libretro_SetSpeed(lr, 1.0f);
    SDL_Libretro_InputPoll();
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_X) == 0, "Motion while paused is dropped");
    SDLTest_AssertCheck(SDL_Libretro_InputState(0, RETRO_DEVICE_MOUSE, 0, RETRO_DEVICE_ID_MOUSE_WHEELDOWN) == 0, "Wheel while paused is dropped");

    SDL_Libretro_Destroy(lr);
    SDL_DetachVirtualJoystick(added.gdevice.which);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_Rotation(void *arg) {
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDL_Libretro_LoadGame(lr, NULL); // 320x240 (4:3) core, no content

    // --- SET_ROTATION clamps out-of-range values to 0-3 ---
    // The test core forwards (device - 0x1000) to SET_ROTATION; a rogue value
    // of 5 must be masked to 1 so GetRotation reports 90, not 450.
    SDL_Libretro_SetPortDevice(lr, 0, 0x1000 + 5);
    SDLTest_AssertCheck(SDL_Libretro_GetRotation(lr) == 90, "SET_ROTATION(5) clamps to 90 deg, got %d", SDL_Libretro_GetRotation(lr));
    SDL_Libretro_SetPortDevice(lr, 0, 0x1000 + 0);
    SDLTest_AssertCheck(SDL_Libretro_GetRotation(lr) == 0, "SET_ROTATION(0) restores 0 deg");

    // --- renderDstRect fit under rotation, into the full 320x240 output ---
    // 0deg: a 4:3 frame fills the 4:3 window.
    lr->core.rotation = 0;
    SDL_Libretro_Render(lr, renderer, NULL);
    SDL_FRect r0 = lr->core.renderDstRect;
    SDLTest_AssertCheck(SDL_fabsf(r0.w - 320.0f) < 1.0f && SDL_fabsf(r0.h - 240.0f) < 1.0f,
        "0deg fills 320x240, got %gx%g", r0.w, r0.h);

    // 90deg: the on-screen extents swap, so the fit is portrait (aspect inverted
    // to 3:4), centered and within the window bounds.
    lr->core.rotation = 1;
    SDL_Libretro_Render(lr, renderer, NULL);
    SDL_FRect r1 = lr->core.renderDstRect;
    SDLTest_AssertCheck(r1.w < r1.h, "90deg is portrait (w<h), got %gx%g", r1.w, r1.h);
    SDLTest_AssertCheck(SDL_fabsf(r1.w / r1.h - 0.75f) < 0.01f, "90deg aspect ~3:4, got %g", r1.w / r1.h);
    SDLTest_AssertCheck(r1.x >= 0.0f && r1.y >= 0.0f &&
        r1.x + r1.w <= 321.0f && r1.y + r1.h <= 241.0f, "90deg fit stays within the window");

    // --- POINTER_X/Y map through the inverse of the display rotation ---
    // Known on-screen rect and mouse at sx=0.25, sy=0.75.
    lr->core.renderDstRect = (SDL_FRect){ 0.0f, 0.0f, 100.0f, 200.0f };
    lr->core.inputMouseX = 25.0f;
    lr->core.inputMouseY = 150.0f;
    const int16_t LO = -16383, HI = 16383; // (0.25*2-1)*0x7FFF and (0.75*2-1)*0x7FFF
    CheckPointer(lr, 0, LO, HI); // u=sx=.25,   v=sy=.75
    CheckPointer(lr, 1, LO, LO); // u=1-sy=.25, v=sx=.25   (90deg CCW)
    CheckPointer(lr, 2, HI, LO); // u=1-sx=.75, v=1-sy=.25 (180deg)
    CheckPointer(lr, 3, HI, HI); // u=sy=.75,   v=1-sx=.75 (270deg CCW)

    // --- The mouse maps from window to render coordinates ---
    // A 160x120 logical presentation halves the 320x240 window, so the window
    // point (240,60) is render point (120,30): sx=.75, sy=.25 of the rect.
    SDL_SetRenderLogicalPresentation(renderer, 160, 120, SDL_LOGICAL_PRESENTATION_STRETCH);
    lr->core.renderDstRect = (SDL_FRect){ 0.0f, 0.0f, 160.0f, 120.0f };
    lr->core.inputMouseX = 240.0f;
    lr->core.inputMouseY = 60.0f;
    CheckPointer(lr, 0, HI, LO);

    // Rendering without a rect fits the logical size, not the output pixels.
    lr->core.rotation = 0;
    SDLTest_AssertCheck(SDL_Libretro_Render(lr, renderer, NULL), "Render with logical presentation");
    SDL_FRect logicalRect = lr->core.renderDstRect;
    SDLTest_AssertCheck(logicalRect.x >= 0.0f && logicalRect.y >= 0.0f &&
        logicalRect.x + logicalRect.w <= 160.0f && logicalRect.y + logicalRect.h <= 120.0f,
        "Render rect fits the 160x120 logical size, got %.0f,%.0f %.0fx%.0f",
        logicalRect.x, logicalRect.y, logicalRect.w, logicalRect.h);
    SDL_SetRenderLogicalPresentation(renderer, 0, 0, SDL_LOGICAL_PRESENTATION_DISABLED);

    // --- CreateSurface reads back the frame at its native size ---
    lr->core.rotation = 0;
    SDL_Libretro_Update(lr);
    SDL_Surface* shot = SDL_Libretro_CreateSurface(lr);
    SDLTest_AssertCheck(shot != NULL, "CreateSurface returns a surface");
    if (shot) {
        SDLTest_AssertCheck(shot->w == 320 && shot->h == 240,
            "CreateSurface is native size, got %dx%d", shot->w, shot->h);
        SDL_DestroySurface(shot);
    }

    // --- SaveScreenshot writes the frame as a PNG ---
    SDLTest_AssertCheck(SDL_Libretro_SaveScreenshot(NULL, NULL) == false, "SaveScreenshot(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_SaveScreenshot(lr, "/tmp/sdl_libretro_shot.png") == true,
        "SaveScreenshot writes a PNG");
    SDLTest_AssertCheck(SDL_GetPathInfo("/tmp/sdl_libretro_shot.png", NULL) == true, "Screenshot file exists");
    SDL_RemovePath("/tmp/sdl_libretro_shot.png");

    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

#ifdef TEST_CORE_PATH
// A retro_run() that acquires the software framebuffer and then skips the video callback.
static bool acquireOnlyRunGotFramebuffer;
static void acquireOnlyRun(void) {
    struct retro_framebuffer fb;
    SDL_zero(fb);
    fb.width = 320;
    fb.height = 240;
    fb.access_flags = RETRO_MEMORY_ACCESS_WRITE;
    acquireOnlyRunGotFramebuffer = SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_CURRENT_SOFTWARE_FRAMEBUFFER, &fb);
}
#endif

static int SDLCALL test_VideoEdgeCases(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDL_Libretro_LoadGame(lr, NULL); // 320x240 (4:3) core, no content

    // --- Integer fit keeps the aspect ratio and stays inside the area ---
    SDL_Libretro_SetFitMode(lr, SDL_LIBRETRO_FIT_INTEGER);

    // 320x240 into 700x500: 2x the height, centered.
    SDL_FRect rect = { 0.0f, 0.0f, 700.0f, 500.0f };
    SDL_Libretro_FitRect(lr, &rect, false);
    SDLTest_AssertCheck(SDL_fabsf(rect.w - 640.0f) < 0.01f && SDL_fabsf(rect.h - 480.0f) < 0.01f &&
        SDL_fabsf(rect.x - 30.0f) < 0.01f && SDL_fabsf(rect.y - 10.0f) < 0.01f,
        "Integer fit is 2x and centered, got %g,%g %gx%g", rect.x, rect.y, rect.w, rect.h);

    // An exact multiple isn't lost to rounding.
    rect = (SDL_FRect){ 0.0f, 0.0f, 960.0f, 720.0f };
    SDL_Libretro_FitRect(lr, &rect, false);
    SDLTest_AssertCheck(SDL_fabsf(rect.w - 960.0f) < 0.01f && SDL_fabsf(rect.h - 720.0f) < 0.01f,
        "Integer fit fills an exact 3x area, got %gx%g", rect.w, rect.h);

    // An area smaller than the native frame falls back to the aspect fit.
    rect = (SDL_FRect){ 10.0f, 20.0f, 100.0f, 100.0f };
    SDL_Libretro_FitRect(lr, &rect, false);
    SDLTest_AssertCheck(SDL_fabsf(rect.w - 100.0f) < 0.01f && SDL_fabsf(rect.h - 75.0f) < 0.01f,
        "Integer fit below 1x is the aspect fit, got %gx%g", rect.w, rect.h);
    SDLTest_AssertCheck(rect.x >= 10.0f && rect.y >= 20.0f && rect.x + rect.w <= 110.01f && rect.y + rect.h <= 120.01f,
        "Integer fit below 1x stays within the area, got %g,%g %gx%g", rect.x, rect.y, rect.w, rect.h);

    // A quarter turn swaps the on-screen extents.
    rect = (SDL_FRect){ 0.0f, 0.0f, 500.0f, 700.0f };
    SDL_Libretro_FitRect(lr, &rect, true);
    SDLTest_AssertCheck(SDL_fabsf(rect.w - 480.0f) < 0.01f && SDL_fabsf(rect.h - 640.0f) < 0.01f,
        "Rotated integer fit is 480x640, got %gx%g", rect.w, rect.h);

    // Non-square pixels: a 640x240 frame shown at 4:3 keeps 4:3.
    lr->core.width = 640;
    rect = (SDL_FRect){ 0.0f, 0.0f, 1280.0f, 960.0f };
    SDL_Libretro_FitRect(lr, &rect, false);
    SDLTest_AssertCheck(SDL_fabsf(rect.w - 1280.0f) < 0.01f && SDL_fabsf(rect.h - 960.0f) < 0.01f,
        "Integer fit keeps a 4:3 aspect for a 640x240 frame, got %gx%g", rect.w, rect.h);

    // A quarter turn only turns the picture: 3x (960x720) either way.
    rect = (SDL_FRect){ 0.0f, 0.0f, 800.0f, 1000.0f };
    SDL_Libretro_FitRect(lr, &rect, true);
    SDLTest_AssertCheck(SDL_fabsf(rect.w - 720.0f) < 0.01f && SDL_fabsf(rect.h - 960.0f) < 0.01f,
        "Rotated integer fit of a 640x240 frame is 720x960, got %gx%g", rect.w, rect.h);
    lr->core.width = 320;
    SDL_Libretro_SetFitMode(lr, SDL_LIBRETRO_FIT_ASPECT);

    // --- A zero-size frame is ignored ---
    Uint16* frame = (Uint16*)SDL_calloc(320 * 240, sizeof(Uint16));
    SDL_Texture* texture = SDL_Libretro_GetTexture(lr);
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR); // Marks this texture; a rebuilt one is NEAREST.
    SDL_ScaleMode scaleMode = SDL_SCALEMODE_NEAREST;
    SDL_Libretro_VideoRefresh(frame, 0, 240, 0);
    SDL_Libretro_VideoRefresh(frame, 320, 0, 320 * sizeof(Uint16));
    int w = 0, h = 0;
    SDL_Libretro_GetSize(lr, &w, &h);
    SDLTest_AssertCheck(w == 320 && h == 240, "Zero-size frame keeps the frame size, got %dx%d", w, h);
    SDLTest_AssertCheck(lr->core.reportedWidth == 320 && lr->core.reportedHeight == 240, "Zero-size frame reports no geometry change");
    SDLTest_AssertCheck(SDL_Libretro_GetTexture(lr) != NULL && SDL_GetTextureScaleMode(SDL_Libretro_GetTexture(lr), &scaleMode) && scaleMode == SDL_SCALEMODE_LINEAR,
        "Zero-size frame keeps the texture");
    SDL_free(frame);

    // --- A padded pitch reads only the visible pixels of each row ---
    // The buffer ends right after the last row's pixels, so reading its padding is out of bounds.
    size_t paddedPitch = (320 + 16) * sizeof(Uint16);
    Uint8* padded = (Uint8*)SDL_calloc(1, paddedPitch * 239 + 320 * sizeof(Uint16));
    SDL_Libretro_VideoRefresh(padded, 320, 240, paddedPitch);
    SDL_free(padded);
    SDLTest_AssertPass("Padded pitch frame copied");

    // --- A software framebuffer the core never presents is unlocked after the frame ---
    void (*run)(void) = lr->core.symbols.retro_run;
    lr->core.symbols.retro_run = acquireOnlyRun;
    acquireOnlyRunGotFramebuffer = false;
    SDL_Libretro_Tick(lr, 0);
    lr->core.symbols.retro_run = run;
    SDLTest_AssertCheck(acquireOnlyRunGotFramebuffer, "Core acquired the software framebuffer");
    SDLTest_AssertCheck(lr->core.softwareFramebufferPixels == NULL, "Framebuffer lock released after retro_run()");
    SDLTest_AssertCheck(SDL_Libretro_Render(lr, renderer, NULL), "Render after an unpresented framebuffer");

    // --- A render device reset rebuilds the frame texture ---
    SDL_Event event;
    SDL_zero(event);
    event.type = SDL_EVENT_RENDER_DEVICE_RESET;
    event.render.windowID = SDL_GetWindowID(window);
    SDL_Libretro_HandleEvent(lr, &event);
    SDLTest_AssertCheck(SDL_Libretro_GetTexture(lr) != NULL && SDL_GetTextureScaleMode(SDL_Libretro_GetTexture(lr), &scaleMode) && scaleMode == SDL_SCALEMODE_NEAREST,
        "Device reset rebuilds the texture");

    // A reset of another window's device leaves it alone.
    texture = SDL_Libretro_GetTexture(lr);
    SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_LINEAR);
    event.render.windowID = SDL_GetWindowID(window) + 1;
    SDL_Libretro_HandleEvent(lr, &event);
    SDLTest_AssertCheck(SDL_GetTextureScaleMode(SDL_Libretro_GetTexture(lr), &scaleMode) && scaleMode == SDL_SCALEMODE_LINEAR,
        "Device reset of another window keeps the texture");

    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_PortDeviceOnLoad(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDLTest_AssertCheck(SDL_Libretro_LoadCore(lr, TEST_CORE_PATH) == true, "LoadCore succeeds");

    typedef unsigned (*GetPortDeviceFn)(unsigned);
    GetPortDeviceFn getDevice = (GetPortDeviceFn)SDL_LoadFunction(lr->core.symbols.handle, "test_core_get_port_device");
    SDLTest_AssertCheck(getDevice != NULL, "test_core exports test_core_get_port_device");
    if (!getDevice) {
        SDL_Libretro_Destroy(lr);
        return TEST_COMPLETED;
    }

    // Chosen before the game loads; the test core resets its devices in
    // retro_load_game(), so these only stick if the frontend re-applies them.
    SDL_Libretro_SetPortDevice(lr, 0, RETRO_DEVICE_ANALOG);
    SDL_Libretro_SetPortDevice(lr, 1, RETRO_DEVICE_MOUSE);
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame succeeds");
    SDLTest_AssertCheck(getDevice(0) == RETRO_DEVICE_ANALOG, "Port 0 device applied on load, got %u", getDevice(0));
    SDLTest_AssertCheck(getDevice(1) == RETRO_DEVICE_MOUSE, "Port 1 device applied on load, got %u", getDevice(1));

    // Loading another game on the same core re-applies them again.
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "Second LoadGame succeeds");
    SDLTest_AssertCheck(getDevice(0) == RETRO_DEVICE_ANALOG, "Port 0 device re-applied on reload");
    SDLTest_AssertCheck(getDevice(1) == RETRO_DEVICE_MOUSE, "Port 1 device re-applied on reload");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_InputDescriptorCopy(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDL_Libretro_LoadGame(lr, NULL);

    // The test core issues SET_INPUT_DESCRIPTORS from stack-allocated structs
    // and strings during retro_load_game, then scribbles over that stack.
    // Surviving text proves the frontend deep-copied it.
    SDLTest_AssertCheck(SDL_Libretro_GetInputDescriptorCount(lr) == 1, "One input descriptor registered");
    unsigned port = 99, device = 0, id = 0;
    const char* desc = NULL;
    SDLTest_AssertCheck(SDL_Libretro_GetInputDescriptor(lr, 0, &port, &device, &id, &desc) == true, "GetInputDescriptor(0) succeeds");
    SDLTest_AssertCheck(port == 0 && device == RETRO_DEVICE_JOYPAD && id == RETRO_DEVICE_ID_JOYPAD_UP,
        "Descriptor fields survive, got port=%u device=%u id=%u", port, device, id);
    SDLTest_AssertCheck(desc != NULL && SDL_strcmp(desc, "Stack Up") == 0,
        "Descriptor text deep-copied, got '%s'", desc ? desc : "(null)");

    // SET_CONTROLLER_INFO likewise deep-copies the types array and its strings.
    SDLTest_AssertCheck(lr->core.controllerInfoCount == 1, "One controller info entry");
    if (lr->core.controllerInfoCount == 1 && lr->core.controllerInfo[0].types != NULL) {
        SDLTest_AssertCheck(lr->core.controllerInfo[0].num_types == 1, "One controller type");
        SDLTest_AssertCheck(lr->core.controllerInfo[0].types[0].id == RETRO_DEVICE_JOYPAD, "Controller type id survives");
        SDLTest_AssertCheck(lr->core.controllerInfo[0].types[0].desc != NULL &&
            SDL_strcmp(lr->core.controllerInfo[0].types[0].desc, "Stack Pad") == 0,
            "Controller type desc deep-copied, got '%s'",
            lr->core.controllerInfo[0].types[0].desc ? lr->core.controllerInfo[0].types[0].desc : "(null)");
    } else {
        SDLTest_AssertCheck(false, "Controller info types missing");
    }

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_SetRenderer(void *arg) {
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* w1 = SDL_CreateWindow("test1", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* r1 = SDL_CreateRenderer(w1, NULL);
    SDL_Window* w2 = SDL_CreateWindow("test2", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* r2 = SDL_CreateRenderer(w2, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();

    // NULL is rejected for both the context and the renderer.
    SDLTest_AssertCheck(SDL_Libretro_SetRenderer(lr, NULL) == false, "SetRenderer(NULL renderer) rejected");
    SDLTest_AssertCheck(SDL_Libretro_SetRenderer(NULL, r1) == false, "SetRenderer(NULL context) rejected");

    SDLTest_AssertCheck(SDL_Libretro_SetRenderer(lr, r1) == true, "SetRenderer(r1) succeeds");
    SDLTest_AssertCheck(SDL_Libretro_GetRenderer(lr) == r1, "GetRenderer returns r1");

    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDL_Libretro_LoadGame(lr, NULL);
    SDLTest_AssertCheck(SDL_Libretro_GetTexture(lr) != NULL, "Texture built on r1");

    // Swapping renderers rebuilds the texture against the new renderer.
    SDLTest_AssertCheck(SDL_Libretro_SetRenderer(lr, r2) == true, "SetRenderer(r2) swap succeeds");
    SDLTest_AssertCheck(SDL_Libretro_GetRenderer(lr) == r2, "GetRenderer returns r2 after swap");
    SDLTest_AssertCheck(SDL_Libretro_GetTexture(lr) != NULL, "Texture rebuilt on r2");
    SDLTest_AssertCheck(SDL_Libretro_Render(lr, r2, NULL) == true, "Render works on the swapped renderer");

    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(r1);
    SDL_DestroyWindow(w1);
    SDL_DestroyRenderer(r2);
    SDL_DestroyWindow(w2);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_DiskImageIO(void *arg) {
    (void)arg;
#if !defined(TEST_CORE_PATH) || !defined(TEST_CONTENT_PATH)
    SDLTest_AssertCheck(false, "TEST_CORE_PATH or TEST_CONTENT_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetSaveDirectory(lr, NULL);
    SDLTest_AssertCheck(SDL_Libretro_LoadCore(lr, TEST_CORE_PATH) == true, "LoadCore succeeds");
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame succeeds");

    typedef bool (*GetDiskFn)(unsigned, char*, size_t, void*, size_t*);
    GetDiskFn getDisk = (GetDiskFn)SDL_LoadFunction(lr->core.symbols.handle, "test_core_get_disk");
    SDLTest_AssertCheck(getDisk != NULL, "test_core exports test_core_get_disk");
    const char* saveDir = SDL_Libretro_GetSaveDirectory(lr);
    if (!getDisk || !saveDir) {
        SDL_Libretro_Destroy(lr);
        return TEST_COMPLETED;
    }

    // Invalid arguments are rejected.
    const char bytes[] = "DISK IMAGE BYTES, LONGER THAN A MALLOC HEADER";
    SDLTest_AssertCheck(SDL_Libretro_AddDiskImage_IO(lr, NULL, "disk.txt", true) == false, "NULL stream rejected");
    SDLTest_AssertCheck(SDL_Libretro_AddDiskImage_IO(lr, SDL_IOFromConstMem(bytes, sizeof(bytes)), NULL, true) == false, "NULL path rejected");
    SDLTest_AssertCheck(SDL_Libretro_AddDiskImage_IO(lr, SDL_IOFromConstMem(bytes, sizeof(bytes)), "disk.txt", true) == false,
        "Rejected while the tray is closed");

    SDLTest_AssertCheck(SDL_Libretro_EjectDisk(lr) == true, "EjectDisk succeeds");
    unsigned base = SDL_Libretro_GetDiskCount(lr);

    // Byte-oriented image: the core gets the bytes and the caller's path, and
    // both stay valid after the call returns.
    SDLTest_AssertCheck(SDL_Libretro_AddDiskImage_IO(lr, SDL_IOFromConstMem(bytes, sizeof(bytes)), "virtual/disk2.txt", true) == true,
        "AddDiskImage_IO with a data image succeeds");
    SDLTest_AssertCheck(SDL_Libretro_GetDiskCount(lr) == base + 1, "Disk count grew by one");
    char path[1024];
    char data[128];
    size_t size = sizeof(data);
    SDL_memset(data, 0, sizeof(data));
    SDLTest_AssertCheck(getDisk(base, path, sizeof(path), data, &size) == true, "Core has the new disk");
    SDLTest_AssertCheck(SDL_strcmp(path, "virtual/disk2.txt") == 0, "Core got the path, got '%s'", path);
    SDLTest_AssertCheck(size == sizeof(bytes) && SDL_memcmp(data, bytes, sizeof(bytes)) == 0,
        "Core's data buffer is still valid after the call");

    // Full-path image: spilled to the temp directory, which the core gets.
    char tmpDir[1024], spillPath[1024];
    SDL_snprintf(tmpDir, sizeof(tmpDir), "%s/tmp/", saveDir);
    SDL_snprintf(spillPath, sizeof(spillPath), "%sdisk3.vfs", tmpDir);
    SDL_RemovePath(spillPath);
    SDLTest_AssertCheck(SDL_Libretro_AddDiskImage_IO(lr, SDL_IOFromConstMem(bytes, sizeof(bytes)), "virtual/disk3.vfs", true) == true,
        "AddDiskImage_IO with a full-path image succeeds");
    SDLTest_AssertCheck(SDL_Libretro_GetDiskCount(lr) == base + 2, "Disk count grew by two");
    size = sizeof(data);
    SDLTest_AssertCheck(getDisk(base + 1, path, sizeof(path), data, &size) == true, "Core has the full-path disk");
    SDLTest_AssertCheck(SDL_strcmp(path, spillPath) == 0, "Core got the temp file '%s', got '%s'", spillPath, path);
    SDLTest_AssertCheck(size == 0, "Full-path disk has no data buffer");
    size_t spilledSize = 0;
    void* spilled = SDL_LoadFile(spillPath, &spilledSize);
    SDLTest_AssertCheck(spilled != NULL && spilledSize == sizeof(bytes) && SDL_memcmp(spilled, bytes, sizeof(bytes)) == 0,
        "Temp file holds the image bytes");
    SDL_free(spilled);

    // A rejected image doesn't leave an empty slot behind, nor a temp file.
    SDLTest_AssertCheck(SDL_Libretro_AddDiskImage_IO(lr, SDL_IOFromConstMem(bytes, sizeof(bytes)), "reject.txt", true) == false,
        "Core-rejected data image fails");
    SDLTest_AssertCheck(SDL_Libretro_GetDiskCount(lr) == base + 2, "Rejected data image left no slot");
    char rejectSpill[1024];
    SDL_snprintf(rejectSpill, sizeof(rejectSpill), "%sreject.vfs", tmpDir);
    SDLTest_AssertCheck(SDL_Libretro_AddDiskImage_IO(lr, SDL_IOFromConstMem(bytes, sizeof(bytes)), "reject.vfs", true) == false,
        "Core-rejected full-path image fails");
    SDLTest_AssertCheck(SDL_Libretro_GetDiskCount(lr) == base + 2, "Rejected full-path image left no slot");
    SDLTest_AssertCheck(SDL_GetPathInfo(rejectSpill, NULL) == false, "Rejected image's temp file removed");

    // A file on disk: a data extension gets the file's bytes along with the
    // path (kept valid after the call); a full-path extension gets the path only.
    char dataFile[1024], fullFile[1024], rejectFile[1024];
    SDL_snprintf(dataFile, sizeof(dataFile), "%s/disk4.txt", saveDir);
    SDL_snprintf(fullFile, sizeof(fullFile), "%s/disk5.vfs", saveDir);
    SDL_snprintf(rejectFile, sizeof(rejectFile), "%s/reject4.txt", saveDir);
    SDLTest_AssertCheck(SDL_SaveFile(dataFile, bytes, sizeof(bytes)) && SDL_SaveFile(fullFile, bytes, sizeof(bytes))
        && SDL_SaveFile(rejectFile, bytes, sizeof(bytes)), "Disk image files written");
    SDLTest_AssertCheck(SDL_Libretro_AddDiskImage(lr, dataFile) == true, "AddDiskImage with a data file succeeds");
    size = sizeof(data);
    SDL_memset(data, 0, sizeof(data));
    SDLTest_AssertCheck(getDisk(base + 2, path, sizeof(path), data, &size) == true, "Core has the data file disk");
    SDLTest_AssertCheck(SDL_strcmp(path, dataFile) == 0, "Core got the data file path, got '%s'", path);
    SDLTest_AssertCheck(size == sizeof(bytes) && SDL_memcmp(data, bytes, sizeof(bytes)) == 0,
        "Core got the data file's bytes, got %d bytes", (int)size);
    SDLTest_AssertCheck(SDL_Libretro_AddDiskImage(lr, fullFile) == true, "AddDiskImage with a full-path file succeeds");
    size = sizeof(data);
    SDLTest_AssertCheck(getDisk(base + 3, path, sizeof(path), data, &size) == true, "Core has the full-path file disk");
    SDLTest_AssertCheck(SDL_strcmp(path, fullFile) == 0, "Core got the full-path file, got '%s'", path);
    SDLTest_AssertCheck(size == 0, "Full-path file disk has no data buffer");
    SDLTest_AssertCheck(SDL_Libretro_AddDiskImage(lr, "missing.txt") == false, "Missing data file fails");
    SDLTest_AssertCheck(SDL_Libretro_AddDiskImage(lr, rejectFile) == false, "Core-rejected data file fails");
    SDLTest_AssertCheck(SDL_Libretro_AddDiskImage(lr, "reject.vfs") == false, "Core-rejected path image fails");
    SDLTest_AssertCheck(SDL_Libretro_GetDiskCount(lr) == base + 4, "Rejected file images left no slot");

    // The temp file lives until the game unloads.
    SDL_Libretro_InsertDisk(lr);
    SDL_Libretro_UnloadGame(lr);
    SDLTest_AssertCheck(SDL_GetPathInfo(spillPath, NULL) == false, "Temp disk image removed on unload");
    SDLTest_AssertCheck(lr->core.diskImageCount == 0, "Disk images freed on unload");
    SDL_RemovePath(dataFile);
    SDL_RemovePath(fullFile);
    SDL_RemovePath(rejectFile);

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

// A core that only offers the original disk interface, without labels or an initial disk.
static unsigned test_legacyDiskIndex = 0;
static bool test_legacyDiskEjected = false;
static bool RETRO_CALLCONV test_LegacyDiskSetEject(bool ejected) { test_legacyDiskEjected = ejected; return true; }
static bool RETRO_CALLCONV test_LegacyDiskGetEject(void) { return test_legacyDiskEjected; }
static unsigned RETRO_CALLCONV test_LegacyDiskGetIndex(void) { return test_legacyDiskIndex; }
static bool RETRO_CALLCONV test_LegacyDiskSetIndex(unsigned index) { test_legacyDiskIndex = index; return true; }
static unsigned RETRO_CALLCONV test_LegacyDiskGetCount(void) { return 3; }
static bool RETRO_CALLCONV test_LegacyDiskReplace(unsigned index, const struct retro_game_info* info) { (void)index; (void)info; return true; }
static bool RETRO_CALLCONV test_LegacyDiskAdd(void) { return true; }

static int SDLCALL test_DiskControl(void *arg) {
    (void)arg;
    SDL_Libretro* lr = SDL_Libretro_Create();

    // No core loaded: all disk functions return safe defaults.
    SDLTest_AssertCheck(SDL_Libretro_GetDiskCount(lr) == 0, "GetDiskCount 0 without core");
    SDLTest_AssertCheck(SDL_Libretro_GetDiskIndex(lr) == 0, "GetDiskIndex 0 without core");
    SDLTest_AssertCheck(SDL_Libretro_EjectDisk(lr) == false, "EjectDisk false without core");
    SDLTest_AssertCheck(SDL_Libretro_InsertDisk(lr) == false, "InsertDisk false without core");
    SDLTest_AssertCheck(SDL_Libretro_SetDiskIndex(lr, 0) == false, "SetDiskIndex false without core");
    SDLTest_AssertCheck(SDL_Libretro_AddDiskImage(lr, "foo.bin") == false, "AddDiskImage false without core");

    // NULL safety.
    SDLTest_AssertCheck(SDL_Libretro_GetDiskCount(NULL) == 0, "GetDiskCount(NULL) 0");
    SDLTest_AssertCheck(SDL_Libretro_GetDiskIndex(NULL) == 0, "GetDiskIndex(NULL) 0");
    SDLTest_AssertCheck(SDL_Libretro_EjectDisk(NULL) == false, "EjectDisk(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_InsertDisk(NULL) == false, "InsertDisk(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_AddDiskImage(NULL, "foo.bin") == false, "AddDiskImage(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_AddDiskImage(lr, NULL) == false, "AddDiskImage(lr, NULL) false");
    char label[64];
    SDLTest_AssertCheck(SDL_Libretro_GetDiskLabel(NULL, 0, label, sizeof(label)) == false, "GetDiskLabel(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_GetDiskLabel(lr, 0, label, sizeof(label)) == false, "GetDiskLabel false without core");
    SDLTest_AssertCheck(SDL_Libretro_SetInitialDisk(NULL, 0, TEST_CONTENT_PATH) == false, "SetInitialDisk(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_SetInitialDisk(lr, 0, TEST_CONTENT_PATH) == false, "SetInitialDisk false without core");

    // Load a core that provides the extended disk control interface.
    SDLTest_AssertCheck(SDL_Libretro_LoadCore(lr, TEST_CORE_PATH) == true, "LoadCore succeeds");

    // The initial disk is handed to the core before the game loads.
    typedef bool (*GetInitialDiskFn)(unsigned*, char*, size_t);
    GetInitialDiskFn getInitialDisk = (GetInitialDiskFn)SDL_LoadFunction(lr->core.symbols.handle, "test_core_get_initial_disk");
    SDLTest_AssertCheck(getInitialDisk != NULL, "test_core exports test_core_get_initial_disk");
    SDLTest_AssertCheck(SDL_Libretro_SetInitialDisk(lr, 0, NULL) == false, "SetInitialDisk(NULL path) false");
    SDLTest_AssertCheck(SDL_Libretro_SetInitialDisk(lr, 0, TEST_CONTENT_PATH) == true, "SetInitialDisk succeeds before LoadGame");
    unsigned initialIndex = 99;
    char initialPath[1024];
    SDLTest_AssertCheck(getInitialDisk && getInitialDisk(&initialIndex, initialPath, sizeof(initialPath))
        && initialIndex == 0 && SDL_strcmp(initialPath, TEST_CONTENT_PATH) == 0, "Core got the initial disk index and path");
    SDLTest_AssertCheck(SDL_Libretro_GetDiskLabel(lr, 0, label, sizeof(label)) == false, "GetDiskLabel false without a game");

    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame succeeds");

    // The test core starts with 1 disk.
    SDLTest_AssertCheck(SDL_Libretro_GetDiskCount(lr) == 1, "Initial disk count is 1");
    SDLTest_AssertCheck(SDL_Libretro_GetDiskIndex(lr) == 0, "Initial disk index is 0");

    // Labels come from the core.
    SDLTest_AssertCheck(SDL_Libretro_GetDiskLabel(lr, 0, label, sizeof(label)) == true, "GetDiskLabel(0) succeeds");
    SDLTest_AssertCheck(SDL_strcmp(label, "Test Disk 1") == 0, "Disk 0 label is 'Test Disk 1', got '%s'", label);
    SDLTest_AssertCheck(SDL_Libretro_GetDiskLabel(lr, 5, label, sizeof(label)) == false, "GetDiskLabel out of range false");
    SDLTest_AssertCheck(SDL_Libretro_GetDiskLabel(lr, 0, NULL, sizeof(label)) == false, "GetDiskLabel(NULL label) false");
    SDLTest_AssertCheck(SDL_Libretro_GetDiskLabel(lr, 0, label, 0) == false, "GetDiskLabel(len 0) false");

    // Can't change index without ejecting first.
    SDLTest_AssertCheck(SDL_Libretro_SetDiskIndex(lr, 0) == false, "SetDiskIndex fails while inserted");

    // Eject, then change index.
    SDLTest_AssertCheck(SDL_Libretro_EjectDisk(lr) == true, "EjectDisk succeeds");

    // Add a new disk image.
    SDLTest_AssertCheck(SDL_Libretro_AddDiskImage(lr, TEST_CONTENT_PATH) == true, "AddDiskImage succeeds");
    SDLTest_AssertCheck(SDL_Libretro_GetDiskCount(lr) == 2, "Disk count is now 2");
    SDLTest_AssertCheck(SDL_Libretro_GetDiskLabel(lr, 1, label, sizeof(label)) == true && SDL_strcmp(label, "Test Disk 2") == 0,
        "Added disk has a label");

    // Switch to the new disk.
    SDLTest_AssertCheck(SDL_Libretro_SetDiskIndex(lr, 1) == true, "SetDiskIndex to 1 succeeds");
    SDLTest_AssertCheck(SDL_Libretro_GetDiskIndex(lr) == 1, "Disk index is now 1");

    // Insert the disk.
    SDLTest_AssertCheck(SDL_Libretro_InsertDisk(lr) == true, "InsertDisk succeeds");

    // Out-of-range index fails.
    SDLTest_AssertCheck(SDL_Libretro_EjectDisk(lr) == true, "EjectDisk again");
    SDLTest_AssertCheck(SDL_Libretro_SetDiskIndex(lr, 99) == false, "SetDiskIndex(99) fails");
    SDLTest_AssertCheck(SDL_Libretro_InsertDisk(lr) == true, "InsertDisk again");

    // The interface is registered once per core load, so it must survive
    // loading another game on the same core.
    SDL_Libretro_UnloadGame(lr);
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "Second LoadGame succeeds");
    SDLTest_AssertCheck(SDL_Libretro_GetDiskCount(lr) == 2, "Disk control kept across game reload");
    SDLTest_AssertCheck(SDL_Libretro_EjectDisk(lr) == true, "EjectDisk after game reload");
    SDLTest_AssertCheck(SDL_Libretro_InsertDisk(lr) == true, "InsertDisk after game reload");

    // A core registering the original disk interface gets it used, without the extended labels.
    static const struct retro_disk_control_callback legacy = {
        test_LegacyDiskSetEject, test_LegacyDiskGetEject, test_LegacyDiskGetIndex, test_LegacyDiskSetIndex,
        test_LegacyDiskGetCount, test_LegacyDiskReplace, test_LegacyDiskAdd,
    };
    char legacyLabel[32];
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE, (void*)&legacy) == true,
        "SET_DISK_CONTROL_INTERFACE accepted");
    SDLTest_AssertCheck(SDL_Libretro_GetDiskCount(lr) == 3, "The original disk interface reports its disks");
    SDLTest_AssertCheck(SDL_Libretro_EjectDisk(lr) == true && test_legacyDiskEjected, "EjectDisk reaches the original disk interface");
    SDLTest_AssertCheck(SDL_Libretro_SetDiskIndex(lr, 2) == true && test_legacyDiskIndex == 2, "SetDiskIndex reaches the original disk interface");
    SDLTest_AssertCheck(SDL_Libretro_InsertDisk(lr) == true && !test_legacyDiskEjected, "InsertDisk reaches the original disk interface");
    SDLTest_AssertCheck(SDL_Libretro_GetDiskLabel(lr, 0, legacyLabel, sizeof(legacyLabel)) == false, "The original disk interface has no labels");

    // Unloading the core drops the interface.
    SDL_Libretro_UnloadCore(lr);
    SDLTest_AssertCheck(lr->core.disk_control.get_num_images == NULL, "UnloadCore clears disk control");
    SDLTest_AssertCheck(SDL_Libretro_SetInitialDisk(lr, 0, TEST_CONTENT_PATH) == false, "SetInitialDisk false after UnloadCore");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

static int SDLCALL test_AudioLatency(void *arg) {
    (void)arg;
    SDL_Libretro* lr = SDL_Libretro_Create();

    // Default latency reports the compile-time default (100ms).
    SDLTest_AssertCheck(SDL_Libretro_GetAudioLatency(lr) == 100, "Default audio latency is 100");

    // Set and read back.
    SDL_Libretro_SetAudioLatency(lr, 64);
    SDLTest_AssertCheck(SDL_Libretro_GetAudioLatency(lr) == 64, "Audio latency set to 64");

    // Setting to 0 reverts to default.
    SDL_Libretro_SetAudioLatency(lr, 0);
    SDLTest_AssertCheck(SDL_Libretro_GetAudioLatency(lr) == 100, "Audio latency reverts to default");

    // NULL safety.
    SDL_Libretro_SetAudioLatency(NULL, 100);
    SDLTest_AssertCheck(SDL_Libretro_GetAudioLatency(NULL) == 0, "GetAudioLatency(NULL) 0");

    // Sample rate returns the default fallback without a core.
    SDLTest_AssertCheck(SDL_Libretro_GetSampleRate(lr) == 48000.0, "SampleRate falls back to default without core");
    SDLTest_AssertCheck(SDL_Libretro_GetSampleRate(NULL) == 48000.0, "SampleRate(NULL) returns default");

#ifdef TEST_CORE_PATH
    // The setting carries across core loads.
    SDL_Libretro_SetAudioLatency(lr, 64);
    SDLTest_AssertCheck(SDL_Libretro_LoadCore(lr, TEST_CORE_PATH) == true, "LoadCore succeeds");
    SDLTest_AssertCheck(SDL_Libretro_GetAudioLatency(lr) == 64, "Audio latency survives LoadCore");

    // A core's minimum raises the latency in effect, but not the setting.
    unsigned coreMinimum = 200;
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_MINIMUM_AUDIO_LATENCY, &coreMinimum) == true, "SET_MINIMUM_AUDIO_LATENCY accepted");
    SDLTest_AssertCheck(SDL_Libretro_UpdateAudioThreshold(lr) == 200, "Core minimum above the setting is in effect");
    SDLTest_AssertCheck(SDL_Libretro_GetAudioLatency(lr) == 64, "Core minimum doesn't change the setting");

    // A lower core minimum can't drop below the setting.
    coreMinimum = 32;
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_MINIMUM_AUDIO_LATENCY, &coreMinimum);
    SDLTest_AssertCheck(SDL_Libretro_UpdateAudioThreshold(lr) == 64, "Core minimum below the setting is ignored");

    SDL_Libretro_UnloadCore(lr);
    SDLTest_AssertCheck(SDL_Libretro_GetAudioLatency(lr) == 64, "Audio latency survives UnloadCore");
#endif

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

/* Only one microphone opens at a time; a second open doesn't alias the first. */
static int SDLCALL test_Microphone(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    SDL_Init(SDL_INIT_AUDIO);
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);

    struct retro_microphone_interface mic;
    SDL_zero(mic);
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_MICROPHONE_INTERFACE, &mic) == true, "Microphone interface provided");
    retro_microphone_params_t params = { 16000 };
    retro_microphone_t* first = mic.open_mic(&params);
    if (first == NULL) {
        SDLTest_Log("No recording device available, skipping: %s", SDL_GetError());
    }
    else {
        SDLTest_AssertCheck(mic.open_mic(&params) == NULL, "A second open fails instead of sharing the first");
        mic.close_mic(first);
        retro_microphone_t* again = mic.open_mic(&params);
        SDLTest_AssertCheck(again != NULL, "The microphone opens again once closed");
        mic.close_mic(again);
    }

    SDL_Libretro_Destroy(lr);
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_AudioInitPausedRewind(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    // Force SDL's dummy audio driver so the stream opens on machines (and CI
    // runners) without a sound device. An SDL_AUDIO_DRIVER env var still wins.
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    SDL_Init(SDL_INIT_AUDIO);
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame succeeds with test content");
    SDLTest_AssertCheck(lr->core.audioStream != NULL, "Audio stream opens on load");

    // A deferred reinit (e.g. SET_SYSTEM_AV_INFO) can run while paused. SDL
    // rejects a frequency ratio of 0, so this used to tear the stream back
    // down and leave audio dead.
    SDL_Libretro_SetSpeed(lr, 0.0f);
    SDLTest_AssertCheck(SDL_Libretro_InitAudio(lr) == true, "InitAudio succeeds while paused");
    SDLTest_AssertCheck(lr->core.audioStream != NULL, "Audio stream open after paused reinit");

    // Same guard for a reinit during rewind (negative speed).
    SDL_Libretro_SetRewindEnabled(lr, true, 100, 1);
    SDL_Libretro_SetSpeed(lr, -1.0f);
    SDLTest_AssertCheck(SDL_Libretro_InitAudio(lr) == true, "InitAudio succeeds while rewinding");
    SDLTest_AssertCheck(lr->core.audioStream != NULL, "Audio stream open after rewind reinit");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_AudioZeroSampleRate(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    SDL_Init(SDL_INIT_AUDIO);
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame succeeds with test content");
    SDLTest_AssertCheck(SDL_Libretro_GetSampleRate(lr) == 44100.0, "SampleRate reports the core rate");

    // A core reporting no sample rate falls back to the default instead of
    // opening the device with freq 0, which SDL rejects.
    lr->core.sampleRate = 0.0;
    SDLTest_AssertCheck(SDL_Libretro_GetSampleRate(lr) == 48000.0, "SampleRate 0 falls back to 48000");
    SDLTest_AssertCheck(SDL_Libretro_InitAudio(lr) == true, "InitAudio succeeds with sample rate 0");
    SDL_AudioSpec spec;
    SDL_zero(spec);
    SDLTest_AssertCheck(lr->core.audioStream && SDL_GetAudioStreamFormat(lr->core.audioStream, &spec, NULL) && spec.freq == 48000, "Audio stream opened at 48000 Hz (%d)", spec.freq);

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_AudioQueueOverflow(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    // Force SDL's dummy audio driver so the stream opens on machines (and CI
    // runners) without a sound device. An SDL_AUDIO_DRIVER env var still wins.
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    SDL_Init(SDL_INIT_AUDIO);
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame succeeds with test content");
    SDLTest_AssertCheck(lr->core.audioStream != NULL, "Audio stream open after load");

    // Pause the device so nothing drains while we measure the queue.
    SDL_PauseAudioStreamDevice(lr->core.audioStream);

    int threshold = lr->core.audioQueueThresholdBytes;
    int cap = threshold * 2;
    SDLTest_AssertCheck(threshold > 0, "Latency threshold computed (%d bytes)", threshold);

    // Push well past the hard cap in batch-sized chunks.
    static int16_t buf[512 * 2]; // Silence.
    SDL_zeroa(buf);
    int pushes = cap / (int)sizeof(buf) + 8;
    for (int i = 0; i < pushes; i++) {
        SDL_Libretro_QueueAudio(lr, buf, (int)sizeof(buf));
    }

    int queued = SDL_GetAudioStreamQueued(lr->core.audioStream);
    SDLTest_AssertCheck(queued > threshold, "Queue can exceed the latency threshold (%d > %d)", queued, threshold);
    SDLTest_AssertCheck(queued <= cap, "Queue clamped to the hard cap (%d <= %d)", queued, cap);
    // The final batch that crossed the cap is trimmed, not discarded whole.
    SDLTest_AssertCheck(queued > cap - (int)sizeof(buf), "Overflowing batch partially queued (%d > %d)", queued, cap - (int)sizeof(buf));

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

/* A retro_run stand-in that emits a frame of audio only through retro_audio_sample. */
static void test_SingleSampleRun(void) {
    for (int i = 0; i < 100; i++) {
        SDL_Libretro_AudioSample((int16_t)i, (int16_t)-i);
    }
}

static int SDLCALL test_AudioSingleSampleFlush(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
    SDL_Init(SDL_INIT_AUDIO);
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame succeeds with test content");
    SDLTest_AssertCheck(lr->core.audioStream != NULL, "Audio stream open after load");
    SDL_PauseAudioStreamDevice(lr->core.audioStream);
    SDL_ClearAudioStream(lr->core.audioStream);

    // A frame of fewer than a buffer's worth of single samples reaches the stream at the end of the tick.
    SDL_LibretroCoreSymbols symbols = lr->core.symbols;
    lr->core.symbols.retro_run = test_SingleSampleRun;
    int before = SDL_GetAudioStreamQueued(lr->core.audioStream);
    SDL_Libretro_Tick(lr, 0);
    int queued = SDL_GetAudioStreamQueued(lr->core.audioStream);
    SDLTest_AssertCheck(lr->core.singleSampleCount == 0, "Single samples flushed after the tick (%zu pending)", lr->core.singleSampleCount);
    SDLTest_AssertCheck(queued - before == 100 * (int)sizeof(int16_t) * 2, "Single samples queued after the tick (%d bytes)", queued - before);

    // A rewind step flushes its own single samples too.
    lr->core.symbols.retro_serialize_size = rewind_stub_size;
    lr->core.symbols.retro_serialize = rewind_stub_serialize;
    lr->core.symbols.retro_unserialize = rewind_stub_unserialize;
    SDLTest_AssertCheck(SDL_Libretro_SetRewindEnabled(lr, true, 16, 1) == true, "Enable rewind with stub state");
    for (int k = 0; k < 3; k++) {
        SDL_memset(g_rewindState, (unsigned char)k, sizeof(g_rewindState));
        SDL_Libretro_RewindCapture(lr);
    }
    before = SDL_GetAudioStreamQueued(lr->core.audioStream);
    SDLTest_AssertCheck(SDL_Libretro_RewindStep(lr) == true, "Rewind step succeeds");
    queued = SDL_GetAudioStreamQueued(lr->core.audioStream);
    SDLTest_AssertCheck(lr->core.singleSampleCount == 0, "Single samples flushed after the rewind step (%zu pending)", lr->core.singleSampleCount);
    SDLTest_AssertCheck(queued - before == 100 * (int)sizeof(int16_t) * 2, "Rewind single samples queued after the step (%d bytes)", queued - before);

    SDL_Libretro_SetRewindEnabled(lr, false, 0, 0);
    lr->core.symbols = symbols;
    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_PixelFormats(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDL_Libretro_LoadGame(lr, NULL);

    // The test core sets RGB565.
    SDL_Texture* tex = SDL_Libretro_GetTexture(lr);
    SDLTest_AssertCheck(tex != NULL, "Texture created for RGB565");

    // Manually switch to XRGB8888 and trigger a re-init.
    lr->core.pixelFormat = RETRO_PIXEL_FORMAT_XRGB8888;
    lr->core.videoReinitPending = true;
    SDL_Libretro_Update(lr);
    tex = SDL_Libretro_GetTexture(lr);
    SDLTest_AssertCheck(tex != NULL, "Texture recreated for XRGB8888");

    // Switch to 0RGB1555.
    lr->core.pixelFormat = RETRO_PIXEL_FORMAT_0RGB1555;
    lr->core.videoReinitPending = true;
    SDL_Libretro_Update(lr);
    tex = SDL_Libretro_GetTexture(lr);
    SDLTest_AssertCheck(tex != NULL, "Texture recreated for 0RGB1555");

    // CloseVideo clears the software framebuffer pointer even when the texture is already gone.
    SDL_Libretro_CloseVideo(lr);
    SDLTest_AssertCheck(SDL_Libretro_GetTexture(lr) == NULL, "Texture destroyed by CloseVideo");
    lr->core.softwareFramebufferPixels = (void*)lr;
    SDL_Libretro_CloseVideo(lr);
    SDLTest_AssertCheck(lr->core.softwareFramebufferPixels == NULL, "CloseVideo clears stale framebuffer pointer without texture");

    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_Cheats(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_Libretro* lr = SDL_Libretro_Create();

    // Cheats without a loaded core should fail gracefully.
    SDLTest_AssertCheck(SDL_Libretro_SetCheat(lr, 0, true, "ABC123") == false, "SetCheat fails without core");
    SDL_Libretro_ResetCheats(lr);

    // NULL safety.
    SDLTest_AssertCheck(SDL_Libretro_SetCheat(NULL, 0, true, "ABC123") == false, "SetCheat(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_SetCheat(lr, 0, true, NULL) == false, "SetCheat(NULL code) false");
    SDL_Libretro_ResetCheats(NULL);

    // Load core and game; cheats should now succeed.
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH);
    SDLTest_AssertCheck(SDL_Libretro_SetCheat(lr, 0, true, "DEADBEEF") == true, "SetCheat succeeds with core");
    SDLTest_AssertCheck(SDL_Libretro_SetCheat(lr, 1, false, "00FF00") == true, "SetCheat second code");
    SDL_Libretro_ResetCheats(lr);

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_OSD(void *arg) {
    (void)arg;
    SDL_Libretro* lr = SDL_Libretro_Create();

    // Empty queue.
    SDLTest_AssertCheck(SDL_Libretro_GetMessage(lr) == NULL, "No message initially");
    SDLTest_AssertCheck(SDL_Libretro_GetMessageCount(lr) == 0, "Message count 0 initially");
    SDLTest_AssertCheck(SDL_Libretro_GetMessageProgress(lr) == -1, "Progress -1 with no message");
    SDLTest_AssertCheck(SDL_Libretro_GetMessageType(lr) == 0, "Type 0 with no message");

    // NULL safety.
    SDLTest_AssertCheck(SDL_Libretro_GetMessage(NULL) == NULL, "GetMessage(NULL) NULL");
    SDLTest_AssertCheck(SDL_Libretro_GetMessageCount(NULL) == 0, "GetMessageCount(NULL) 0");
    SDL_Libretro_SetMessage(NULL, "test", 1.0);

    // Push a message with a long duration so it doesn't expire during the test.
    SDL_Libretro_SetMessage(lr, "Hello", 60.0);
    SDLTest_AssertCheck(SDL_Libretro_GetMessageCount(lr) == 1, "Message count is 1");
    const char* msg = SDL_Libretro_GetMessage(lr);
    SDLTest_AssertCheck(msg != NULL && SDL_strcmp(msg, "Hello") == 0, "Message is 'Hello'");

    // Push a second message.
    SDL_Libretro_SetMessage(lr, "World", 60.0);
    SDLTest_AssertCheck(SDL_Libretro_GetMessageCount(lr) == 2, "Message count is 2");

    // GetMessageByIndex.
    const char* byIdx = NULL;
    int prog = -1, typ = -1;
    SDLTest_AssertCheck(SDL_Libretro_GetMessageByIndex(lr, 0, &byIdx, &prog, &typ) == true, "GetMessageByIndex(0) succeeds");
    SDLTest_AssertCheck(byIdx != NULL && SDL_strcmp(byIdx, "Hello") == 0, "Index 0 is 'Hello'");
    SDLTest_AssertCheck(SDL_Libretro_GetMessageByIndex(lr, 1, &byIdx, NULL, NULL) == true, "GetMessageByIndex(1) succeeds");
    SDLTest_AssertCheck(byIdx != NULL && SDL_strcmp(byIdx, "World") == 0, "Index 1 is 'World'");
    SDLTest_AssertCheck(SDL_Libretro_GetMessageByIndex(lr, 99, &byIdx, NULL, NULL) == false, "GetMessageByIndex(99) fails");

    // GetMessageByIndex with -1 returns top message.
    SDLTest_AssertCheck(SDL_Libretro_GetMessageByIndex(lr, -1, &byIdx, NULL, NULL) == true, "GetMessageByIndex(-1) succeeds");

    // Duplicate message reuses the existing slot.
    SDL_Libretro_SetMessage(lr, "Hello", 60.0);
    SDLTest_AssertCheck(SDL_Libretro_GetMessageCount(lr) == 2, "Duplicate 'Hello' doesn't add a third");

    // Clear messages by setting NULL/empty.
    SDL_Libretro_SetMessage(lr, NULL, 0.0);
    SDLTest_AssertCheck(SDL_Libretro_GetMessage(lr) == NULL, "Messages cleared after SetMessage(NULL)");
    SDLTest_AssertCheck(SDL_Libretro_GetMessageCount(lr) == 0, "Message count 0 after clear");

    // Empty string also clears.
    SDL_Libretro_SetMessage(lr, "Temp", 60.0);
    SDLTest_AssertCheck(SDL_Libretro_GetMessageCount(lr) == 1, "One message added");
    SDL_Libretro_SetMessage(lr, "", 0.0);
    SDLTest_AssertCheck(SDL_Libretro_GetMessageCount(lr) == 0, "Empty string clears messages");

    // Negative durations are clamped to zero, so the message expires right away.
    SDL_Libretro_SetMessage(lr, "Negative", -5.0);
    SDL_Libretro_SetMessage(lr, "Very negative", -1e300);
    SDLTest_AssertCheck(lr->osdQueueCount >= 1 && lr->osdQueue[0].endTimeMs <= SDL_GetTicks() && lr->osdQueue[lr->osdQueueCount - 1].endTimeMs <= SDL_GetTicks(),
        "Negative durations end no later than now");
    SDL_Delay(2);
    SDLTest_AssertCheck(SDL_Libretro_GetMessage(lr) == NULL, "Negative-duration messages have expired");

    // Among equal priorities the newest message is shown, even after an
    // older one has expired ahead of it in the queue.
    SDL_Libretro_SetMessage(lr, "State saved", 60.0);
    SDL_Libretro_SetMessage(lr, "State loaded", 60.0);
    msg = SDL_Libretro_GetMessage(lr);
    SDLTest_AssertCheck(msg != NULL && SDL_strcmp(msg, "State loaded") == 0, "The newest equal-priority message is shown, got '%s'", msg ? msg : "(null)");
    SDL_Libretro_OsdPush(lr, "Important", 60.0, 5, RETRO_MESSAGE_TYPE_NOTIFICATION, -1);
    SDL_Libretro_SetMessage(lr, "Later", 60.0);
    msg = SDL_Libretro_GetMessage(lr);
    SDLTest_AssertCheck(msg != NULL && SDL_strcmp(msg, "Important") == 0, "A higher priority still beats a newer message, got '%s'", msg ? msg : "(null)");
    SDL_Libretro_SetMessage(lr, NULL, 0.0);

    // Absurdly long durations are capped rather than overflowing.
    SDL_Libretro_SetMessage(lr, "Forever", 1e300);
    msg = SDL_Libretro_GetMessage(lr);
    SDLTest_AssertCheck(msg != NULL && SDL_strcmp(msg, "Forever") == 0, "Huge-duration message is shown");
    SDL_Libretro_SetMessage(lr, NULL, 0.0);

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

static int SDLCALL test_VFSTruncate(void *arg) {
    (void)arg;
#ifdef SDL_LIBRETRO_DISABLE_VFS
    return TEST_SKIPPED;
#else
    char path[1024];
    SDL_snprintf(path, sizeof(path), "%stest_vfs_truncate.bin", SDL_GetBasePath());
    SDLTest_AssertCheck(SDL_SaveFile(path, "0123456789", 10) == true, "Seed file written");

    unsigned mode = RETRO_VFS_FILE_ACCESS_READ_WRITE | RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING;
    struct retro_vfs_file_handle* h = SDL_Libretro_VFS_Open(path, mode, 0);
    SDLTest_AssertCheck(h != NULL, "VFS open succeeded");
    if (!h) return TEST_ABORTED;

    // Read-only handles refuse to truncate.
    struct retro_vfs_file_handle* ro = SDL_Libretro_VFS_Open(path, RETRO_VFS_FILE_ACCESS_READ, 0);
    SDLTest_AssertCheck(ro != NULL && SDL_Libretro_VFS_Truncate(ro, 2) == -1, "Read-only truncate fails");
    SDL_Libretro_VFS_Close(ro);

    // Seek reports 0 on success, like fseek(), rather than the new offset.
    SDLTest_AssertCheck(SDL_Libretro_VFS_Seek(h, 0, RETRO_VFS_SEEK_POSITION_END) == 0, "Seek to end returns 0");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Tell(h) == 10, "Seek to end lands at 10");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Seek(h, -1, RETRO_VFS_SEEK_POSITION_START) == -1, "Seek before the start returns -1");

    // Shrink with the position past the new end: position clamps to the length.
    SDLTest_AssertCheck(SDL_Libretro_VFS_Seek(h, 8, RETRO_VFS_SEEK_POSITION_START) == 0, "Seek to 8 returns 0");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Truncate(h, 4) == 0, "Shrink to 4 succeeds");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Size(h) == 4, "Size is 4 after shrink");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Tell(h) == 4, "Position clamped to 4");

    // The handle stays writable and readable.
    SDLTest_AssertCheck(SDL_Libretro_VFS_Write(h, "AB", 2) == 2, "Write after shrink succeeds");
    char buf[16] = {0};
    SDL_Libretro_VFS_Seek(h, 0, RETRO_VFS_SEEK_POSITION_START);
    SDLTest_AssertCheck(SDL_Libretro_VFS_Read(h, buf, sizeof(buf)) == 6, "Read 6 bytes back");
    SDLTest_AssertCheck(SDL_memcmp(buf, "0123AB", 6) == 0, "Contents are '0123AB'");

    // Shrink with the position inside the kept range: position is preserved.
    SDL_Libretro_VFS_Seek(h, 1, RETRO_VFS_SEEK_POSITION_START);
    SDLTest_AssertCheck(SDL_Libretro_VFS_Truncate(h, 3) == 0, "Shrink to 3 succeeds");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Tell(h) == 1, "Position 1 preserved");

    // Grow pads with zeros and keeps the position.
    SDLTest_AssertCheck(SDL_Libretro_VFS_Truncate(h, 5) == 0, "Grow to 5 succeeds");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Tell(h) == 1, "Position 1 preserved after grow");

    // Shrink to empty.
    SDLTest_AssertCheck(SDL_Libretro_VFS_Truncate(h, 0) == 0, "Shrink to 0 succeeds");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Size(h) == 0, "Size is 0");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Write(h, "Z", 1) == 1, "Write after shrink to 0 succeeds");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Truncate(h, -1) == -1, "Negative length fails");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Close(h) == 0, "Close succeeds");

    size_t size = 0;
    char* data = (char*)SDL_LoadFile(path, &size);
    SDLTest_AssertCheck(data != NULL && size == 1 && data[0] == 'Z', "File on disk is 'Z'");
    SDL_free(data);

    // A mid-file shrink leaves exactly the kept prefix on disk.
    SDL_SaveFile(path, "0123456789", 10);
    h = SDL_Libretro_VFS_Open(path, mode, 0);
    SDLTest_AssertCheck(h != NULL && SDL_Libretro_VFS_Truncate(h, 7) == 0, "Shrink to 7 succeeds");
    SDL_Libretro_VFS_Close(h);
    data = (char*)SDL_LoadFile(path, &size);
    SDLTest_AssertCheck(data != NULL && size == 7 && SDL_memcmp(data, "0123456", 7) == 0, "File on disk is '0123456'");
    SDL_free(data);

    // A write-only handle can shrink the file it just wrote (save then truncate).
    h = SDL_Libretro_VFS_Open(path, RETRO_VFS_FILE_ACCESS_WRITE, 0);
    SDLTest_AssertCheck(h != NULL && SDL_Libretro_VFS_Write(h, "abcdefgh", 8) == 8, "Write-only handle wrote 8 bytes");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Truncate(h, 5) == 0, "Write-only shrink to 5 succeeds");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Tell(h) == 5, "Position clamped to 5");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Write(h, "XY", 2) == 2, "Write after write-only shrink succeeds");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Truncate(h, 9) == 0, "Write-only grow to 9 succeeds");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Close(h) == 0, "Close succeeds");
    data = (char*)SDL_LoadFile(path, &size);
    SDLTest_AssertCheck(data != NULL && size == 9 && SDL_memcmp(data, "abcdeXY\0\0", 9) == 0, "File on disk is 'abcdeXY' padded to 9");
    SDL_free(data);

    // Bytes read ahead before the shrink are not served after it.
    SDL_SaveFile(path, "0123456789", 10);
    h = SDL_Libretro_VFS_Open(path, mode, 0);
    char ahead[16];
    SDLTest_AssertCheck(h != NULL && SDL_Libretro_VFS_Read(h, ahead, 2) == 2, "Read 2 bytes before the shrink");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Truncate(h, 4) == 0, "Shrink to 4 succeeds");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Tell(h) == 2, "Position 2 preserved");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Read(h, ahead, sizeof(ahead)) == 2 && SDL_memcmp(ahead, "23", 2) == 0, "Only the 2 remaining bytes are read");
    SDL_Libretro_VFS_Close(h);

    SDL_RemovePath(path);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_VFSContract(void *arg) {
    (void)arg;
#ifdef SDL_LIBRETRO_DISABLE_VFS
    return TEST_SKIPPED;
#else
    char dir[1024], path[1024], sub[1024];
    SDL_snprintf(dir, sizeof(dir), "%stest_vfs_contract", SDL_GetBasePath());
    SDL_snprintf(path, sizeof(path), "%s/file.bin", dir);
    SDL_snprintf(sub, sizeof(sub), "%s/sub", dir);
    SDL_RemovePath(path);
    SDL_RemovePath(sub);
    SDL_RemovePath(dir);

    // mkdir: 0 when created, -2 only when a directory is already there.
    SDLTest_AssertCheck(SDL_Libretro_VFS_Mkdir(dir) == 0, "mkdir creates the directory");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Mkdir(dir) == -2, "mkdir on an existing directory returns -2");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Mkdir(sub) == 0, "mkdir creates the subdirectory");

    // UPDATE_EXISTING never creates a missing file, with or without read access.
    struct retro_vfs_file_handle* h = SDL_Libretro_VFS_Open(path, RETRO_VFS_FILE_ACCESS_WRITE | RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING, 0);
    SDLTest_AssertCheck(h == NULL, "WRITE|UPDATE_EXISTING fails on a missing file");
    if (h) SDL_Libretro_VFS_Close(h);
    h = SDL_Libretro_VFS_Open(path, RETRO_VFS_FILE_ACCESS_READ_WRITE | RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING, 0);
    SDLTest_AssertCheck(h == NULL, "READ_WRITE|UPDATE_EXISTING fails on a missing file");
    if (h) SDL_Libretro_VFS_Close(h);
    SDLTest_AssertCheck(SDL_GetPathInfo(path, NULL) == false, "No file was created");

    // Without UPDATE_EXISTING the file is created, and UPDATE_EXISTING then keeps its contents.
    h = SDL_Libretro_VFS_Open(path, RETRO_VFS_FILE_ACCESS_WRITE, 0);
    SDLTest_AssertCheck(h != NULL && SDL_Libretro_VFS_Write(h, "0123", 4) == 4, "WRITE creates the file");
    if (h) SDL_Libretro_VFS_Close(h);
    h = SDL_Libretro_VFS_Open(path, RETRO_VFS_FILE_ACCESS_WRITE | RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING, 0);
    SDLTest_AssertCheck(h != NULL && SDL_Libretro_VFS_Size(h) == 4, "WRITE|UPDATE_EXISTING keeps the contents");
    if (h) SDL_Libretro_VFS_Close(h);

    SDLTest_AssertCheck(SDL_Libretro_VFS_Mkdir(path) == -1, "mkdir over a regular file returns -1");

    // A mode with neither READ nor WRITE opens nothing.
    SDLTest_AssertCheck(SDL_Libretro_VFS_Open(path, 0, 0) == NULL, "Open without READ or WRITE fails");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Open(path, RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING, 0) == NULL, "Open with only UPDATE_EXISTING fails");

    // Directory entries report their type.
    struct retro_vfs_dir_handle* d = SDL_Libretro_VFS_Opendir(dir, false);
    SDLTest_AssertCheck(d != NULL, "opendir succeeded");
    int seen = 0;
    while (d && SDL_Libretro_VFS_Readdir(d)) {
        const char* name = SDL_Libretro_VFS_DirentGetName(d);
        if (SDL_strcmp(name, "sub") == 0) {
            SDLTest_AssertCheck(SDL_Libretro_VFS_DirentIsDir(d) == true, "'sub' is a directory");
            seen++;
        }
        else if (SDL_strcmp(name, "file.bin") == 0) {
            SDLTest_AssertCheck(SDL_Libretro_VFS_DirentIsDir(d) == false, "'file.bin' is not a directory");
            seen++;
        }
    }
    SDLTest_AssertCheck(seen == 2, "Both entries were listed");
    if (d) SDL_Libretro_VFS_Closedir(d);

    SDL_RemovePath(path);
    SDL_RemovePath(sub);
    SDL_RemovePath(dir);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_VFSMetadata(void *arg) {
    (void)arg;
#ifdef SDL_LIBRETRO_DISABLE_VFS
    return TEST_SKIPPED;
#else
    char dir[1024], path[1024], sub[1024], missing[1024];
    SDL_snprintf(dir, sizeof(dir), "%stest_vfs_metadata", SDL_GetBasePath());
    SDL_snprintf(path, sizeof(path), "%s/file.bin", dir);
    SDL_snprintf(sub, sizeof(sub), "%s/sub", dir);
    SDL_snprintf(missing, sizeof(missing), "%s/missing.bin", dir);
    SDL_Libretro_VFS_SetReadonly(path, 0);
    SDL_RemovePath(path);
    SDL_RemovePath(sub);
    SDL_RemovePath(dir);
    SDLTest_AssertCheck(SDL_CreateDirectory(sub) && SDL_SaveFile(path, "0123", 4), "Directory, subdirectory and file created");

    // set_readonly: reflected by the stat flag, and undone again.
    SDLTest_AssertCheck((SDL_Libretro_VFS_Stat64(path, NULL) & RETRO_VFS_STAT_IS_READONLY) == 0, "A new file isn't read-only");
    SDLTest_AssertCheck(SDL_Libretro_VFS_SetReadonly(path, 1) == 0, "set_readonly(1) succeeds");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Stat64(path, NULL) == (RETRO_VFS_STAT_IS_VALID | RETRO_VFS_STAT_IS_READONLY), "stat_64 reports the file read-only");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Stat(path, NULL) == (RETRO_VFS_STAT_IS_VALID | RETRO_VFS_STAT_IS_READONLY), "stat reports the file read-only");
    SDLTest_AssertCheck(SDL_Libretro_VFS_SetReadonly(path, 1) == 0, "set_readonly(1) again succeeds");
    SDLTest_AssertCheck(SDL_Libretro_VFS_SetReadonly(missing, 1) == -1, "set_readonly on a missing path returns -1");
    SDLTest_AssertCheck(SDL_Libretro_VFS_SetReadonly(NULL, 1) == -1 && SDL_Libretro_VFS_SetReadonly("", 1) == -1, "set_readonly without a path returns -1");

    // set_mtime and get_mtime round-trip whole seconds, on directories too.
    int64_t mtime = 0;
    SDLTest_AssertCheck(SDL_Libretro_VFS_GetMtime(path, &mtime) == 0 && mtime > 1000000000, "get_mtime reports a recent time, got %" SDL_PRIs64, mtime);
    SDLTest_AssertCheck(SDL_Libretro_VFS_SetMtime(path, 1000000000) == 0, "set_mtime succeeds, on a read-only file too");
    SDLTest_AssertCheck(SDL_Libretro_VFS_GetMtime(path, &mtime) == 0 && mtime == 1000000000, "get_mtime reads the time back, got %" SDL_PRIs64, mtime);
    SDLTest_AssertCheck(SDL_Libretro_VFS_SetMtime(sub, 86400) == 0 && SDL_Libretro_VFS_GetMtime(sub, &mtime) == 0 && mtime == 86400,
        "The time of a directory round-trips, got %" SDL_PRIs64, mtime);
    mtime = 77;
    SDLTest_AssertCheck(SDL_Libretro_VFS_GetMtime(missing, &mtime) == -1 && mtime == 77, "get_mtime on a missing path returns -1");
    SDLTest_AssertCheck(SDL_Libretro_VFS_GetMtime(path, NULL) == -1 && SDL_Libretro_VFS_GetMtime(NULL, &mtime) == -1, "get_mtime without a path or output returns -1");
    SDLTest_AssertCheck(SDL_Libretro_VFS_SetMtime(missing, 5) == -1, "set_mtime on a missing path returns -1");
    SDLTest_AssertCheck(SDL_Libretro_VFS_SetMtime(NULL, 5) == -1 && SDL_Libretro_VFS_SetMtime("", 5) == -1, "set_mtime without a path returns -1");

    // dirent_stat: only valid on the entry readdir last returned.
    int64_t size = -1;
    SDLTest_AssertCheck(SDL_Libretro_VFS_DirentStat(NULL, &size, &mtime) == 0, "dirent_stat without a handle returns 0");
    struct retro_vfs_dir_handle* d = SDL_Libretro_VFS_Opendir(dir, false);
    SDLTest_AssertCheck(d != NULL && SDL_Libretro_VFS_DirentStat(d, &size, &mtime) == 0, "dirent_stat before readdir returns 0");
    int seen = 0;
    while (d && SDL_Libretro_VFS_Readdir(d)) {
        const char* name = SDL_Libretro_VFS_DirentGetName(d);
        size = -1;
        mtime = -1;
        int flags = SDL_Libretro_VFS_DirentStat(d, &size, &mtime);
        if (name && SDL_strcmp(name, "sub") == 0) {
            SDLTest_AssertCheck(flags == (RETRO_VFS_STAT_IS_VALID | RETRO_VFS_STAT_IS_DIRECTORY), "'sub' stats as a directory, got %d", flags);
            SDLTest_AssertCheck(size == 0 && mtime == 86400, "'sub' has no size and its time, got %" SDL_PRIs64 " and %" SDL_PRIs64, size, mtime);
            seen++;
        }
        else if (name && SDL_strcmp(name, "file.bin") == 0) {
            SDLTest_AssertCheck(flags == (RETRO_VFS_STAT_IS_VALID | RETRO_VFS_STAT_IS_READONLY), "'file.bin' stats as a read-only file, got %d", flags);
            SDLTest_AssertCheck(size == 4 && mtime == 1000000000, "'file.bin' has its size and time, got %" SDL_PRIs64 " and %" SDL_PRIs64, size, mtime);
            SDLTest_AssertCheck(SDL_Libretro_VFS_DirentStat(d, NULL, NULL) == flags, "dirent_stat accepts NULL outputs");
            seen++;
        }
    }
    SDLTest_AssertCheck(seen == 2, "Both entries were stat'ed");
    if (d) SDL_Libretro_VFS_Closedir(d);

    SDLTest_AssertCheck(SDL_Libretro_VFS_SetReadonly(path, 0) == 0, "set_readonly(0) succeeds");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Stat64(path, NULL) == RETRO_VFS_STAT_IS_VALID, "The file is writable again");
    struct retro_vfs_file_handle* h = SDL_Libretro_VFS_Open(path, RETRO_VFS_FILE_ACCESS_WRITE | RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING, 0);
    SDLTest_AssertCheck(h != NULL, "The file opens for writing again");
    if (h) SDL_Libretro_VFS_Close(h);

    // A read-only directory is flagged as well.
    SDLTest_AssertCheck(SDL_Libretro_VFS_SetReadonly(sub, 1) == 0 &&
        SDL_Libretro_VFS_Stat64(sub, NULL) == (RETRO_VFS_STAT_IS_VALID | RETRO_VFS_STAT_IS_DIRECTORY | RETRO_VFS_STAT_IS_READONLY),
        "set_readonly works on a directory");
    SDLTest_AssertCheck(SDL_Libretro_VFS_SetReadonly(sub, 0) == 0, "The directory is writable again");

    SDL_RemovePath(path);
    SDL_RemovePath(sub);
    SDL_RemovePath(dir);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_VFSCopy(void *arg) {
    (void)arg;
#ifdef SDL_LIBRETRO_DISABLE_VFS
    return TEST_SKIPPED;
#else
    char dir[1024], src[1024], dst[1024], empty[1024], nestedA[1024], nestedB[1024], nested[1024], under[1024];
    SDL_snprintf(dir, sizeof(dir), "%stest_vfs_copy", SDL_GetBasePath());
    SDL_snprintf(src, sizeof(src), "%s/src.bin", dir);
    SDL_snprintf(dst, sizeof(dst), "%s/dst.bin", dir);
    SDL_snprintf(empty, sizeof(empty), "%s/empty.bin", dir);
    SDL_snprintf(nestedA, sizeof(nestedA), "%s/a", dir);
    SDL_snprintf(nestedB, sizeof(nestedB), "%s/a/b", dir);
    SDL_snprintf(nested, sizeof(nested), "%s/a/b/copy.bin", dir);
    SDL_snprintf(under, sizeof(under), "%s/src.bin/copy.bin", dir);
    SDL_Libretro_VFS_SetReadonly(dst, 0);
    const char* cleanup[] = { nested, nestedB, nestedA, src, dst, empty, dir };
    for (size_t i = 0; i < SDL_arraysize(cleanup); i++) SDL_RemovePath(cleanup[i]);

    unsigned char data[10000];
    for (size_t i = 0; i < sizeof(data); i++) data[i] = (unsigned char)(i * 7);
    SDLTest_AssertCheck(SDL_CreateDirectory(dir) && SDL_SaveFile(src, data, sizeof(data)) && SDL_SaveFile(empty, "", 0), "Source files written");

    // Everything that can be checked up front fails in copy_begin.
    SDLTest_AssertCheck(SDL_Libretro_VFS_CopyBegin(NULL, dst, 0) == NULL && SDL_Libretro_VFS_CopyBegin(src, NULL, 0) == NULL &&
        SDL_Libretro_VFS_CopyBegin("", dst, 0) == NULL && SDL_Libretro_VFS_CopyBegin(src, "", 0) == NULL, "copy_begin without a path fails");
    SDLTest_AssertCheck(SDL_Libretro_VFS_CopyBegin(dst, src, RETRO_VFS_COPY_OVERWRITE) == NULL, "copy_begin from a missing source fails");
    SDLTest_AssertCheck(SDL_Libretro_VFS_CopyBegin(dir, dst, 0) == NULL, "copy_begin from a directory fails");
    SDLTest_AssertCheck(SDL_Libretro_VFS_CopyBegin(src, dir, RETRO_VFS_COPY_OVERWRITE) == NULL, "copy_begin onto a directory fails");
    SDLTest_AssertCheck(SDL_Libretro_VFS_CopyBegin(src, src, RETRO_VFS_COPY_OVERWRITE) == NULL, "copy_begin onto the source fails");
    char alias[1024];
    const char* srcName = SDL_strrchr(src, '/');
    SDL_snprintf(alias, sizeof(alias), "%.*s/.%s", (int)(srcName - src), src, srcName);
    SDLTest_AssertCheck(SDL_Libretro_VFS_CopyBegin(src, alias, RETRO_VFS_COPY_OVERWRITE) == NULL, "copy_begin onto another spelling of the source fails");
    SDLTest_AssertCheck(SDL_GetPathInfo(src, NULL) == true, "The source is still there");
    SDLTest_AssertCheck(SDL_Libretro_VFS_CopyBegin(src, under, 0) == NULL, "copy_begin under a file fails");
    SDLTest_AssertCheck(SDL_GetPathInfo(dst, NULL) == false, "Failed starts leave no destination");
    size_t size = 0;
    void* loaded = SDL_LoadFile(src, &size);
    SDLTest_AssertCheck(loaded != NULL && size == sizeof(data) && SDL_memcmp(loaded, data, size) == 0, "Failed starts leave the source alone");
    SDL_free(loaded);

    // A copy advances by at most the budget of each step.
    int64_t done = -1, total = -1;
    SDLTest_AssertCheck(SDL_Libretro_VFS_CopyStep(NULL, 0, &done, &total) == RETRO_VFS_COPY_FAILED, "copy_step without a handle fails");
    SDLTest_AssertCheck(SDL_Libretro_VFS_CopyClose(NULL) == -1, "copy_close without a handle returns -1");
    struct retro_vfs_copy_handle* copy = SDL_Libretro_VFS_CopyBegin(src, dst, 0);
    SDLTest_AssertCheck(copy != NULL, "copy_begin starts a copy");
    if (copy) {
        SDLTest_AssertCheck(SDL_Libretro_VFS_CopyStep(copy, 3000, &done, &total) == RETRO_VFS_COPY_RUNNING && done == 3000 && total == 10000,
            "The first step moves its budget, got %" SDL_PRIs64 " of %" SDL_PRIs64, done, total);
        SDLTest_AssertCheck(SDL_Libretro_VFS_CopyStep(copy, 1, &done, NULL) == RETRO_VFS_COPY_RUNNING && done == 3001, "A one-byte step moves one byte");
        SDLTest_AssertCheck(SDL_Libretro_VFS_CopyStep(copy, 0, &done, &total) == RETRO_VFS_COPY_DONE && done == 10000 && total == 10000,
            "The default budget finishes the copy, got %" SDL_PRIs64, done);
        SDLTest_AssertCheck(SDL_Libretro_VFS_CopyStep(copy, 0, NULL, NULL) == RETRO_VFS_COPY_DONE, "A finished copy stays done");
        SDLTest_AssertCheck(SDL_Libretro_VFS_CopyClose(copy) == 0, "copy_close reports the finished copy");
    }
    loaded = SDL_LoadFile(dst, &size);
    SDLTest_AssertCheck(loaded != NULL && size == sizeof(data) && SDL_memcmp(loaded, data, size) == 0, "The destination matches the source");
    SDL_free(loaded);

    // An existing destination needs RETRO_VFS_COPY_OVERWRITE, read-only or not.
    SDLTest_AssertCheck(SDL_Libretro_VFS_CopyBegin(src, dst, 0) == NULL, "copy_begin onto an existing file fails");
    SDLTest_AssertCheck(SDL_GetPathInfo(dst, NULL) == true, "The existing destination is kept");
    SDLTest_AssertCheck(SDL_Libretro_VFS_SetReadonly(dst, 1) == 0, "Destination made read-only");
    copy = SDL_Libretro_VFS_CopyBegin(empty, dst, RETRO_VFS_COPY_OVERWRITE);
    SDLTest_AssertCheck(copy != NULL, "copy_begin overwrites a read-only file");
    if (copy) {
        SDLTest_AssertCheck(SDL_Libretro_VFS_CopyStep(copy, 0, &done, &total) == RETRO_VFS_COPY_DONE && done == 0 && total == 0, "An empty file copies in one step");
        SDLTest_AssertCheck(SDL_Libretro_VFS_CopyClose(copy) == 0, "copy_close reports the finished copy");
    }
    SDL_PathInfo info;
    SDLTest_AssertCheck(SDL_GetPathInfo(dst, &info) && info.size == 0, "The destination was replaced by the empty file");

    // Closing a running copy cancels it and removes the partial destination.
    copy = SDL_Libretro_VFS_CopyBegin(src, dst, RETRO_VFS_COPY_OVERWRITE);
    SDLTest_AssertCheck(copy != NULL && SDL_Libretro_VFS_CopyStep(copy, 100, &done, NULL) == RETRO_VFS_COPY_RUNNING && done == 100, "A second copy is running");
    SDLTest_AssertCheck(SDL_Libretro_VFS_CopyClose(copy) == -1, "copy_close on a running copy returns -1");
    SDLTest_AssertCheck(SDL_GetPathInfo(dst, NULL) == false, "The partial destination is removed");

    // Missing parent directories are created.
    copy = SDL_Libretro_VFS_CopyBegin(src, nested, 0);
    SDLTest_AssertCheck(copy != NULL && SDL_Libretro_VFS_CopyStep(copy, SDL_MAX_SINT64, &done, NULL) == RETRO_VFS_COPY_DONE && done == 10000,
        "A copy into missing directories finishes in one large step");
    SDLTest_AssertCheck(SDL_Libretro_VFS_CopyClose(copy) == 0, "copy_close reports the finished copy");
    loaded = SDL_LoadFile(nested, &size);
    SDLTest_AssertCheck(loaded != NULL && size == sizeof(data) && SDL_memcmp(loaded, data, size) == 0, "The nested destination matches the source");
    SDL_free(loaded);

    for (size_t i = 0; i < SDL_arraysize(cleanup); i++) SDL_RemovePath(cleanup[i]);
    return TEST_COMPLETED;
#endif
}

#ifndef SDL_LIBRETRO_DISABLE_VFS
/* Appends fixed-size records of one letter through the shared handle. */
static int SDLCALL test_VFSAppendThread(void* userdata) {
    void** args = (void**)userdata;
    char record[64];
    SDL_memset(record, *(const char*)args[1], sizeof(record));
    for (int i = 0; i < 50; i++) {
        if (SDL_Libretro_VFS_WriteAt((struct retro_vfs_file_handle*)args[0], record, sizeof(record), RETRO_VFS_WRITE_AT_APPEND) != (int64_t)sizeof(record)) return 1;
    }
    return 0;
}
#endif

static int SDLCALL test_VFSPositional(void *arg) {
    (void)arg;
#ifdef SDL_LIBRETRO_DISABLE_VFS
    return TEST_SKIPPED;
#else
    char path[1024];
    char buf[16] = {0};
    SDL_snprintf(path, sizeof(path), "%stest_vfs_positional.bin", SDL_GetBasePath());
    SDLTest_AssertCheck(SDL_SaveFile(path, "0123456789", 10) == true, "File written");

    struct retro_vfs_file_handle* ro = SDL_Libretro_VFS_Open(path, RETRO_VFS_FILE_ACCESS_READ, 0);
    struct retro_vfs_file_handle* rw = SDL_Libretro_VFS_Open(path, RETRO_VFS_FILE_ACCESS_READ_WRITE | RETRO_VFS_FILE_ACCESS_UPDATE_EXISTING, 0);
    SDLTest_AssertCheck(ro != NULL && rw != NULL, "VFS open succeeded");
    if (!ro || !rw) return TEST_ABORTED;

    // Bad arguments fail everywhere.
    SDLTest_AssertCheck(SDL_Libretro_VFS_ReadAt(NULL, buf, 1, 0) == -1 && SDL_Libretro_VFS_ReadAt(ro, NULL, 1, 0) == -1, "read_at without a handle or buffer returns -1");
    SDLTest_AssertCheck(SDL_Libretro_VFS_ReadAt(ro, buf, 1, -1) == -1, "read_at at a negative offset returns -1");
    SDLTest_AssertCheck(SDL_Libretro_VFS_WriteAt(NULL, "a", 1, 0) == -1 && SDL_Libretro_VFS_WriteAt(rw, NULL, 1, 0) == -1, "write_at without a handle or buffer returns -1");

#ifdef SDL_LIBRETRO_VFS_HAVE_PREAD
    // read_at leaves the handle's position alone.
    SDLTest_AssertCheck(SDL_Libretro_VFS_Seek(ro, 2, RETRO_VFS_SEEK_POSITION_START) == 0, "Seek to 2");
    SDLTest_AssertCheck(SDL_Libretro_VFS_ReadAt(ro, buf, 4, 5) == 4 && SDL_memcmp(buf, "5678", 4) == 0, "read_at reads 4 bytes at 5");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Tell(ro) == 2, "read_at kept the position");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Read(ro, buf, 2) == 2 && SDL_memcmp(buf, "23", 2) == 0, "read continues from the position");
    SDLTest_AssertCheck(SDL_Libretro_VFS_ReadAt(ro, buf, sizeof(buf), 8) == 2 && SDL_memcmp(buf, "89", 2) == 0, "read_at stops at the end of the file");
    SDLTest_AssertCheck(SDL_Libretro_VFS_ReadAt(ro, buf, 4, 10) == 0 && SDL_Libretro_VFS_ReadAt(ro, buf, 4, 1000) == 0, "read_at at or past the end returns 0");
    SDLTest_AssertCheck(SDL_Libretro_VFS_ReadAt(ro, buf, 4, SDL_MAX_SINT64) == -1, "read_at past the addressable range returns -1");
    SDLTest_AssertCheck(SDL_Libretro_VFS_WriteAt(ro, "AB", 2, 0) == -1, "write_at on a read-only handle returns -1");
    SDLTest_AssertCheck(SDL_Libretro_VFS_WriteAt(ro, "AB", 2, RETRO_VFS_WRITE_AT_APPEND) == -1, "Appending on a read-only handle returns -1");

    // write_at leaves the position alone too, and is seen by read_at.
    SDLTest_AssertCheck(SDL_Libretro_VFS_WriteAt(rw, "AB", 2, 3) == 2, "write_at writes 2 bytes at 3");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Tell(rw) == 0, "write_at kept the position");
    SDLTest_AssertCheck(SDL_Libretro_VFS_ReadAt(ro, buf, 10, 0) == 10 && SDL_memcmp(buf, "012AB56789", 10) == 0, "read_at on another handle sees the write");
    SDLTest_AssertCheck(SDL_Libretro_VFS_WriteAt(rw, "", 0, 0) == -1, "write_at of nothing returns -1");

    // Appends start at the end of the file as it was opened, one after another.
    SDLTest_AssertCheck(SDL_Libretro_VFS_WriteAt(rw, "XY", 2, RETRO_VFS_WRITE_AT_APPEND) == 2, "First append succeeds");
    SDLTest_AssertCheck(SDL_Libretro_VFS_WriteAt(rw, "Z", 1, RETRO_VFS_WRITE_AT_APPEND) == 1, "Second append succeeds");
    SDLTest_AssertCheck(SDL_Libretro_VFS_ReadAt(rw, buf, sizeof(buf), 8) == 5 && SDL_memcmp(buf, "89XYZ", 5) == 0, "The appends follow the original end");
    SDLTest_AssertCheck(SDL_Libretro_VFS_Size(rw) == 13, "The file grew to 13 bytes");

    // A write-only handle can't be read at.
    struct retro_vfs_file_handle* wo = SDL_Libretro_VFS_Open(path, RETRO_VFS_FILE_ACCESS_WRITE, 0);
    SDLTest_AssertCheck(wo != NULL && SDL_Libretro_VFS_ReadAt(wo, buf, 1, 0) == -1, "read_at on a write-only handle returns -1");

    // Appends from several threads each land whole.
    char letters[4] = { 'a', 'b', 'c', 'd' };
    void* threadArgs[4][2];
    SDL_Thread* threads[4];
    for (int i = 0; i < 4; i++) {
        threadArgs[i][0] = wo;
        threadArgs[i][1] = &letters[i];
        threads[i] = SDL_CreateThread(test_VFSAppendThread, "vfs_append", threadArgs[i]);
    }
    for (int i = 0; i < 4; i++) {
        int status = 1;
        SDL_WaitThread(threads[i], &status);
        SDLTest_AssertCheck(status == 0, "Append thread %d wrote every record", i);
    }
    int counts[4] = {0};
    bool whole = true;
    for (int i = 0; i < 200 && wo; i++) {
        char record[64];
        if (SDL_Libretro_VFS_ReadAt(ro, record, sizeof(record), (int64_t)i * 64) != 64) { whole = false; break; }
        for (size_t j = 1; j < sizeof(record); j++) whole = whole && record[j] == record[0];
        if (record[0] >= 'a' && record[0] <= 'd') counts[record[0] - 'a']++;
    }
    SDLTest_AssertCheck(whole && counts[0] == 50 && counts[1] == 50 && counts[2] == 50 && counts[3] == 50, "All 200 records landed whole");
    SDLTest_AssertCheck(SDL_Libretro_VFS_ReadAt(ro, buf, 1, 200 * 64) == 0, "Nothing follows the records");
    if (wo) SDL_Libretro_VFS_Close(wo);
#else
    // No positional I/O here: the core is told to seek and read instead.
    SDLTest_AssertCheck(SDL_Libretro_VFS_ReadAt(ro, buf, 4, 0) == -1, "read_at is unsupported");
    SDLTest_AssertCheck(SDL_Libretro_VFS_WriteAt(rw, "AB", 2, 0) == -1, "write_at is unsupported");
#endif

    SDL_Libretro_VFS_Close(ro);
    SDL_Libretro_VFS_Close(rw);
    SDL_RemovePath(path);
    return TEST_COMPLETED;
#endif
}

#ifndef SDL_LIBRETRO_DISABLE_VFS
/* Custom VFS callbacks that defer to the SDL VFS. */
static bool test_VFSReaddirCustom(struct retro_vfs_dir_handle* dirstream) {
    return SDL_Libretro_VFS_Readdir(dirstream);
}
static int64_t test_VFSReadCustom(struct retro_vfs_file_handle* stream, void* s, uint64_t len) {
    return SDL_Libretro_VFS_Read(stream, s, len);
}
static int64_t test_VFSWriteCustom(struct retro_vfs_file_handle* stream, const void* s, uint64_t len) {
    return SDL_Libretro_VFS_Write(stream, s, len);
}
#endif

static int SDLCALL test_VFSVersion(void *arg) {
    (void)arg;
#ifdef SDL_LIBRETRO_DISABLE_VFS
    return TEST_SKIPPED;
#else
    SDL_Libretro* lr = SDL_Libretro_Create();

    // The SDL VFS provides every callback up to v6, whichever version is asked for.
    for (uint32_t want = 1; want <= 6; want++) {
        struct retro_vfs_interface_info info = { want, NULL };
        SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VFS_INTERFACE, &info) == true, "GET_VFS_INTERFACE v%u succeeds", want);
        SDLTest_AssertCheck(info.required_interface_version == 6 && info.iface == &lr->vfs_interface, "v%u is answered with v6, got v%u", want, info.required_interface_version);
    }
    const struct retro_vfs_interface* vfs = &lr->vfs_interface;
    SDLTest_AssertCheck(vfs->set_readonly && vfs->get_mtime && vfs->set_mtime && vfs->copy_begin && vfs->copy_step && vfs->copy_close && vfs->dirent_stat,
        "Every v5 callback is provided");
    SDLTest_AssertCheck(vfs->read_at && vfs->write_at, "Every v6 callback is provided");

    // Newer versions are rejected, leaving the request untouched.
    struct retro_vfs_interface_info newer = { 7, NULL };
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VFS_INTERFACE, &newer) == false, "GET_VFS_INTERFACE v7 is rejected");
    SDLTest_AssertCheck(newer.required_interface_version == 7 && newer.iface == NULL, "A rejected request is left untouched");

    // A custom read or write doesn't get the SDL read_at or write_at put on its
    // handles: the interface stops at v5.
    struct retro_vfs_interface custom;
    struct retro_vfs_interface_info info = { 5, NULL };
    struct retro_vfs_interface_info six = { 6, NULL };
    SDL_zero(custom);
    custom.read = test_VFSReadCustom;
    SDL_Libretro_SetVFS(lr, &custom);
    SDLTest_AssertCheck(lr->vfs_interface.read_at == NULL && lr->vfs_interface.write_at == SDL_Libretro_VFS_WriteAt, "A custom read gets no SDL read_at");
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VFS_INTERFACE, &info) == true && info.required_interface_version == 5,
        "A custom read is answered with v5, got v%u", info.required_interface_version);
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VFS_INTERFACE, &six) == false, "v6 is rejected with a custom read");
    SDL_zero(custom);
    custom.write = test_VFSWriteCustom;
    SDL_Libretro_SetVFS(lr, &custom);
    info.required_interface_version = 1;
    SDLTest_AssertCheck(lr->vfs_interface.write_at == NULL && lr->vfs_interface.read_at == SDL_Libretro_VFS_ReadAt, "A custom write gets no SDL write_at");
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VFS_INTERFACE, &info) == true && info.required_interface_version == 5,
        "A custom write is answered with v5, got v%u", info.required_interface_version);

    // Its own read_at and write_at bring v6 back.
    custom.read = test_VFSReadCustom;
    custom.read_at = SDL_Libretro_VFS_ReadAt;
    custom.write_at = SDL_Libretro_VFS_WriteAt;
    SDL_Libretro_SetVFS(lr, &custom);
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VFS_INTERFACE, &six) == true && six.required_interface_version == 6,
        "Custom read_at and write_at are answered with v6");

    // A custom readdir doesn't get the SDL dirent_stat: the interface stops at v4.
    SDL_zero(custom);
    custom.readdir = test_VFSReaddirCustom;
    SDL_Libretro_SetVFS(lr, &custom);
    info.required_interface_version = 4;
    struct retro_vfs_interface_info five = { 5, NULL };
    SDLTest_AssertCheck(lr->vfs_interface.dirent_stat == NULL && lr->vfs_interface.copy_begin == SDL_Libretro_VFS_CopyBegin, "A custom readdir gets no SDL dirent_stat");
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VFS_INTERFACE, &info) == true && info.required_interface_version == 4,
        "A custom readdir is answered with v4, got v%u", info.required_interface_version);
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VFS_INTERFACE, &five) == false, "v5 is rejected with a custom readdir");

    SDL_Libretro_SetVFS(lr, NULL);
    six.required_interface_version = 6;
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_VFS_INTERFACE, &six) == true && six.required_interface_version == 6,
        "SetVFS(NULL) restores v6");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
#endif
}

#ifndef SDL_LIBRETRO_DISABLE_VFS
/* A VFS open override that counts its calls, then defers to the SDL VFS. */
static int test_vfsOpenCalls = 0;
static struct retro_vfs_file_handle* test_VFSOpenCounted(const char* path, unsigned mode, unsigned hints) {
    test_vfsOpenCalls++;
    return SDL_Libretro_VFS_Open(path, mode, hints);
}
#endif

static int SDLCALL test_SetVFS(void *arg) {
    (void)arg;
#if defined(SDL_LIBRETRO_DISABLE_VFS) || !defined(TEST_CORE_PATH)
    return TEST_SKIPPED;
#else
    SDL_Libretro_SetVFS(NULL, NULL);
    SDL_Libretro* lr = SDL_Libretro_Create();
#if defined(SDL_LIBRETRO_ENABLE_PHYSFS) && !defined(SDL_LIBRETRO_DISABLE_PHYSFS)
    SDLTest_AssertCheck(lr->vfs_interface.open == SDL_Libretro_PhysFS_VFS_Open, "Fresh context routes the VFS through PhysFS");
#else
    SDLTest_AssertCheck(lr->vfs_interface.open == SDL_Libretro_VFS_Open, "Fresh context uses the SDL VFS");
#endif

    // The interface is copied, and NULL members fall back to the SDL VFS.
    struct retro_vfs_interface custom;
    SDL_zero(custom);
    custom.open = test_VFSOpenCounted;
    SDL_Libretro_SetVFS(lr, &custom);
    custom.open = NULL;
    SDLTest_AssertCheck(lr->vfs_interface.open == test_VFSOpenCounted, "SetVFS installs the custom open");
    SDLTest_AssertCheck(lr->vfs_interface.read == SDL_Libretro_VFS_Read && lr->vfs_interface.close == SDL_Libretro_VFS_Close,
        "NULL members fall back to the SDL VFS");

    // A full-path core opens its content through the custom VFS.
    char path[1024];
    SDL_snprintf(path, sizeof(path), "%stest_set_vfs.vfs", SDL_GetBasePath());
    SDLTest_AssertCheck(SDL_SaveFile(path, "SETVFS", 6) == true, "Content file written");
    test_vfsOpenCalls = 0;
    SDLTest_AssertCheck(SDL_Libretro_LoadCore(lr, TEST_CORE_PATH) == true, "LoadCore succeeds");
    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, path) == true, "LoadGame succeeds");
    SDLTest_AssertCheck(test_vfsOpenCalls > 0, "Core opened the content through the custom VFS");
    void* sram = SDL_Libretro_GetMemoryData(lr, RETRO_MEMORY_SAVE_RAM, NULL);
    SDLTest_AssertCheck(sram && SDL_memcmp(sram, "SETVFS", 6) == 0, "Core read the content through the custom VFS");
    SDL_Libretro_UnloadCore(lr);

    SDL_Libretro_SetVFS(lr, NULL);
    SDLTest_AssertCheck(lr->vfs_interface.open == SDL_Libretro_VFS_Open, "SetVFS(NULL) restores the SDL VFS");

#if defined(SDL_LIBRETRO_ENABLE_PHYSFS) && !defined(SDL_LIBRETRO_DISABLE_PHYSFS)
    SDLTest_AssertCheck(SDL_PhysFS_WasInit(), "Create starts PhysFS");
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_Init(NULL) == false, "PhysFS_Init(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_Init(lr) == true, "PhysFS_Init succeeds");
    SDLTest_AssertCheck(SDL_PhysFS_WasInit(), "PhysFS is running");
    SDLTest_AssertCheck(lr->vfs_interface.open == SDL_Libretro_PhysFS_VFS_Open, "PhysFS_Init routes the VFS through PhysFS");
    SDLTest_AssertCheck(lr->vfs_interface.remove == SDL_Libretro_VFS_Remove, "PhysFS keeps the SDL VFS for the rest");
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_Init(lr) == true, "PhysFS_Init is safe to call again");

    // Files outside PhysFS fall through to the SDL VFS.
    struct retro_vfs_file_handle* h = lr->vfs_interface.open(path, RETRO_VFS_FILE_ACCESS_READ, 0);
    char buf[8] = {0};
    SDLTest_AssertCheck(h != NULL && lr->vfs_interface.read(h, buf, 6) == 6 && SDL_memcmp(buf, "SETVFS", 6) == 0,
        "PhysFS VFS opens files outside PhysFS");
    if (h) lr->vfs_interface.close(h);
    struct retro_vfs_dir_handle* base = lr->vfs_interface.opendir(SDL_GetBasePath(), true);
    bool baseListed = false;
    while (base && lr->vfs_interface.readdir(base)) {
        if (SDL_strcmp(lr->vfs_interface.dirent_get_name(base), "test_set_vfs.vfs") == 0) {
            baseListed = !lr->vfs_interface.dirent_is_dir(base);
        }
    }
    SDLTest_AssertCheck(baseListed, "PhysFS VFS lists directories outside PhysFS");
    if (base) lr->vfs_interface.closedir(base);

#ifdef TEST_CONTENT_ZIP_PATH
    // Only the archive mount point is served out of PhysFS: a relative path
    // that happens to match another mount falls through to the SDL VFS.
    SDLTest_AssertCheck(SDL_PhysFS_Mount(TEST_CONTENT_ZIP_PATH, "elsewhere", true), "Mounted an archive away from the mount point");
    SDLTest_AssertCheck(SDL_PhysFS_GetPathInfo("elsewhere/test_content.txt", NULL), "PhysFS sees the file in the other mount");
    SDLTest_AssertCheck(lr->vfs_interface.stat_64("elsewhere/test_content.txt", NULL) == 0, "VFS stat ignores other PhysFS mounts");
    SDLTest_AssertCheck(lr->vfs_interface.open("elsewhere/test_content.txt", RETRO_VFS_FILE_ACCESS_READ, 0) == NULL, "VFS open ignores other PhysFS mounts");
    SDLTest_AssertCheck(lr->vfs_interface.opendir("elsewhere", true) == NULL, "VFS opendir ignores other PhysFS mounts");
    SDL_PhysFS_Unmount(TEST_CONTENT_ZIP_PATH);
    SDLTest_AssertCheck(SDL_PhysFS_Mount(TEST_CONTENT_ZIP_PATH, SDL_LIBRETRO_PHYSFS_MOUNT_POINT, true), "Mounted an archive at the mount point");
    SDLTest_AssertCheck((lr->vfs_interface.stat_64(SDL_LIBRETRO_PHYSFS_MOUNT_POINT "/test_content.txt", NULL) & RETRO_VFS_STAT_IS_VALID) != 0, "VFS stat sees the mount point");
    SDLTest_AssertCheck((lr->vfs_interface.stat_64(SDL_LIBRETRO_PHYSFS_MOUNT_POINT, NULL) & RETRO_VFS_STAT_IS_DIRECTORY) != 0, "VFS stat sees the mount point itself");
    struct retro_vfs_dir_handle* dir = lr->vfs_interface.opendir(SDL_LIBRETRO_PHYSFS_MOUNT_POINT, true);
    SDLTest_AssertCheck(dir != NULL, "VFS opendir lists the mount point");
    bool listed = false;
    while (dir && lr->vfs_interface.readdir(dir)) {
        if (SDL_strcmp(lr->vfs_interface.dirent_get_name(dir), "test_content.txt") == 0) {
            listed = !lr->vfs_interface.dirent_is_dir(dir);
        }
    }
    SDLTest_AssertCheck(listed, "VFS readdir lists the archive's file");
    if (dir) lr->vfs_interface.closedir(dir);
    SDL_PhysFS_Unmount(TEST_CONTENT_ZIP_PATH);
#endif

    // PhysFS_Quit restores the VFS and shuts PhysFS down, and is safe to call
    // again.
    SDL_Libretro_PhysFS_Quit(lr);
    SDLTest_AssertCheck(lr->vfs_interface.stat_64 == SDL_Libretro_VFS_Stat64, "PhysFS_Quit takes the overrides out");
    SDLTest_AssertCheck(lr->vfs_interface.open == SDL_Libretro_VFS_Open, "PhysFS_Quit restores the SDL VFS");
    SDLTest_AssertCheck(SDL_PhysFS_WasInit() == false, "PhysFS_Quit shuts PhysFS down");
    SDL_Libretro_PhysFS_Quit(lr);
    SDLTest_AssertCheck(SDL_PhysFS_WasInit() == false, "PhysFS_Quit is safe to call again");

    // PhysFS_Init starts it again.
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_Init(lr) == true, "PhysFS_Init starts PhysFS again");
    SDLTest_AssertCheck(SDL_PhysFS_WasInit(), "PhysFS is running again");
    SDLTest_AssertCheck(lr->vfs_interface.open == SDL_Libretro_PhysFS_VFS_Open, "VFS is routed through PhysFS again");
#else
    SDLTest_AssertCheck(SDL_Libretro_PhysFS_Init(lr) == false, "PhysFS_Init fails without SDL_LIBRETRO_ENABLE_PHYSFS");
#endif

    SDL_Libretro_Destroy(lr);
#if defined(SDL_LIBRETRO_ENABLE_PHYSFS) && !defined(SDL_LIBRETRO_DISABLE_PHYSFS)
    SDLTest_AssertCheck(SDL_PhysFS_WasInit() == false, "Destroy shuts PhysFS down");
#endif
    SDL_RemovePath(path);
    return TEST_COMPLETED;
#endif
}

/**
 * Drains the SDL event queue, counting events of the given type and keeping
 * the last one seen in *last (when non-NULL).
 */
static int test_DrainEvents(Uint32 type, SDL_Event* last) {
    int count = 0;
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        if (event.type == type) {
            count++;
            if (last != NULL) {
                *last = event;
            }
        }
    }
    return count;
}

/**
 * An event watch that implements the env command in its userdata: marks the
 * event handled for the core by setting user.code.
 */
static bool SDLCALL test_EventsWatch(void* userdata, SDL_Event* event) {
    if (event->type == (Uint32)(uintptr_t)userdata) {
        event->user.code = 1;
    }
    return true;
}

/**
 * An event filter that claims the env command in its userdata and drops it,
 * so SDL_PushEvent() returns false even though the command was handled.
 */
static bool SDLCALL test_EventsFilterClaim(void* userdata, SDL_Event* event) {
    if (event->type == (Uint32)(uintptr_t)userdata) {
        event->user.code = 1;
        return false;
    }
    return true;
}

/* Counts the "Unhandled environment callback" warnings into userdata. */
static void SDLCALL test_CountUnhandledWarnings(void* userdata, int category, SDL_LogPriority priority, const char* message) {
    (void)category;
    (void)priority;
    if (SDL_strstr(message, "Unhandled environment callback")) (*(int*)userdata)++;
}

/* Unhandled commands reach the application on every call, but are only warned about once. */
static int SDLCALL test_EventsUnhandled(void *arg) {
    (void)arg;
#ifndef TEST_CORE_PATH
    SDLTest_AssertCheck(false, "TEST_CORE_PATH not defined");
    return TEST_COMPLETED;
#else
    SDL_Init(SDL_INIT_EVENTS);
    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    const Uint32 cameraEvent = SDL_EVENT_LIBRETRO_ENVIRONMENT(RETRO_ENVIRONMENT_GET_CAMERA_INTERFACE);
    const Uint32 achievementsEvent = SDL_EVENT_LIBRETRO_ENVIRONMENT(RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS);

    SDL_LogOutputFunction prevLog;
    void* prevLogData;
    SDL_GetLogOutputFunction(&prevLog, &prevLogData);
    int warnings = 0;
    SDL_SetLogOutputFunction(test_CountUnhandledWarnings, &warnings);

    // A command probed repeatedly warns once, and pushes an event each time.
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    int payload = 7;
    for (int i = 0; i < 3; i++) {
        SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_CAMERA_INTERFACE, &payload) == false,
            "An unwatched command reports unhandled");
    }
    SDLTest_AssertCheck(warnings == 1, "The command is warned about once, got %d", warnings);
    SDLTest_AssertCheck(test_DrainEvents(cameraEvent, NULL) == 3, "Each call pushes an event");
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_LOCATION_INTERFACE, &payload);
    SDLTest_AssertCheck(warnings == 2, "Another command gets its own warning, got %d", warnings);

    // Achievements support is announced by most cores, so it's never warned
    // about, but a watch can still implement it.
    bool supported = true;
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS, &supported) == false,
        "Unwatched achievements support reports unhandled");
    SDLTest_AssertCheck(warnings == 2, "Achievements support isn't warned about, got %d", warnings);
    SDL_Event received;
    SDL_zero(received);
    SDLTest_AssertCheck(test_DrainEvents(achievementsEvent, &received) == 1 && received.user.data2 == &supported,
        "Achievements support is pushed as an event with the core's data");
    SDL_AddEventWatch(test_EventsWatch, (void*)(uintptr_t)achievementsEvent);
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_SUPPORT_ACHIEVEMENTS, &supported) == true,
        "A watch implements achievements support");
    SDL_RemoveEventWatch(test_EventsWatch, (void*)(uintptr_t)achievementsEvent);

    // The next core warns afresh.
    SDL_Libretro_UnloadCore(lr);
    SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_GET_CAMERA_INTERFACE, &payload);
    SDLTest_AssertCheck(warnings == 3, "The command is warned about again after a reload, got %d", warnings);

    SDL_SetLogOutputFunction(prevLog, prevLogData);
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    SDL_Libretro_Destroy(lr);
    SDL_QuitSubSystem(SDL_INIT_EVENTS);
    return TEST_COMPLETED;
#endif
}

static int SDLCALL test_EventRange(void *arg) {
    (void)arg;

    // Creating a context reserves the fixed SDL_EVENT_LIBRETRO range, so
    // later application registrations land past it.
    SDL_Libretro* lr = SDL_Libretro_Create();
    const Uint32 first = SDL_RegisterEvents(1);
    SDLTest_AssertCheck(first != 0, "SDL_RegisterEvents still has room after Create");
    SDLTest_AssertCheck(first < SDL_EVENT_LIBRETRO || first > SDL_EVENT_LIBRETRO_LAST,
        "A registered event (0x%x) is outside the libretro range", first);
    SDLTest_AssertCheck(first > SDL_EVENT_LIBRETRO_LAST,
        "Registrations after Create come after the libretro range");

    // There is one context at a time.
    SDLTest_AssertCheck(SDL_Libretro_Create() == NULL, "A second context can't be created while one exists");
    SDLTest_AssertCheck(SDL_strstr(SDL_GetError(), "already exists") != NULL, "The error says why, got '%s'", SDL_GetError());

    // The range is reserved once per process, not each time a context is created.
    SDL_Libretro_Destroy(lr);
    lr = SDL_Libretro_Create();
    SDLTest_AssertCheck(lr != NULL, "A context can be created again once the first is destroyed");
    const Uint32 second = SDL_RegisterEvents(1);
    SDLTest_AssertCheck(second == first + 1, "A new context doesn't reserve the range again");

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

static int SDLCALL test_Events(void *arg) {
    (void)arg;

    // The event space sits in the SDL user event range, with every
    // environment command below the lifecycle events.
    SDLTest_AssertCheck(SDL_EVENT_LIBRETRO >= SDL_EVENT_USER, "SDL_EVENT_LIBRETRO is a user event");
    SDLTest_AssertCheck(SDL_EVENT_LIBRETRO_LAST <= SDL_EVENT_LAST, "The libretro events fit the SDL event range");
    SDLTest_AssertCheck(SDL_EVENT_LIBRETRO_GEOMETRY_CHANGED <= SDL_EVENT_LIBRETRO_LAST, "The lifecycle events fit the libretro range");
    SDLTest_AssertCheck(SDL_EVENT_LIBRETRO_ENVIRONMENT(RETRO_ENVIRONMENT_GET_LOCATION_INTERFACE) == (SDL_EVENT_LIBRETRO | RETRO_ENVIRONMENT_GET_LOCATION_INTERFACE),
        "Plain commands OR directly onto SDL_EVENT_LIBRETRO");
    SDLTest_AssertCheck(SDL_EVENT_LIBRETRO_ENVIRONMENT(RETRO_ENVIRONMENT_SET_HW_SHARED_CONTEXT) != SDL_EVENT_LIBRETRO_ENVIRONMENT(RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS),
        "An experimental command doesn't collide with the plain one sharing its number");
    SDLTest_AssertCheck(SDL_EVENT_LIBRETRO_ENVIRONMENT(RETRO_ENVIRONMENT_EXPERIMENTAL | 0x3FF) <= SDL_EVENT_LIBRETRO_ENVIRONMENT_LAST &&
        SDL_EVENT_LIBRETRO_ENVIRONMENT(RETRO_ENVIRONMENT_PRIVATE | 0x3FF) <= SDL_EVENT_LIBRETRO_ENVIRONMENT_LAST &&
        SDL_EVENT_LIBRETRO_ENVIRONMENT_LAST < (Uint32)SDL_EVENT_LIBRETRO_CORE_LOADED,
        "Env events stay below the lifecycle events");
    SDLTest_AssertCheck(SDL_LIBRETRO_ENVIRONMENT_COMMAND(SDL_EVENT_LIBRETRO_ENVIRONMENT(RETRO_ENVIRONMENT_SET_HW_SHARED_CONTEXT)) == RETRO_ENVIRONMENT_SET_HW_SHARED_CONTEXT &&
        SDL_LIBRETRO_ENVIRONMENT_COMMAND(SDL_EVENT_LIBRETRO_ENVIRONMENT(RETRO_ENVIRONMENT_GET_LOCATION_INTERFACE)) == RETRO_ENVIRONMENT_GET_LOCATION_INTERFACE,
        "SDL_LIBRETRO_ENVIRONMENT_COMMAND() recovers the command, flags included");

    SDL_Init(SDL_INIT_EVENTS);
    SDL_Libretro* lr = SDL_Libretro_Create();
    const Uint32 cameraEvent = SDL_EVENT_LIBRETRO_ENVIRONMENT(RETRO_ENVIRONMENT_GET_CAMERA_INTERFACE);

    // A command number the event range can't hold isn't reported at all,
    // rather than posing as another command or a lifecycle event.
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    SDLTest_AssertCheck(SDL_Libretro_PushEnvEvent(lr, 0xF06, NULL) == false, "An out-of-range command reports unhandled");
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_SHUTDOWN, NULL) == 0, "An out-of-range command can't pose as SHUTDOWN");

    // An unwatched env command lands in the queue with the context in data1
    // and the core's pointer in data2, and reports unhandled to the core.
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
    int payload = 7;
    SDLTest_AssertCheck(SDL_Libretro_PushEnvEvent(lr, RETRO_ENVIRONMENT_GET_CAMERA_INTERFACE, &payload) == false,
        "An unwatched env event reports unhandled");
    SDL_Event received;
    SDL_zero(received);
    SDLTest_AssertCheck(test_DrainEvents(cameraEvent, &received) == 1, "The env event is queued once");
    SDLTest_AssertCheck(received.user.data1 == lr, "data1 carries the context");
    SDLTest_AssertCheck(received.user.data2 == &payload, "data2 carries the core's data pointer");
    SDLTest_AssertCheck(received.user.code == 0, "An unclaimed event has a zero code");

    // A watch runs synchronously inside the push; setting user.code there
    // reports the command handled to the core.
    SDL_AddEventWatch(test_EventsWatch, (void*)(uintptr_t)cameraEvent);
    SDLTest_AssertCheck(SDL_Libretro_PushEnvEvent(lr, RETRO_ENVIRONMENT_GET_CAMERA_INTERFACE, &payload) == true,
        "A watch that sets user.code marks the env command handled");
    SDL_RemoveEventWatch(test_EventsWatch, (void*)(uintptr_t)cameraEvent);
    SDLTest_AssertCheck(test_DrainEvents(cameraEvent, NULL) == 0,
        "A claimed env command is consumed by the watch, not queued");

    // With an earlier unclaimed copy of the same command still queued, a
    // claimed push removes exactly its own copy and leaves the earlier one.
    int earlier = 1, claimed = 2;
    SDLTest_AssertCheck(SDL_Libretro_PushEnvEvent(lr, RETRO_ENVIRONMENT_GET_CAMERA_INTERFACE, &earlier) == false,
        "The earlier env event is left unclaimed");
    SDL_AddEventWatch(test_EventsWatch, (void*)(uintptr_t)cameraEvent);
    SDLTest_AssertCheck(SDL_Libretro_PushEnvEvent(lr, RETRO_ENVIRONMENT_GET_CAMERA_INTERFACE, &claimed) == true,
        "The later env event is claimed");
    SDL_RemoveEventWatch(test_EventsWatch, (void*)(uintptr_t)cameraEvent);
    SDL_zero(received);
    SDLTest_AssertCheck(test_DrainEvents(cameraEvent, &received) == 1,
        "Only one copy of the command remains queued");
    SDLTest_AssertCheck(received.user.data2 == &earlier,
        "The earlier unclaimed copy remains, not the claimed one");

    // A filter that claims the command and drops the event still reports
    // it handled, even though SDL_PushEvent() returns false.
    SDL_SetEventFilter(test_EventsFilterClaim, (void*)(uintptr_t)cameraEvent);
    SDLTest_AssertCheck(SDL_Libretro_PushEnvEvent(lr, RETRO_ENVIRONMENT_GET_CAMERA_INTERFACE, &payload) == true,
        "A filter that sets user.code marks the env command handled");
    SDL_SetEventFilter(NULL, NULL);
    SDLTest_AssertCheck(test_DrainEvents(cameraEvent, NULL) == 0,
        "A filter-claimed env command is not queued");

#if defined(TEST_CORE_PATH) && defined(TEST_CONTENT_PATH)
    // Real loads push the lifecycle events, with the loaded name in data2;
    // registering the core's options coalesces into one OPTIONS_CHANGED.
    SDLTest_AssertCheck(SDL_Libretro_LoadCore(lr, TEST_CORE_PATH) == true, "LoadCore succeeds");
    int coreLoadedCount = 0, optionsChangedCount = 0;
    SDL_Event pumped;
    while (SDL_PollEvent(&pumped)) {
        if (pumped.type == SDL_EVENT_LIBRETRO_CORE_LOADED) {
            coreLoadedCount++;
            received = pumped;
        } else if (pumped.type == SDL_EVENT_LIBRETRO_OPTIONS_CHANGED) {
            optionsChangedCount++;
        }
    }
    SDLTest_AssertCheck(coreLoadedCount == 1, "CORE_LOADED is pushed after a core loads");
    SDLTest_AssertCheck(optionsChangedCount == 1, "Option registration coalesces into one OPTIONS_CHANGED");
    SDLTest_AssertCheck(received.user.data1 == lr, "CORE_LOADED carries the context");
    SDLTest_AssertCheck(received.user.data2 == SDL_Libretro_GetCoreName(lr),
        "CORE_LOADED data2 is the core name");

    // Value changes coalesce too.
    SDLTest_AssertCheck(SDL_Libretro_SetOptionValue(lr, "test_option_a", "off") == true, "SetOptionValue succeeds");
    SDL_Libretro_ResetAllOptions(lr);
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_OPTIONS_CHANGED, NULL) == 1,
        "Value changes coalesce into one OPTIONS_CHANGED");

    // Re-sending an option's current visibility, as display callbacks do, is
    // not a change.
    struct retro_core_option_display display = { "test_option_b", false };
    SDL_Libretro_AreOptionsDirty(lr);
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &display) == true,
        "SET_CORE_OPTIONS_DISPLAY is handled");
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_OPTIONS_CHANGED, NULL) == 0,
        "Unchanged visibility pushes nothing");
    SDLTest_AssertCheck(SDL_Libretro_AreOptionsDirty(lr) == false, "Unchanged visibility leaves options clean");
    display.visible = true;
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &display);
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_OPTIONS_CHANGED, NULL) == 1,
        "A visibility flip pushes OPTIONS_CHANGED");
    SDLTest_AssertCheck(SDL_Libretro_AreOptionsDirty(lr) == true, "A visibility flip dirties options");

    // New OSD messages push MESSAGE with the queued text; refreshes don't.
    SDL_Libretro_SetMessage(lr, "Hello", 5.0);
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_MESSAGE, &received) == 1, "A new message pushes MESSAGE");
    SDLTest_AssertCheck(received.user.data2 != NULL && SDL_strcmp((const char*)received.user.data2, "Hello") == 0,
        "MESSAGE data2 carries the text");
    SDL_Libretro_SetMessage(lr, "Hello", 9.0);
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_MESSAGE, NULL) == 0, "A refreshed message pushes nothing");
    SDL_Libretro_SetMessage(lr, "", 0.0);

    // A message freed before its event is polled withdraws the event, so
    // data2 never dangles.
    SDL_Libretro_SetMessage(lr, "Brief", 0.0);
    SDL_Libretro_SetMessage(lr, "Cleared", 5.0);
    SDL_Delay(2);
    SDL_Libretro_GetMessageCount(lr); // expires "Brief"
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_MESSAGE, &received) == 1, "An expired message's event is withdrawn");
    SDLTest_AssertCheck(received.user.data2 != NULL && SDL_strcmp((const char*)received.user.data2, "Cleared") == 0,
        "The live message's event remains");
    SDL_Libretro_SetMessage(lr, "Pending", 5.0);
    SDL_Libretro_SetMessage(lr, "", 0.0);
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_MESSAGE, NULL) == 0, "Clearing the queue withdraws its events");

    // A message set again after it expired is new, and pushes MESSAGE again.
    SDL_Libretro_SetMessage(lr, "State saved", 0.0);
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_MESSAGE, NULL) == 1, "The first showing pushes MESSAGE");
    SDL_Delay(2);
    SDLTest_AssertCheck(SDL_Libretro_GetMessage(lr) == NULL, "The message has expired");
    SDL_Libretro_SetMessage(lr, "State saved", 5.0);
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_MESSAGE, &received) == 1, "A message set again after expiring pushes MESSAGE");
    SDLTest_AssertCheck(received.user.data2 != NULL && SDL_strcmp((const char*)received.user.data2, "State saved") == 0, "The repeated MESSAGE carries the text");
    SDL_Libretro_SetMessage(lr, "", 0.0);

    // SDL_Libretro_Update() expires messages on its own, even with no game loaded.
    SDL_Libretro_SetMessage(lr, "Fleeting", 0.0);
    SDL_Libretro_SetMessage(lr, "Lasting", 5.0);
    SDL_Delay(2);
    SDL_Libretro_Update(lr);
    SDLTest_AssertCheck(lr->osdQueueCount == 1, "Update frees the expired message, %d queued", lr->osdQueueCount);
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_MESSAGE, &received) == 1, "Update withdraws the expired message's event");
    SDLTest_AssertCheck(received.user.data2 != NULL && SDL_strcmp((const char*)received.user.data2, "Lasting") == 0, "Update keeps the live message's event");
    SDL_Libretro_SetMessage(lr, "", 0.0);

    SDLTest_AssertCheck(SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH) == true, "LoadGame succeeds");
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_GAME_LOADED, &received) == 1,
        "GAME_LOADED is pushed after a game loads");
    SDLTest_AssertCheck(received.user.data2 == SDL_Libretro_GetGameName(lr),
        "GAME_LOADED data2 is the game name");

    // A frame of a new size pushes GEOMETRY_CHANGED once; the same size again
    // pushes nothing.
    static Uint16 frame[256 * 224];
    SDL_Libretro_VideoRefresh(frame, 256, 224, 256 * sizeof(Uint16));
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_GEOMETRY_CHANGED, NULL) == 1,
        "GEOMETRY_CHANGED is pushed for a new frame size");
    SDL_Libretro_VideoRefresh(frame, 256, 224, 256 * sizeof(Uint16));
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_GEOMETRY_CHANGED, NULL) == 0,
        "An unchanged frame size pushes nothing");

    // Commands the library handles get curated events after the handling.
    struct retro_game_geometry geometry = { 640, 480, 640, 480, 2.0f };
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_GEOMETRY, &geometry) == true,
        "SET_GEOMETRY is handled");
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_GEOMETRY_CHANGED, NULL) == 1,
        "GEOMETRY_CHANGED is pushed for SET_GEOMETRY");
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_GEOMETRY, &geometry) == true,
        "A repeated SET_GEOMETRY is handled");
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_GEOMETRY_CHANGED, NULL) == 0,
        "An unchanged geometry pushes nothing");

    // A new base size with the same aspect is a change too, and the frame of
    // that size that follows isn't reported again.
    geometry.base_width = 128;
    geometry.base_height = 112;
    SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SET_GEOMETRY, &geometry);
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_GEOMETRY_CHANGED, NULL) == 1,
        "GEOMETRY_CHANGED is pushed for a new base size");
    SDL_Libretro_VideoRefresh(frame, 128, 112, 128 * sizeof(Uint16));
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_GEOMETRY_CHANGED, NULL) == 0,
        "A frame of the announced size pushes nothing");
    SDLTest_AssertCheck(SDL_Libretro_EnvironmentCallback(RETRO_ENVIRONMENT_SHUTDOWN, NULL) == true,
        "SHUTDOWN is handled");
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_SHUTDOWN, NULL) == 1,
        "SHUTDOWN is pushed");
    SDLTest_AssertCheck(SDL_Libretro_ShouldQuit(lr) == true, "ShouldQuit reflects the shutdown");

    // Unloading pushes the unload pair: game first, then the core.
    SDL_Libretro_UnloadCore(lr);
    int gameUnloaded = 0, coreUnloaded = 0;
    SDL_Event drained;
    while (SDL_PollEvent(&drained)) {
        if (drained.type == SDL_EVENT_LIBRETRO_GAME_UNLOADED) {
            gameUnloaded++;
        } else if (drained.type == SDL_EVENT_LIBRETRO_CORE_UNLOADED) {
            coreUnloaded++;
        }
    }
    SDLTest_AssertCheck(gameUnloaded == 1 && coreUnloaded == 1,
        "Unloading pushes GAME_UNLOADED and CORE_UNLOADED once each, got %d/%d", gameUnloaded, coreUnloaded);
    SDL_Libretro_UnloadCore(lr);
    SDLTest_AssertCheck(test_DrainEvents(SDL_EVENT_LIBRETRO_CORE_UNLOADED, NULL) == 0,
        "Unloading without a core pushes nothing");
#endif

    SDL_Libretro_Destroy(lr);
    return TEST_COMPLETED;
}

#ifdef SDL_LIBRETRO_ENABLE_MENU
static void test_MenuCustomClicked(SDL_LibretroMenu* menu, void* userdata) {
    (void)menu;
    (*(int*)userdata)++;
}

/**
 * Applies the style and checks three probe colors in the resulting Nuklear
 * style: text, window background, and the toggle cursor accent.
 */
static bool test_MenuStyleHasColors(SDL_LibretroMenu* menu, SDL_LibretroMenuStyle style,
        struct nk_color text, struct nk_color window, struct nk_color toggleCursor) {
    if (!SDL_Libretro_SetMenuStyle(menu, style)) {
        return false;
    }
    return SDL_memcmp(&menu->ctx->style.text.color, &text, sizeof(text)) == 0 &&
        SDL_memcmp(&menu->ctx->style.window.background, &window, sizeof(window)) == 0 &&
        SDL_memcmp(&menu->ctx->style.checkbox.cursor_normal.data.color, &toggleCursor, sizeof(toggleCursor)) == 0;
}

/**
 * Checks a submenu page ends with a Back button that returns to the parent.
 * The page has no header widget; the window title shows its name.
 */
static bool test_MenuIsSubmenuPage(nk_console* page) {
    size_t count = cvector_size(page->children);
    if (count < 1) {
        return false;
    }
    nk_console* back = page->children[count - 1];
    if (back->type != NK_CONSOLE_BUTTON || SDL_strcmp(back->label, "Back") != 0) {
        return false;
    }
    for (size_t i = 0; i < count; i++) {
        if (page->children[i]->type == NK_CONSOLE_LABEL && SDL_strcmp(page->children[i]->label, page->label) == 0) {
            return false;
        }
    }
    nk_console* previous = nk_console_active_parent(page);
    nk_console_set_active_parent(page);
    nk_console_trigger_event(back, NK_CONSOLE_EVENT_CLICKED);
    bool backReturns = nk_console_active_parent(page) == page->parent;
    nk_console_set_active_parent(previous);
    return backReturns;
}

/**
 * Lays out a menu frame and reports whether the menu window, still named
 * SDL_LIBRETRO_MENU_WINDOW_TITLE, drew the given title text in its header.
 */
static bool test_MenuWindowTitleIs(SDL_LibretroMenu* menu, const char* title) {
    SDL_Libretro_UpdateMenu(menu);
    struct nk_window* window = nk_window_find(menu->ctx, SDL_LIBRETRO_MENU_WINDOW_TITLE);
    bool found = false;
    if (window != NULL && window->layout != NULL) {
        float headerBottom = window->layout->bounds.y;
        const struct nk_command* cmd;
        nk_foreach(cmd, menu->ctx) {
            if (cmd->type == NK_COMMAND_TEXT) {
                const struct nk_command_text* text = (const struct nk_command_text*)cmd;
                if ((float)text->y < headerBottom && (size_t)text->length == SDL_strlen(title) &&
                        SDL_strncmp(text->string, title, (size_t)text->length) == 0) {
                    found = true;
                }
            }
        }
    }
    SDL_Libretro_RenderMenu(menu);
    return found;
}

static int SDLCALL test_Menu(void *arg) {
    // NULL safety
    SDLTest_AssertCheck(SDL_Libretro_CreateMenu(NULL) == NULL, "CreateMenu(NULL) returns NULL");
    SDL_Libretro_DestroyMenu(NULL);
    SDL_Libretro_UpdateMenu(NULL);
    SDL_Libretro_RenderMenu(NULL);
    SDL_Libretro_ToggleMenu(NULL);
    SDL_Libretro_SetMenuOpen(NULL, true);
    SDLTest_AssertCheck(SDL_Libretro_IsMenuOpen(NULL) == false, "IsMenuOpen(NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(NULL, NULL) == false, "HandleMenuEvent(NULL, NULL) false");
    SDLTest_AssertCheck(SDL_Libretro_GetMenuLibretro(NULL) == NULL, "GetMenuLibretro(NULL) NULL");
    SDL_Libretro_SetMenuUserData(NULL, (void*)1);
    SDLTest_AssertCheck(SDL_Libretro_GetMenuUserData(NULL) == NULL, "GetMenuUserData(NULL) NULL");
    SDL_Libretro_MenuScreenshotClicked(NULL, NULL);

    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDLTest_AssertCheck(SDL_Libretro_CreateMenu(lr) == NULL, "CreateMenu without a renderer returns NULL");

    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);
    SDL_Libretro_SetRenderer(lr, renderer);

    SDL_LibretroMenu* menu = SDL_Libretro_CreateMenu(lr);
    SDLTest_AssertCheck(menu != NULL, "CreateMenu succeeds with a renderer");
    if (menu != NULL) {
        SDLTest_AssertCheck(SDL_Libretro_IsMenuOpen(menu) == false, "Menu starts closed");

        // Context getter and user data
        SDLTest_AssertCheck(SDL_Libretro_GetMenuLibretro(menu) == lr, "GetMenuLibretro returns the creating context");
        SDLTest_AssertCheck(SDL_Libretro_GetMenuUserData(menu) == NULL, "Menu user data starts NULL");
        int userValue = 42;
        SDL_Libretro_SetMenuUserData(menu, &userValue);
        SDLTest_AssertCheck(SDL_Libretro_GetMenuUserData(menu) == &userValue, "Menu user data round-trips");
        SDL_Libretro_SetMenuUserData(menu, NULL);
        SDLTest_AssertCheck(SDL_Libretro_GetMenuUserData(menu) == NULL, "Menu user data clears");

        // Styles
        SDLTest_AssertCheck(SDL_Libretro_GetMenuStyle(menu) == SDL_LIBRETRO_MENU_STYLE_CATPPUCCIN_MOCHA,
            "Menu starts with the default style");
        SDLTest_AssertCheck(menu->ctx->style.window.background.a == 235,
            "Menu starts translucent, after the Theme widget applies its style");
        SDLTest_AssertCheck(SDL_Libretro_SetMenuStyle(NULL, SDL_LIBRETRO_MENU_STYLE_DARK) == false,
            "SetMenuStyle(NULL) fails");
        SDLTest_AssertCheck(SDL_Libretro_SetMenuStyle(menu, SDL_LIBRETRO_MENU_STYLE_COUNT) == false,
            "SetMenuStyle rejects an out-of-range style");
        bool stylesApplied = true;
        for (int style = 0; style < (int)SDL_LIBRETRO_MENU_STYLE_COUNT; style++) {
            stylesApplied = stylesApplied &&
                SDL_Libretro_SetMenuStyle(menu, (SDL_LibretroMenuStyle)style) &&
                SDL_Libretro_GetMenuStyle(menu) == (SDL_LibretroMenuStyle)style;
        }
        SDLTest_AssertCheck(stylesApplied, "Every menu style applies and reads back");

        // Regression probes for the theme colors.
        SDLTest_AssertCheck(test_MenuStyleHasColors(menu, SDL_LIBRETRO_MENU_STYLE_CATPPUCCIN_MOCHA,
            nk_rgba(205, 214, 244, 255), nk_rgba(30, 30, 46, 235), nk_rgba(137, 180, 250, 255)),
            "Mocha colors match");
        // Latte's blue is too faint on its checkboxes, so the tick uses its mauve.
        SDLTest_AssertCheck(test_MenuStyleHasColors(menu, SDL_LIBRETRO_MENU_STYLE_CATPPUCCIN_LATTE,
            nk_rgba(76, 79, 105, 255), nk_rgba(239, 241, 245, 235), nk_rgba(136, 57, 239, 255)),
            "Latte colors match");
        SDLTest_AssertCheck(test_MenuStyleHasColors(menu, SDL_LIBRETRO_MENU_STYLE_CATPPUCCIN_FRAPPE,
            nk_rgba(198, 208, 245, 255), nk_rgba(48, 52, 70, 235), nk_rgba(140, 170, 238, 255)),
            "Frappe colors match");
        SDLTest_AssertCheck(test_MenuStyleHasColors(menu, SDL_LIBRETRO_MENU_STYLE_CATPPUCCIN_MACCHIATO,
            nk_rgba(202, 211, 245, 255), nk_rgba(36, 39, 58, 235), nk_rgba(138, 173, 244, 255)),
            "Macchiato colors match");
        SDLTest_AssertCheck(test_MenuStyleHasColors(menu, SDL_LIBRETRO_MENU_STYLE_DRACULA,
            nk_rgba(248, 248, 242, 255), nk_rgba(40, 42, 54, 235), nk_rgba(189, 147, 249, 255)),
            "Dracula colors match");

        // The Theme row is nuklear_console's theme widget, over the menu's styles.
        {
            nk_console* audioVideo = nk_console_find_by_path(menu->console, "Settings/Audio & Video");
            nk_console* theme = NULL;
            for (size_t i = 0; audioVideo != NULL && i < cvector_size(audioVideo->children); i++) {
                nk_console* child = audioVideo->children[i];
                if (child->type == NK_CONSOLE_COMBOBOX && SDL_strcmp(((nk_console_combobox_data*)child->data)->label, "Theme") == 0) {
                    theme = child;
                }
            }
            SDLTest_AssertCheck(theme != NULL, "Settings has a Theme widget");
            if (theme != NULL) {
                SDLTest_AssertCheck(cvector_size(theme->children) == 1 + SDL_LIBRETRO_MENU_STYLE_COUNT &&
                    SDL_strcmp(theme->children[1]->label, "Catppuccin Mocha") == 0 &&
                    SDL_strcmp(theme->children[SDL_LIBRETRO_MENU_STYLE_COUNT]->label, "Dark") == 0,
                    "Theme options are the styles' scheme names, then Dark");

                // Choosing Dracula applies it, keeps the menu translucent, and saves the choice.
                SDL_LibretroMenuStyle previous = SDL_Libretro_GetMenuStyle(menu);
                nk_console* active = nk_console_active_parent(theme);
                menu->settingsDirty = false;
                nk_console_set_active_parent(theme);
                nk_console_trigger_event(theme->children[1 + SDL_LIBRETRO_MENU_STYLE_DRACULA], NK_CONSOLE_EVENT_CLICKED);
                struct nk_color window = menu->ctx->style.window.background;
                SDLTest_AssertCheck(SDL_Libretro_GetMenuStyle(menu) == SDL_LIBRETRO_MENU_STYLE_DRACULA && menu->settingsDirty,
                    "Choosing a theme sets the menu style and saves it");
                SDLTest_AssertCheck(window.r == 40 && window.g == 42 && window.b == 54 && window.a == 235,
                    "The chosen theme applies, keeping the menu translucent");
                nk_console_set_active_parent(active);
                SDL_Libretro_SetMenuStyle(menu, previous);
            }
        }

        // UI scale: the resolution thresholds step the automatic scale.
        SDLTest_AssertCheck(SDL_Libretro_MenuAutoScale(1279) == 1.0f, "Auto scale 1x below 1280");
        SDLTest_AssertCheck(SDL_Libretro_MenuAutoScale(1280) == 2.0f, "Auto scale 2x at 1280");
        SDLTest_AssertCheck(SDL_Libretro_MenuAutoScale(2560) == 3.0f, "Auto scale 3x at 2560");
        SDLTest_AssertCheck(SDL_Libretro_MenuAutoScale(3840) == 4.0f, "Auto scale 4x at 3840");
        SDLTest_AssertCheck(menu->uiScaleIndex == 2, "UI scale defaults to 2x");
        SDLTest_AssertCheck(menu->renderScale > 0.0f, "Render scale is set at creation");

        // With nothing to run, the menu opens itself.
        SDL_Libretro_UpdateMenu(menu);
        SDL_Libretro_RenderMenu(menu);
        SDLTest_AssertCheck(SDL_Libretro_IsMenuOpen(menu) == true, "Menu auto-opens without a game");

        float defaultScale = menu->renderScale;
        menu->uiScaleIndex = 4;
        SDL_Libretro_UpdateMenu(menu);
        SDL_Libretro_RenderMenu(menu);
        SDLTest_AssertCheck(menu->renderScale == defaultScale * 2.0f, "UI scale 4x doubles the default 2x render scale");
        menu->uiScaleIndex = 2;
        SDL_Libretro_UpdateMenu(menu);
        SDL_Libretro_RenderMenu(menu);
        SDLTest_AssertCheck(menu->renderScale == defaultScale, "Returning to 2x restores the default render scale");

        // The top level overflows the window, so it scrolls, without leaving
        // room at the bottom for a horizontal scrollbar.
        SDL_Libretro_UpdateMenu(menu);
        struct nk_window* menuWindow = nk_window_find(menu->ctx, SDL_LIBRETRO_MENU_WINDOW_TITLE);
        SDLTest_AssertCheck(menuWindow != NULL && (menuWindow->layout->flags & NK_WINDOW_NO_SCROLLBAR) == 0,
            "The overflowing menu shows its scrollbar");
        SDLTest_AssertCheck(menuWindow != NULL && menuWindow->layout->footer_height == 0.0f,
            "The menu reserves no space for a horizontal scrollbar");
        SDL_Libretro_RenderMenu(menu);

        // The frame contract fails safe when the calls come out of order.
        SDLTest_AssertCheck(menu->inputActive == true, "Input collects after RenderMenu");
        SDL_Libretro_UpdateMenu(menu);
        SDLTest_AssertCheck(menu->inputActive == false && menu->uiBuilt == true, "UpdateMenu ends input and builds the layout");
        SDL_Libretro_UpdateMenu(menu);
        SDLTest_AssertCheck(menu->inputActive == false && menu->uiBuilt == true, "A second UpdateMenu is a no-op for input and layout");
        struct nk_vec2 mousePos = menu->ctx->input.mouse.pos;
        SDL_Event motion;
        SDL_zero(motion);
        motion.type = SDL_EVENT_MOUSE_MOTION;
        motion.motion.windowID = SDL_GetWindowID(lr->window);
        motion.motion.x = mousePos.x + 5.0f;
        motion.motion.y = mousePos.y + 5.0f;
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &motion) == true, "Input outside collection is still swallowed");
        SDLTest_AssertCheck(menu->ctx->input.mouse.pos.x == mousePos.x && menu->ctx->input.mouse.pos.y == mousePos.y,
            "Input outside collection isn't fed to Nuklear");
        SDL_Libretro_RenderMenu(menu);
        SDLTest_AssertCheck(menu->inputActive == true && menu->uiBuilt == false, "RenderMenu flushes and starts input");
        SDL_Libretro_RenderMenu(menu);
        SDLTest_AssertCheck(menu->inputActive == true, "RenderMenu without UpdateMenu keeps collecting");
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &motion) == true, "Input during collection is swallowed");
        SDLTest_AssertCheck(menu->ctx->input.mouse.pos.x != mousePos.x || menu->ctx->input.mouse.pos.y != mousePos.y,
            "Input during collection is fed to Nuklear");
        SDLTest_AssertCheck(test_MenuWindowTitleIs(menu, SDL_LIBRETRO_MENU_WINDOW_TITLE), "Menu still lays out after out-of-order calls");

        // Gameplay input is swallowed while the menu is open, but lifecycle
        // events always pass through.
        SDL_Event event;
        SDL_zero(event);
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.key = SDLK_A;
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &event) == true, "Open menu swallows gameplay input");

        // A key held since before the menu opened still releases to the
        // application, once; pressing it again in the menu makes it the menu's.
        menu->keysHeldAtOpen[SDL_SCANCODE_SPACE] = true;
        SDL_zero(event);
        event.type = SDL_EVENT_KEY_UP;
        event.key.scancode = SDL_SCANCODE_SPACE;
        event.key.key = SDLK_SPACE;
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &event) == false, "Releasing a key held at open passes through");
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &event) == true, "Later releases of it are the menu's");
        menu->keysHeldAtOpen[SDL_SCANCODE_SPACE] = true;
        event.type = SDL_EVENT_KEY_DOWN;
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &event) == true, "Pressing it again in the menu is swallowed");
        event.type = SDL_EVENT_KEY_UP;
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &event) == true, "Releasing a key pressed in the menu is swallowed");
        SDL_zero(event);
        event.type = SDL_EVENT_QUIT;
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &event) == false, "Quit passes through an open menu");

        // The toggle key closes it and both its edges are consumed; the
        // press alone doesn't toggle.
        SDL_zero(event);
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.key = SDLK_F1;
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &event) == true, "Toggle key press is consumed");
        SDLTest_AssertCheck(SDL_Libretro_IsMenuOpen(menu) == true, "Toggle key press doesn't toggle");
        SDL_zero(event);
        event.type = SDL_EVENT_KEY_UP;
        event.key.key = SDLK_F1;
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &event) == true, "Toggle key event is consumed");
        SDLTest_AssertCheck(SDL_Libretro_IsMenuOpen(menu) == false, "Toggle key closes the menu");
        SDL_zero(event);
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.key = SDLK_A;
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &event) == false, "Closed menu ignores gameplay input");

        // Menu notifications arrive through the SDL event queue.
        SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);
        SDL_Libretro_SetMenuOpen(menu, true);
        SDL_Libretro_SetMenuOpen(menu, true); // No change: no second event.
        SDL_Libretro_SetMenuOpen(menu, false);
        int menuOpened = 0, menuClosed = 0;
        SDL_Event menuEvent, lastOpened;
        SDL_zero(lastOpened);
        while (SDL_PollEvent(&menuEvent)) {
            if (menuEvent.type == SDL_EVENT_LIBRETRO_MENU_OPENED) {
                menuOpened++;
                lastOpened = menuEvent;
            } else if (menuEvent.type == SDL_EVENT_LIBRETRO_MENU_CLOSED) {
                menuClosed++;
            }
        }
        SDLTest_AssertCheck(menuOpened == 1 && menuClosed == 1,
            "Open/close each push one menu event, got %d/%d", menuOpened, menuClosed);
        SDLTest_AssertCheck(lastOpened.user.data1 == lr, "Menu events carry the context");
        SDLTest_AssertCheck(lastOpened.user.data2 == menu, "Menu events carry the menu in data2");

        // The menu passes SDL_libretro's own events through untouched.
        SDL_zero(event);
        event.type = SDL_EVENT_LIBRETRO_MENU_OPENED;
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &event) == false,
            "Libretro events pass through the menu");

        // An OPTIONS_CHANGED event from outside the menu marks the core
        // pages stale for the next rebuild, and is never swallowed.
        SDL_Libretro_ResetAllOptions(lr);
        menu->optionsStale = false;
        SDL_zero(event);
        event.type = SDL_EVENT_LIBRETRO_OPTIONS_CHANGED;
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &event) == false,
            "OPTIONS_CHANGED passes through the menu");
        SDLTest_AssertCheck(menu->optionsStale == true, "An outside option change marks the core pages stale");

        // The menu's own writes consume the dirty flag as they happen, so
        // the event they queue doesn't churn the pages under the cursor.
        SDL_Libretro_ResetAllOptions(lr);
        SDL_Libretro_AreOptionsDirty(lr); // consumed, as SDL_Libretro_MenuOptionWritten() does
        menu->optionsStale = false;
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &event) == false,
            "OPTIONS_CHANGED still passes through after a menu write");
        SDLTest_AssertCheck(menu->optionsStale == false, "The menu's own writes don't re-stale the pages");
        SDL_FlushEvent(SDL_EVENT_LIBRETRO_OPTIONS_CHANGED);

        // Application-added entries fire their callbacks and keep Quit last.
        int customClicks = 0;
        bool checkValue = true;
        SDLTest_AssertCheck(SDL_Libretro_AddMenuButton(NULL, "x", NULL, NULL) == false, "AddMenuButton(NULL) fails");
        SDLTest_AssertCheck(SDL_Libretro_AddMenuButton(menu, NULL, NULL, NULL) == false, "AddMenuButton without a label fails");
        SDLTest_AssertCheck(SDL_Libretro_AddMenuButton(menu, "Custom", &test_MenuCustomClicked, &customClicks) == true,
            "AddMenuButton succeeds");
        SDLTest_AssertCheck(SDL_Libretro_AddMenuCheckbox(menu, "Custom Check", &checkValue, &test_MenuCustomClicked, &customClicks) == true,
            "AddMenuCheckbox succeeds");
        size_t childCount = cvector_size(menu->console->children);
        SDLTest_AssertCheck(menu->console->children[childCount - 1] == menu->quitButton, "Quit stays the last entry");
        nk_console_trigger_event(menu->console->children[childCount - 3], NK_CONSOLE_EVENT_CLICKED);
        nk_console_trigger_event(menu->console->children[childCount - 2], NK_CONSOLE_EVENT_CHANGED);
        SDLTest_AssertCheck(customClicks == 2, "Custom entry callbacks fired, got %d", customClicks);
        SDLTest_AssertCheck(checkValue == true, "Checkbox value mirrors the widget state");

#ifndef __EMSCRIPTEN__
        // Load Game opens the OS file dialog, falling back to the menu's own
        // file browser when the dialog can't open. No dialog driver means no
        // dialog pops up while testing.
        SDL_Libretro_SetMenuOpen(menu, true);
#ifdef SDL_PLATFORM_LINUX
        SDL_SetHint(SDL_HINT_FILE_DIALOG_DRIVER, "none");
        nk_console_trigger_event(menu->loadGameButton, NK_CONSOLE_EVENT_CLICKED);
        SDLTest_AssertCheck(nk_console_active_parent(menu->console) == menu->loadGameButton, "Load Game falls back to the file browser without a dialog");
        SDL_Libretro_UpdateMenu(menu);
        SDL_Libretro_RenderMenu(menu);
        SDLTest_AssertCheck(cvector_size(menu->loadGameButton->children) > 0, "The file browser lists the directory");
        nk_console_set_active_parent(menu->console);
        SDL_ResetHint(SDL_HINT_FILE_DIALOG_DRIVER);
#endif

        // A gamepad can't drive the OS dialog, so it goes straight to the file browser.
        struct nk_gamepad* pad = &menu->gamepads.gamepads[0];
        struct nk_gamepad savedPad = *pad;
        pad->available = nk_true;
        pad->buttons_prev = NK_GAMEPAD_BUTTON_FLAG(NK_GAMEPAD_BUTTON_A);
        pad->buttons = 0;
        nk_console_trigger_event(menu->loadGameButton, NK_CONSOLE_EVENT_CLICKED);
        *pad = savedPad;
        SDLTest_AssertCheck(nk_console_active_parent(menu->console) == menu->loadGameButton, "Load Game from a gamepad opens the file browser");
        nk_console_set_active_parent(menu->console);
        SDL_Libretro_SetMenuOpen(menu, false);
#endif

        // Deep links open the menu and navigate by label path.
        SDLTest_AssertCheck(SDL_Libretro_OpenMenuPath(NULL, "Settings") == false, "OpenMenuPath(NULL) fails");
        SDLTest_AssertCheck(SDL_Libretro_OpenMenuPath(menu, NULL) == false, "OpenMenuPath without a path fails");
        SDL_Libretro_SetMenuOpen(menu, false);
        SDLTest_AssertCheck(SDL_Libretro_OpenMenuPath(menu, "Settings/Audio & Video") == true,
            "OpenMenuPath resolves Settings/Audio & Video");
        SDLTest_AssertCheck(SDL_Libretro_IsMenuOpen(menu) == true, "OpenMenuPath opens the menu");
        SDLTest_AssertCheck(SDL_Libretro_OpenMenuPath(menu, "No Such Page") == false,
            "OpenMenuPath rejects unknown paths");
        SDLTest_AssertCheck(SDL_Libretro_OpenMenuPath(menu, "Settings") == true, "OpenMenuPath resolves Settings");
        SDL_Libretro_SetMenuOpen(menu, false);

        // Keyboard binding runes round-trip through SDL scancodes.
        SDLTest_AssertCheck(SDL_Libretro_MenuRuneFromScancode(SDL_SCANCODE_Z) == (nk_rune)'z', "Scancode Z maps to rune 'z'");
        SDLTest_AssertCheck(SDL_Libretro_MenuScancodeFromRune((nk_rune)'z') == SDL_SCANCODE_Z, "Rune 'z' maps back to scancode Z");
        SDLTest_AssertCheck(SDL_Libretro_MenuScancodeFromRune(SDL_Libretro_MenuRuneFromScancode(SDL_SCANCODE_RETURN)) == SDL_SCANCODE_RETURN,
            "Return round-trips through its rune");
        SDLTest_AssertCheck(SDL_Libretro_MenuScancodeFromRune(SDL_Libretro_MenuRuneFromScancode(SDL_SCANCODE_UP)) == SDL_SCANCODE_UP,
            "Up round-trips through its rune");
        SDLTest_AssertCheck(SDL_Libretro_MenuScancodeFromRune(SDL_Libretro_MenuRuneFromScancode(SDL_SCANCODE_F5)) == SDL_SCANCODE_F5,
            "F5 round-trips through its rune");
        SDLTest_AssertCheck(SDL_Libretro_MenuScancodeFromRune(NK_CONSOLE_KEY_NONE) == SDL_SCANCODE_UNKNOWN,
            "An empty capture maps to no scancode");

        // The capture handler applies keys to the live mapping, and captures
        // without an SDL equivalent revert to the current binding.
        menu->keyBinds[RETRO_DEVICE_ID_JOYPAD_B].rune = (nk_rune)'k';
        SDL_Libretro_MenuKeyBindChanged(NULL, &menu->keyBinds[RETRO_DEVICE_ID_JOYPAD_B]);
        SDLTest_AssertCheck(lr->keyboardPlayer1[RETRO_DEVICE_ID_JOYPAD_B] == SDL_SCANCODE_K,
            "A captured key applies to the mapping");
        menu->keyBinds[RETRO_DEVICE_ID_JOYPAD_B].rune = NK_CONSOLE_KEY_NONE;
        SDL_Libretro_MenuKeyBindChanged(NULL, &menu->keyBinds[RETRO_DEVICE_ID_JOYPAD_B]);
        SDLTest_AssertCheck(lr->keyboardPlayer1[RETRO_DEVICE_ID_JOYPAD_B] == SDL_SCANCODE_K,
            "An empty capture keeps the mapping");
        SDLTest_AssertCheck(menu->keyBinds[RETRO_DEVICE_ID_JOYPAD_B].rune == (nk_rune)'k',
            "An empty capture reverts to the current binding");
        SDL_Libretro_SetKeyboardMapping(lr, RETRO_DEVICE_ID_JOYPAD_B, SDL_SCANCODE_Z);

        // Gamepad captures translate through nk_gamepad, apply to their own
        // port, and revert when there's no SDL equivalent.
        SDLTest_AssertCheck(SDL_Libretro_MenuNkButtonFromSDL(SDL_GAMEPAD_BUTTON_SOUTH) == NK_GAMEPAD_BUTTON_A,
            "South maps to nk_gamepad A");
        SDLTest_AssertCheck(nk_gamepad_sdl3_map_button(NK_GAMEPAD_BUTTON_A) == SDL_GAMEPAD_BUTTON_SOUTH,
            "nk_gamepad A maps back to South");
        menu->padPorts[0].binds[RETRO_DEVICE_ID_JOYPAD_B].captured = NK_GAMEPAD_BUTTON_Y;
        SDL_Libretro_MenuPadBindChanged(NULL, &menu->padPorts[0].binds[RETRO_DEVICE_ID_JOYPAD_B]);
        SDLTest_AssertCheck(lr->gamepadButtons[0][RETRO_DEVICE_ID_JOYPAD_B] == SDL_GAMEPAD_BUTTON_NORTH,
            "A captured pad button applies to the mapping");
        SDLTest_AssertCheck(lr->gamepadButtons[1][RETRO_DEVICE_ID_JOYPAD_B] == SDL_GAMEPAD_BUTTON_SOUTH,
            "A captured pad button leaves other ports alone");
        menu->padPorts[0].binds[RETRO_DEVICE_ID_JOYPAD_B].captured = NK_GAMEPAD_BUTTON_INVALID;
        SDL_Libretro_MenuPadBindChanged(NULL, &menu->padPorts[0].binds[RETRO_DEVICE_ID_JOYPAD_B]);
        SDLTest_AssertCheck(lr->gamepadButtons[0][RETRO_DEVICE_ID_JOYPAD_B] == SDL_GAMEPAD_BUTTON_NORTH,
            "An empty pad capture keeps the mapping");
        SDLTest_AssertCheck(menu->padPorts[0].binds[RETRO_DEVICE_ID_JOYPAD_B].captured == NK_GAMEPAD_BUTTON_Y,
            "An empty pad capture reverts to the current binding");
        SDL_Libretro_SetGamepadMapping(lr, 0, RETRO_DEVICE_ID_JOYPAD_B, SDL_GAMEPAD_BUTTON_SOUTH);

        // The Analog to Digital combobox applies to its own port.
        SDLTest_AssertCheck(menu->padPorts[1].analogIndex == (int)SDL_LIBRETRO_ANALOG_TO_DIGITAL_NONE,
            "Analog to Digital starts on None");
        menu->padPorts[1].analogIndex = (int)SDL_LIBRETRO_ANALOG_TO_DIGITAL_RIGHT;
        SDL_Libretro_MenuAnalogToDigitalChanged(NULL, &menu->padPorts[1]);
        SDLTest_AssertCheck(SDL_Libretro_GetAnalogToDigital(lr, 1) == SDL_LIBRETRO_ANALOG_TO_DIGITAL_RIGHT,
            "The Analog to Digital choice applies to its port");
        SDLTest_AssertCheck(SDL_Libretro_GetAnalogToDigital(lr, 0) == SDL_LIBRETRO_ANALOG_TO_DIGITAL_NONE,
            "The Analog to Digital choice leaves other ports alone");
        SDL_Libretro_SetAnalogToDigital(lr, 1, SDL_LIBRETRO_ANALOG_TO_DIGITAL_NONE);
        SDL_Libretro_MenuSyncPadBinds(menu);
        SDLTest_AssertCheck(menu->padPorts[1].analogIndex == (int)SDL_LIBRETRO_ANALOG_TO_DIGITAL_NONE,
            "SyncPadBinds refreshes the Analog to Digital choice");

        // The Mouse Port combobox lists every port and writes back through the setter.
        SDLTest_AssertCheck(menu->mousePortIndex == 0, "Mouse Port starts on Port 1");
        int mousePortEntries = 1;
        for (const char* c = menu->mousePortList; *c != '\0'; c++) {
            mousePortEntries += *c == '|';
        }
        SDLTest_AssertCheck(SDL_strncmp(menu->mousePortList, "Port 1", 6) == 0 && mousePortEntries == SDL_LIBRETRO_MAX_USERS,
            "Mouse Port lists one entry per port");
        menu->mousePortIndex = 2;
        SDL_Libretro_MenuMousePortChanged(NULL, menu);
        SDLTest_AssertCheck(SDL_Libretro_GetMousePort(lr) == 2, "The Mouse Port choice applies");
        SDL_Libretro_SetMousePort(lr, 1);
        SDL_Libretro_MenuSyncSettings(menu);
        SDLTest_AssertCheck(menu->mousePortIndex == 1, "SyncSettings refreshes the Mouse Port choice");
        SDL_Libretro_SetMousePort(lr, 0);

        // The Language combobox is Auto, then every RETRO_LANGUAGE_* in order.
        int languageEntries = 1;
        for (const char* c = SDL_LIBRETRO_MENU_LANGUAGE_NAMES; *c != '\0'; c++) {
            languageEntries += *c == '|';
        }
        SDLTest_AssertCheck(languageEntries == RETRO_LANGUAGE_LAST + 1, "Language lists Auto and every RETRO_LANGUAGE_*");
        SDLTest_AssertCheck(menu->languageIndex == 0, "Language starts on Auto");
        menu->languageIndex = RETRO_LANGUAGE_FRENCH + 1;
        SDL_Libretro_MenuLanguageChanged(NULL, menu);
        SDLTest_AssertCheck(SDL_Libretro_GetLanguage(lr) == RETRO_LANGUAGE_FRENCH, "The Language choice applies");
        menu->languageIndex = 0;
        SDL_Libretro_MenuLanguageChanged(NULL, menu);
        SDLTest_AssertCheck(lr->language == -1, "Auto drops the language override");
        SDL_Libretro_SetLanguage(lr, RETRO_LANGUAGE_JAPANESE);
        SDL_Libretro_MenuSyncSettings(menu);
        SDLTest_AssertCheck(menu->languageIndex == RETRO_LANGUAGE_JAPANESE + 1, "SyncSettings refreshes the Language choice");
        SDL_Libretro_SetLanguage(lr, -1);

        // Hotkeys default to the keys the app used before they were rebindable.
        SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_MENU) == SDL_LIBRETRO_MENU_TOGGLE_KEY,
            "The Menu hotkey defaults to SDL_LIBRETRO_MENU_TOGGLE_KEY");
        SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkeyButton(menu, SDL_LIBRETRO_MENU_HOTKEY_MENU) == SDL_GAMEPAD_BUTTON_GUIDE,
            "The Menu hotkey defaults to the Guide button");
        SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_FAST_FORWARD) == SDLK_SPACE &&
            SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_SLOW_MOTION) == SDLK_TAB &&
            SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_REWIND) == SDLK_BACKSPACE,
            "Fast Forward, Slow Motion and Rewind default to Space, Tab and Backspace");
        SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_SAVE_STATE) == SDLK_F2 &&
            SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_LOAD_STATE) == SDLK_F4 &&
            SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_SCREENSHOT) == SDLK_F12 &&
            SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_FULLSCREEN) == SDLK_F11,
            "Save State, Load State, Screenshot and Fullscreen default to F2, F4, F12 and F11");
        SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_VOLUME_UP) == SDLK_EQUALS &&
            SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_VOLUME_DOWN) == SDLK_MINUS,
            "Volume Up and Down default to = and -");
        SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_MUTE) == SDLK_UNKNOWN &&
            SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_RESET) == SDLK_UNKNOWN &&
            SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_QUIT) == SDLK_UNKNOWN,
            "Mute, Reset and Quit start unbound");
        SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkeyButton(menu, SDL_LIBRETRO_MENU_HOTKEY_FAST_FORWARD) == SDL_GAMEPAD_BUTTON_INVALID,
            "Only the Menu hotkey has a default gamepad button");
        SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkeysEnabled(menu) == true, "Hotkeys start enabled");
        SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkey(NULL, SDL_LIBRETRO_MENU_HOTKEY_MENU) == SDLK_UNKNOWN &&
            SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_COUNT) == SDLK_UNKNOWN,
            "GetMenuHotkey rejects a NULL menu and an out-of-range hotkey");
        SDLTest_AssertCheck(SDL_Libretro_SetMenuHotkey(NULL, SDL_LIBRETRO_MENU_HOTKEY_MUTE, SDLK_M) == false &&
            SDL_Libretro_SetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_COUNT, SDLK_M) == false &&
            SDL_Libretro_SetMenuHotkeyButton(NULL, SDL_LIBRETRO_MENU_HOTKEY_MUTE, SDL_GAMEPAD_BUTTON_BACK) == false,
            "SetMenuHotkey rejects a NULL menu and an out-of-range hotkey");
        SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkeysEnabled(NULL) == false, "GetMenuHotkeysEnabled(NULL) false");

        // The capture widgets show and read keys as NK_CONSOLE_KEY_* runes.
        SDLTest_AssertCheck(menu->hotkeys[SDL_LIBRETRO_MENU_HOTKEY_SAVE_STATE].rune == NK_CONSOLE_KEY_F2 &&
            menu->hotkeys[SDL_LIBRETRO_MENU_HOTKEY_VOLUME_UP].rune == (nk_rune)'=' &&
            menu->hotkeys[SDL_LIBRETRO_MENU_HOTKEY_FAST_FORWARD].rune == NK_CONSOLE_KEY_SPACE &&
            menu->hotkeys[SDL_LIBRETRO_MENU_HOTKEY_REWIND].rune == NK_CONSOLE_KEY_BACKSPACE,
            "Hotkey capture widgets show the bound keys");
        SDLTest_AssertCheck(SDL_Libretro_MenuKeycodeFromRune(NK_CONSOLE_KEY_F11) == SDLK_F11 &&
            SDL_Libretro_MenuKeycodeFromRune((nk_rune)'M') == SDLK_M &&
            SDL_Libretro_MenuKeycodeFromRune(NK_CONSOLE_KEY_UP) == SDLK_UP &&
            SDL_Libretro_MenuKeycodeFromRune(NK_CONSOLE_KEY_ENTER) == SDLK_RETURN &&
            SDL_Libretro_MenuKeycodeFromRune(NK_CONSOLE_KEY_NONE) == SDLK_UNKNOWN,
            "Captured runes map to SDL keycodes");

        // While the menu is closed, hotkeys run their action and are consumed.
        SDL_Libretro_SetMenuOpen(menu, false);
        SDL_zero(event);
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.key = SDLK_SPACE;
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &event) == true, "A hotkey press is consumed");
        SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 2.0f, "Holding Fast Forward doubles the speed");
        event.type = SDL_EVENT_KEY_UP;
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &event) == true, "A hotkey release is consumed");
        SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 1.0f, "Letting go of Fast Forward restores the speed");
        SDL_Libretro_SetVolume(lr, 0.5f);
        event.key.key = SDLK_EQUALS;
        SDL_Libretro_HandleMenuEvent(menu, &event);
        SDLTest_AssertCheck(SDL_fabsf(SDL_Libretro_GetVolume(lr) - 0.6f) < 0.001f, "Volume Up raises the volume on release");
        SDLTest_AssertCheck(menu->volumePercent == 60, "Volume Up keeps the slider in sync, got %d", menu->volumePercent);

        // Volume Up while muted unmutes and steps from the restored volume.
        menu->muteChecked = nk_true;
        SDL_Libretro_MenuMuteChanged(menu, NULL);
        SDL_Libretro_HandleMenuEvent(menu, &event);
        SDLTest_AssertCheck(menu->muteChecked == nk_false && SDL_fabsf(SDL_Libretro_GetVolume(lr) - 0.7f) < 0.001f,
            "Volume Up while muted unmutes, got %f", SDL_Libretro_GetVolume(lr));
        SDLTest_AssertCheck(menu->volumePercent == (int)(SDL_Libretro_GetVolume(lr) * 100.0f + 0.5f),
            "Volume Up while muted keeps the slider in sync, got %d", menu->volumePercent);
        SDL_Libretro_SetVolume(lr, 1.0f);

        // Letting go of Fast Forward restores the app's own speed.
        SDL_Libretro_SetSpeed(lr, 1.5f);
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.key = SDLK_SPACE;
        SDL_Libretro_HandleMenuEvent(menu, &event);
        event.type = SDL_EVENT_KEY_UP;
        SDL_Libretro_HandleMenuEvent(menu, &event);
        SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 1.5f, "Letting go of Fast Forward restores a custom speed");
        SDL_Libretro_SetSpeed(lr, 1.0f);

        // Without rewind enabled, holding Rewind doesn't pause the game.
        SDL_Libretro_SetRewindEnabled(lr, false, 0, 0);
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.key = SDLK_BACKSPACE;
        SDL_Libretro_HandleMenuEvent(menu, &event);
        SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 1.0f, "Holding Rewind without rewind enabled keeps the speed");
        event.type = SDL_EVENT_KEY_UP;
        SDL_Libretro_HandleMenuEvent(menu, &event);

        // A held Fast Forward still ends when it's let go in the menu.
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.key = SDLK_SPACE;
        SDL_Libretro_HandleMenuEvent(menu, &event);
        SDL_Libretro_SetMenuOpen(menu, true);
        event.type = SDL_EVENT_KEY_UP;
        SDL_Libretro_HandleMenuEvent(menu, &event);
        SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 1.0f, "Releasing Fast Forward in the menu restores the speed");
        SDL_Libretro_SetMenuOpen(menu, false);

        // Disable Hotkeys passes every key through but the Menu hotkey.
        SDL_Libretro_SetMenuHotkeysEnabled(menu, false);
        SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkeysEnabled(menu) == false, "Hotkeys can be disabled");
        SDLTest_AssertCheck(nk_console_is_disabled(menu->hotkeysKeyboardButton) && nk_console_is_disabled(menu->hotkeysGamepadButton),
            "Disabling hotkeys disables the Keyboard and Gamepad pages");
        event.type = SDL_EVENT_KEY_DOWN;
        event.key.key = SDLK_SPACE;
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &event) == false, "Disabled hotkeys pass through");
        SDLTest_AssertCheck(SDL_Libretro_GetSpeed(lr) == 1.0f, "Disabled hotkeys don't run");
        event.type = SDL_EVENT_KEY_UP;
        SDL_Libretro_HandleMenuEvent(menu, &event);
        event.key.key = SDLK_F1;
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &event) == true && SDL_Libretro_IsMenuOpen(menu) == true,
            "The Menu hotkey stays live with hotkeys disabled");
        SDL_Libretro_SetMenuHotkeysEnabled(menu, true);
        SDLTest_AssertCheck(!nk_console_is_disabled(menu->hotkeysKeyboardButton) && !nk_console_is_disabled(menu->hotkeysGamepadButton),
            "Enabling hotkeys enables the Keyboard and Gamepad pages");

        // Rebinding a key unbinds any other hotkey on it, with a message.
        SDLTest_AssertCheck(SDL_Libretro_SetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_SCREENSHOT, SDLK_F2) == true,
            "SetMenuHotkey rebinds a hotkey");
        SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_SCREENSHOT) == SDLK_F2 &&
            SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_SAVE_STATE) == SDLK_UNKNOWN,
            "Rebinding a hotkey's key unbinds the hotkey that had it");
        SDLTest_AssertCheck(menu->hotkeys[SDL_LIBRETRO_MENU_HOTKEY_SAVE_STATE].rune == NK_CONSOLE_KEY_NONE,
            "The unbound hotkey's capture widget clears");
        menu->hotkeys[SDL_LIBRETRO_MENU_HOTKEY_MUTE].rune = (nk_rune)'M';
        SDL_Libretro_MenuHotkeyKeyChanged(NULL, &menu->hotkeys[SDL_LIBRETRO_MENU_HOTKEY_MUTE]);
        SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_MUTE) == SDLK_M, "A captured key binds the hotkey");
        menu->hotkeys[SDL_LIBRETRO_MENU_HOTKEY_RESET].rune = (nk_rune)'m';
        SDL_Libretro_MenuHotkeyKeyChanged(NULL, &menu->hotkeys[SDL_LIBRETRO_MENU_HOTKEY_RESET]);
        SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_RESET) == SDLK_M &&
            SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_MUTE) == SDLK_UNKNOWN,
            "A captured key unbinds the hotkey that had it");
        bool unboundShown = false;
        nk_console_top_data* topData = (nk_console_top_data*)menu->console->data;
        for (size_t i = 0; i < cvector_size(topData->messages); i++) {
            unboundShown |= SDL_strcmp(topData->messages[i].text, "Mute has been unbound") == 0;
        }
        SDLTest_AssertCheck(unboundShown, "The menu says which hotkey was unbound");

        // A capture prompt that times out unbinds the hotkey.
        menu->hotkeys[SDL_LIBRETRO_MENU_HOTKEY_RESET].rune = NK_CONSOLE_KEY_NONE;
        SDL_Libretro_MenuApplyHotkeyTimeouts(menu);
        SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_RESET) == SDLK_UNKNOWN,
            "A timed-out capture unbinds the hotkey");

        // Gamepad buttons deconflict the same way, and run hotkeys too.
        SDLTest_AssertCheck(SDL_Libretro_SetMenuHotkeyButton(menu, SDL_LIBRETRO_MENU_HOTKEY_FAST_FORWARD, SDL_GAMEPAD_BUTTON_GUIDE) == true,
            "SetMenuHotkeyButton rebinds a hotkey");
        SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkeyButton(menu, SDL_LIBRETRO_MENU_HOTKEY_MENU) == SDL_GAMEPAD_BUTTON_INVALID,
            "Rebinding a hotkey's button unbinds the hotkey that had it");
        SDL_zero(event);
        event.type = SDL_EVENT_GAMEPAD_BUTTON_DOWN;
        event.gbutton.button = SDL_GAMEPAD_BUTTON_GUIDE;
        SDL_Libretro_SetMenuOpen(menu, false);
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &event) == true && SDL_Libretro_GetSpeed(lr) == 2.0f,
            "A gamepad hotkey runs while held");
        event.type = SDL_EVENT_GAMEPAD_BUTTON_UP;
        SDLTest_AssertCheck(SDL_Libretro_HandleMenuEvent(menu, &event) == true && SDL_Libretro_GetSpeed(lr) == 1.0f,
            "Letting go of a gamepad hotkey ends it");
        SDLTest_AssertCheck(SDL_Libretro_IsMenuOpen(menu) == false, "The rebound Guide button no longer toggles the menu");
        menu->hotkeys[SDL_LIBRETRO_MENU_HOTKEY_MENU].captured = NK_GAMEPAD_BUTTON_GUIDE;
        SDL_Libretro_MenuHotkeyButtonChanged(NULL, &menu->hotkeys[SDL_LIBRETRO_MENU_HOTKEY_MENU]);
        SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkeyButton(menu, SDL_LIBRETRO_MENU_HOTKEY_MENU) == SDL_GAMEPAD_BUTTON_GUIDE &&
            SDL_Libretro_GetMenuHotkeyButton(menu, SDL_LIBRETRO_MENU_HOTKEY_FAST_FORWARD) == SDL_GAMEPAD_BUTTON_INVALID,
            "A captured button binds the hotkey, unbinding the one that had it");

        // The Menu hotkey always keeps a key or a button.
        SDLTest_AssertCheck(SDL_Libretro_SetMenuHotkeyButton(menu, SDL_LIBRETRO_MENU_HOTKEY_MENU, SDL_GAMEPAD_BUTTON_INVALID) == true,
            "The Menu hotkey can drop its button while it has a key");
        SDLTest_AssertCheck(SDL_Libretro_SetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_MENU, SDLK_UNKNOWN) == false &&
            SDL_Libretro_SetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_QUIT, SDL_LIBRETRO_MENU_TOGGLE_KEY) == false,
            "The Menu hotkey can't lose its last binding");
        SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_MENU) == SDL_LIBRETRO_MENU_TOGGLE_KEY &&
            SDL_Libretro_GetMenuHotkey(menu, SDL_LIBRETRO_MENU_HOTKEY_QUIT) == SDLK_UNKNOWN,
            "A refused rebind leaves the bindings alone");

        // While a Hot Keys prompt captures, the Menu hotkey is the prompt's.
        SDLTest_AssertCheck(SDL_Libretro_OpenMenuPath(menu, "Settings/Hot Keys") == true, "OpenMenuPath resolves Settings/Hot Keys");
        nk_console* hotkeysPage = nk_console_active_parent(menu->console);
        SDLTest_AssertCheck(test_MenuIsSubmenuPage(hotkeysPage), "The Hot Keys page ends with a Back button");
        SDLTest_AssertCheck(cvector_size(hotkeysPage->children) == 4 &&
            hotkeysPage->children[1] == menu->hotkeysKeyboardButton && hotkeysPage->children[2] == menu->hotkeysGamepadButton,
            "The Hot Keys page lists Disable Hotkeys, Keyboard, Gamepad and Back");
        SDLTest_AssertCheck(test_MenuIsSubmenuPage(menu->hotkeysKeyboardButton) &&
            cvector_size(menu->hotkeysKeyboardButton->children) == (size_t)SDL_LIBRETRO_MENU_HOTKEY_COUNT + 1,
            "The Hot Keys Keyboard page lists a capture per hotkey before Back");
        nk_console_set_active_parent(menu->hotkeysKeyboardButton->children[0]);
        SDL_zero(event);
        event.type = SDL_EVENT_KEY_UP;
        event.key.key = SDLK_F1;
        SDL_Libretro_HandleMenuEvent(menu, &event);
        SDLTest_AssertCheck(SDL_Libretro_IsMenuOpen(menu) == true, "The Menu hotkey doesn't close the menu while capturing");
        nk_console_set_active_parent(menu->console);
        SDL_Libretro_SetMenuOpen(menu, false);
        SDL_Libretro_MenuResetHotkeys(menu);
        SDL_Libretro_MenuSyncHotkeyBinds(menu);

        // The Gamepad page holds one sub-page per player.
        SDLTest_AssertCheck(cvector_size(menu->gamepadButton->children) == (size_t)(SDL_LIBRETRO_MAX_USERS + 1),
            "The Gamepad page lists a sub-page per player before Back");
        SDLTest_AssertCheck(test_MenuIsSubmenuPage(menu->gamepadButton), "The Gamepad page ends with a Back button");
        SDLTest_AssertCheck(test_MenuIsSubmenuPage(menu->gamepadButton->children[0]), "A player page ends with a Back button");
        SDLTest_AssertCheck(test_MenuIsSubmenuPage(menu->gamepadButton->parent), "The Settings page ends with a Back button");
        SDL_Libretro_MenuBuildGamepads(menu);
        SDLTest_AssertCheck(test_MenuIsSubmenuPage(menu->gamepadButton), "Rebuilding the Gamepad page keeps Back last");
        SDLTest_AssertCheck(SDL_strncmp(menu->padPorts[0].label, "1. ", 3) == 0,
            "Player pages are numbered by port");

        // Without disk control the Disks page stays hidden.
        SDLTest_AssertCheck(menu->disksButton->visible == nk_false, "Disks page hidden without disk control");

        // The Rewind toggle mirrors the live rewind state when settings sync.
        SDL_Libretro_SetRewindEnabled(lr, true, 8, 1);
        SDL_Libretro_MenuSyncSettings(menu);
        SDLTest_AssertCheck(menu->rewindChecked == nk_true, "Rewind toggle syncs from the context");
        menu->rewindChecked = nk_false;
        SDL_Libretro_MenuRewindChanged(menu, NULL);
        SDLTest_AssertCheck(SDL_Libretro_GetRewindEnabled(lr) == false, "Rewind toggle disables rewind");

        // The rewind buffer setting drives the memory limit, in MB.
        menu->rewindBufferMB = 16;
        SDL_Libretro_MenuRewindBufferChanged(NULL, menu);
        SDLTest_AssertCheck(SDL_Libretro_GetRewindMemoryLimit(lr) == (size_t)16 << 20,
            "Rewind buffer setting applies the memory limit");
        SDL_Libretro_SetRewindMemoryLimit(lr, 32 << 20);
        SDL_Libretro_MenuSyncSettings(menu);
        SDLTest_AssertCheck(menu->rewindBufferMB == 32, "Rewind buffer setting syncs from the context");
        SDL_Libretro_SetRewindMemoryLimit(lr, 0);

        // The SRAM Auto-Save choice sets the interval, and syncs back from it.
        menu->sramAutoSaveIndex = 3;
        SDL_Libretro_MenuSRAMAutoSaveChanged(NULL, menu);
        SDLTest_AssertCheck(SDL_Libretro_GetSRAMAutoSaveInterval(lr) == 60, "The SRAM Auto-Save choice sets the interval");
        SDL_Libretro_SetSRAMAutoSaveInterval(lr, 45);
        SDL_Libretro_MenuSyncSettings(menu);
        SDLTest_AssertCheck(menu->sramAutoSaveIndex == 2, "An off-list interval shows the closest choice below it");
        SDL_Libretro_SetSRAMAutoSaveInterval(lr, 0);

        // A progress-type OSD message surfaces as the top progress bar.
        SDL_Libretro_OsdPush(lr, "Working", 60.0, 0, RETRO_MESSAGE_TYPE_PROGRESS, 50);
        SDL_Libretro_SetMenuOpen(menu, true);
        SDL_Libretro_UpdateMenu(menu);
        SDL_Libretro_RenderMenu(menu);
        SDLTest_AssertCheck(menu->osdProgressWidget->visible == nk_true, "A progress OSD message shows the bar");
        SDLTest_AssertCheck(menu->osdProgressValue == 50, "The bar tracks the message progress, got %d", (int)menu->osdProgressValue);
        SDL_Libretro_SetMessage(lr, "", 0.0);
        SDL_Libretro_UpdateMenu(menu);
        SDL_Libretro_RenderMenu(menu);
        SDLTest_AssertCheck(menu->osdProgressWidget->visible == nk_false, "The bar hides when the message clears");
        SDL_Libretro_SetMenuOpen(menu, false);

#if defined(TEST_CORE_PATH) && defined(TEST_CONTENT_PATH)
        // With a game running the menu stays closed; opening it builds the
        // Core Options submenu from the test core's options.
        SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
        SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH);
        SDL_Libretro_Update(lr);
        SDL_Libretro_UpdateMenu(menu);
        SDL_Libretro_RenderMenu(menu);
        SDLTest_AssertCheck(SDL_Libretro_IsMenuOpen(menu) == false, "Menu stays closed while a game runs");

        SDL_Libretro_SetMenuOpen(menu, true);
        for (int i = 0; i < 3; i++) {
            SDL_Libretro_UpdateMenu(menu);
            SDL_Libretro_RenderMenu(menu);
        }
        SDLTest_AssertCheck(SDL_Libretro_IsMenuOpen(menu) == true, "Menu stays open across frames");

        // Adding a second disk brings up the Disks page on the next open, and
        // picking a radio runs the eject/set/insert swap.
        SDLTest_AssertCheck(SDL_Libretro_EjectDisk(lr) == true, "EjectDisk before adding a disk");
        SDLTest_AssertCheck(SDL_Libretro_AddDiskImage(lr, TEST_CONTENT_PATH) == true, "AddDiskImage adds a second disk");
        SDLTest_AssertCheck(SDL_Libretro_InsertDisk(lr) == true, "InsertDisk after adding");
        SDL_Libretro_SetMenuOpen(menu, false);
        SDL_Libretro_UpdateMenu(menu);
        SDL_Libretro_SetMenuOpen(menu, true);
        SDL_Libretro_UpdateMenu(menu);
        SDL_Libretro_RenderMenu(menu);
        SDLTest_AssertCheck(menu->disksButton->visible == nk_true, "Disks page appears with two disks");
        SDLTest_AssertCheck(test_MenuIsSubmenuPage(menu->disksButton), "The Disks page ends with a Back button");
        menu->diskSelected = 1;
        SDL_Libretro_MenuDiskClicked(NULL, menu);
        SDLTest_AssertCheck(SDL_Libretro_GetDiskIndex(lr) == 1, "The menu swap changes the disk index");

        // About page with a loaded core: core and content lines appear.
        SDL_Libretro_MenuBuildAbout(menu);
        bool aboutHasCore = false;
        bool aboutHasContent = false;
        bool aboutHasSize = false;
        for (size_t offset = 0; offset < menu->aboutTextLength; offset += SDL_strlen(menu->aboutText + offset) + 1) {
            const char* line = menu->aboutText + offset;
            aboutHasCore |= SDL_strncmp(line, "Core: ", 6) == 0;
            aboutHasContent |= SDL_strncmp(line, "Content: ", 9) == 0;
            aboutHasSize |= SDL_strncmp(line, "Size: ", 6) == 0;
        }
        SDLTest_AssertCheck(aboutHasCore, "About shows the loaded core");
        SDLTest_AssertCheck(aboutHasContent, "About shows the loaded content");
        SDLTest_AssertCheck(aboutHasSize, "About shows the video size");
        SDLTest_AssertCheck(test_MenuIsSubmenuPage(menu->aboutButton), "The About page ends with a Back button");

        // Backing out of About from its bottom returns to a top level that
        // fits the window unscrolled, not left at About's offset. The height
        // is between the top level's content and About's, so only About scrolls.
        SDL_SetWindowSize(window, 1280, 700);
        SDL_SyncWindow(window);
        menuWindow = nk_window_find(menu->ctx, SDL_LIBRETRO_MENU_WINDOW_TITLE);
        nk_console* aboutBack = menu->aboutButton->children[cvector_size(menu->aboutButton->children) - 1];
        nk_console_set_active_parent(menu->aboutButton);
        nk_console_set_active_widget(aboutBack);
        ((nk_console_top_data*)menu->console->data)->scroll_to_widget = aboutBack;
        for (int i = 0; i < 2; i++) {
            SDL_Libretro_UpdateMenu(menu);
            SDL_Libretro_RenderMenu(menu);
        }
        SDLTest_AssertCheck(menuWindow != NULL && menuWindow->scrollbar.y > 0,
            "About scrolls down to its Back button, got %u", menuWindow != NULL ? menuWindow->scrollbar.y : 0);
        SDLTest_AssertCheck(test_MenuWindowTitleIs(menu, "About"), "The window title shows the About page's name");
        SDLTest_AssertCheck(nk_window_find(menu->ctx, SDL_LIBRETRO_MENU_WINDOW_TITLE) == menuWindow && nk_window_find(menu->ctx, "About") == NULL,
            "The retitled window keeps its identity");
        nk_console_trigger_event(aboutBack, NK_CONSOLE_EVENT_CLICKED);
        for (int i = 0; i < 2; i++) {
            SDL_Libretro_UpdateMenu(menu);
            SDL_Libretro_RenderMenu(menu);
        }
        SDLTest_AssertCheck(nk_console_active_parent(menu->console) == menu->console, "Back leaves About for the top level");
        SDLTest_AssertCheck(menuWindow != NULL && menuWindow->scrollbar.y == 0,
            "The top level is scrolled back up, got %u", menuWindow != NULL ? menuWindow->scrollbar.y : 0);
        SDLTest_AssertCheck(test_MenuWindowTitleIs(menu, SDL_LIBRETRO_MENU_WINDOW_TITLE), "The top level shows the default window title");
        SDL_SetWindowSize(window, 320, 240);
        SDL_SyncWindow(window);

        // About lists the cores that can be loaded, skipping a .info file
        // whose core library is missing.
        const char* aboutCoreDir = "/tmp/sdl_libretro_about_cores";
        test_RemoveCoreDir(aboutCoreDir);
        SDL_CreateDirectory(aboutCoreDir);
        char aboutCorePath[SDL_LIBRETRO_MAX_PATH];
        SDL_snprintf(aboutCorePath, sizeof(aboutCorePath), "%s/text%s", aboutCoreDir, SDL_LIBRETRO_CORE_EXTENSION);
        SDL_CopyFile(TEST_CORE_PATH, aboutCorePath);
        test_WriteCoreInfo(aboutCoreDir, "text", "Text Core", "txt", NULL);
        test_WriteCoreInfo(aboutCoreDir, "missing", "Missing Core", "zzz", NULL);
        SDL_Libretro_SetCoreDirectory(lr, aboutCoreDir);
        SDL_Libretro_MenuBuildAbout(menu);
        bool aboutHasCount = false;
        bool aboutHasCoreName = false;
        bool aboutHasMissing = false;
        for (size_t offset = 0; offset < menu->aboutTextLength; offset += SDL_strlen(menu->aboutText + offset) + 1) {
            const char* line = menu->aboutText + offset;
            aboutHasCount |= SDL_strcmp(line, "Available Cores: 1") == 0;
            aboutHasCoreName |= SDL_strcmp(line, "  Text Core") == 0;
            aboutHasMissing |= SDL_strstr(line, "Missing Core") != NULL;
        }
        SDLTest_AssertCheck(aboutHasCount, "About counts the available cores");
        SDLTest_AssertCheck(aboutHasCoreName, "About lists an available core by name");
        SDLTest_AssertCheck(!aboutHasMissing, "About skips a core whose library is missing");
        test_RemoveCoreDir(aboutCoreDir);

#ifndef __EMSCRIPTEN__
        // The Load Game filter holds every core's extensions, however many
        // there are, listing an extension shared by several cores just once.
        const char* filterCoreDir = "/tmp/sdl_libretro_filter_cores";
        char previousCoreDir[SDL_LIBRETRO_MAX_PATH];
        SDL_strlcpy(previousCoreDir, lr->coreDirectory, sizeof(previousCoreDir));
        test_RemoveCoreDir(filterCoreDir);
        SDL_CreateDirectory(filterCoreDir);
        for (int i = 0; i < 40; i++) {
            char base[32];
            char name[32];
            char extensions[64];
            SDL_snprintf(base, sizeof(base), "core%02d", i);
            SDL_snprintf(name, sizeof(name), "Core %02d", i);
            SDL_snprintf(extensions, sizeof(extensions), "a%02d|b%02d|c%02d|%s", i, i, i, (i % 2) ? "DUP" : "dup");
            test_WriteCoreInfo(filterCoreDir, base, name, extensions, NULL);
        }
        test_WriteCoreInfo(filterCoreDir, "zzz", "Zzz Last Core", "lastext", NULL);
        SDL_Libretro_SetCoreDirectory(lr, filterCoreDir);
        SDL_Libretro_MenuUpdateLoadGameFilter(menu);
        const char* loadFilter = nk_console_file_get_filter(menu->loadGameButton);
        SDLTest_AssertCheck(loadFilter != NULL && SDL_strlen(loadFilter) > 1024,
            "The Load Game filter outgrows the old 1024 byte buffer, got %u bytes", loadFilter != NULL ? (unsigned)SDL_strlen(loadFilter) : 0);
        SDLTest_AssertCheck(test_CountFilterToken(loadFilter, ".lastext") == 1, "The Load Game filter keeps the last core's extension");
        SDLTest_AssertCheck(test_CountFilterToken(loadFilter, ".LASTEXT") == 1, "The Load Game filter keeps its upper case variant");
        SDLTest_AssertCheck(test_CountFilterToken(loadFilter, ".a39") == 1, "The Load Game filter keeps every core's extensions");
        SDLTest_AssertCheck(test_CountFilterToken(loadFilter, ".dup") == 1 && test_CountFilterToken(loadFilter, ".DUP") == 1,
            "An extension shared by several cores is listed once");
#if defined(SDL_LIBRETRO_ENABLE_PHYSFS) && !defined(SDL_LIBRETRO_DISABLE_PHYSFS)
        SDLTest_AssertCheck(test_CountFilterToken(loadFilter, ".zip") == 1 && test_CountFilterToken(loadFilter, ".ZIP") == 1,
            "The Load Game filter keeps .zip with many cores");
        SDLTest_AssertCheck(test_CountFilterToken(loadFilter, ".7z") == 1 && test_CountFilterToken(loadFilter, ".7Z") == 1,
            "The Load Game filter lists every archive type PhysFS can mount");
#endif
        test_RemoveCoreDir(filterCoreDir);
        SDL_Libretro_SetCoreDirectory(lr, previousCoreDir);
        SDL_Libretro_MenuUpdateLoadGameFilter(menu);
#endif

        // Reloading the same core while the menu stays open frees the option
        // strings Core Options borrows, so it must rebuild before it draws.
        SDL_Libretro_UnloadCore(lr);
        SDL_Libretro_LoadCore(lr, TEST_CORE_PATH);
        SDL_Libretro_LoadGame(lr, TEST_CONTENT_PATH);
        SDL_Libretro_AreOptionsDirty(lr); // As for a core that registers its options just once.
        SDLTest_AssertCheck(menu->builtOptionCount == lr->core.optionCount, "Same-core reload keeps the option count");
        SDL_Libretro_UpdateMenu(menu);
        SDLTest_AssertCheck(menu->builtCoreGeneration == lr->coreGeneration, "Same-core reload rebuilds the core pages");
        SDLTest_AssertCheck(test_MenuIsSubmenuPage(menu->optionsButton), "The Core Options page ends with a Back button");
        nk_console_set_active_parent(menu->optionsButton);
        SDL_Libretro_RenderMenu(menu);
        SDL_Libretro_UpdateMenu(menu);
        SDL_Libretro_RenderMenu(menu);
        SDLTest_AssertCheck(menu->optionsButton->activeWidget == menu->optionsButton->children[0],
            "Opening a page focuses its first widget");

        // A core with no options to show hides the page, and doesn't leave
        // the user stuck inside it.
        for (unsigned i = 0; i < lr->core.optionCount; i++) {
            lr->core.options[i].visible = false;
        }
        SDL_Libretro_MenuBuildOptions(menu);
        SDLTest_AssertCheck(menu->optionsButton->visible == nk_false, "Core Options hides with nothing to show");
        SDLTest_AssertCheck(nk_console_active_parent(menu->console) == menu->optionsButton->parent,
            "Hiding Core Options while it's open goes back to its parent");
        nk_console_set_active_parent(menu->console);
#endif

        SDL_Libretro_DestroyMenu(menu);
    }
    SDL_Libretro_Destroy(lr);

    // Theme persistence round-trip through the config file.
    SDL_RemovePath("menu_test.cfg");
    SDL_Libretro* lrSave = SDL_Libretro_Create();
    SDL_Libretro_InitConfigFile(lrSave, "menu_test.cfg");
    SDL_Libretro_SetRenderer(lrSave, renderer);
    SDL_LibretroMenu* menuSave = SDL_Libretro_CreateMenu(lrSave);
    if (menuSave != NULL) {
        // Closing the menu after a change writes the config straight away.
        SDL_Libretro_SetMenuOpen(menuSave, true);
        SDL_Libretro_SetMenuStyle(menuSave, SDL_LIBRETRO_MENU_STYLE_DRACULA);
        SDL_Libretro_SetMenuOpen(menuSave, false);
        SDLTest_AssertCheck(menuSave->settingsDirty == false && menuSave->configUnsaved == false, "Closing the menu flushes changed settings");
        SDL_ini* peek = INI_Load("menu_test.cfg");
        SDLTest_AssertCheck(peek != NULL && INI_GetInt(peek, NULL, "menutheme", -1) == (Sint64)SDL_LIBRETRO_MENU_STYLE_DRACULA,
            "Closing the menu saves the config");
        INI_Destroy(peek);

        // UI scale persists like the theme.
        menuSave->uiScaleIndex = 3;
        SDL_Libretro_MenuUIScaleChanged(NULL, menuSave);

        // Mute captures the pre-mute volume and silences the output.
        SDL_Libretro_SetVolume(lrSave, 0.5f);
        menuSave->muteChecked = nk_true;
        SDL_Libretro_MenuMuteChanged(menuSave, NULL);
        SDLTest_AssertCheck(SDL_Libretro_GetVolume(lrSave) == 0.0f, "Mute drops the volume to zero");

        // Rebound, unbound and disabled hotkeys persist like the theme.
        SDL_Libretro_SetMenuHotkey(menuSave, SDL_LIBRETRO_MENU_HOTKEY_SAVE_STATE, SDLK_F5);
        SDL_Libretro_SetMenuHotkey(menuSave, SDL_LIBRETRO_MENU_HOTKEY_RESET, SDLK_SEMICOLON);
        SDL_Libretro_SetMenuHotkey(menuSave, SDL_LIBRETRO_MENU_HOTKEY_VOLUME_UP, SDLK_UNKNOWN);
        SDL_Libretro_SetMenuHotkeyButton(menuSave, SDL_LIBRETRO_MENU_HOTKEY_SCREENSHOT, SDL_GAMEPAD_BUTTON_BACK);
        SDL_Libretro_SetMenuHotkeysEnabled(menuSave, false);

        SDL_Libretro_DestroyMenu(menuSave);
    }
    SDL_strlcpy(lrSave->fileBrowserStartDirectory, "roms", sizeof(lrSave->fileBrowserStartDirectory));
    // A rebound key persists through the config file alongside the menu state.
    SDL_Libretro_SetKeyboardMapping(lrSave, RETRO_DEVICE_ID_JOYPAD_B, SDL_SCANCODE_K);
    SDL_Libretro_SetGamepadMapping(lrSave, 1, RETRO_DEVICE_ID_JOYPAD_B, SDL_GAMEPAD_BUTTON_NORTH);
    SDL_Libretro_SetAnalogToDigital(lrSave, 1, SDL_LIBRETRO_ANALOG_TO_DIGITAL_LEFT);
    SDL_Libretro_SetMousePort(lrSave, 1);
    SDL_Libretro_SetLanguage(lrSave, RETRO_LANGUAGE_GERMAN);
    SDL_Libretro_SetRewindMemoryLimit(lrSave, (size_t)48 << 20);
    SDL_Libretro_SetSRAMAutoSaveInterval(lrSave, 120);
    SDL_Libretro_Destroy(lrSave); // Writes the config file.

    SDL_Libretro* lrLoad = SDL_Libretro_Create();
    SDL_Libretro_InitConfigFile(lrLoad, "menu_test.cfg");
    SDL_Libretro_SetRenderer(lrLoad, renderer);
    SDL_LibretroMenu* menuLoad = SDL_Libretro_CreateMenu(lrLoad);
    SDLTest_AssertCheck(menuLoad != NULL && SDL_Libretro_GetMenuStyle(menuLoad) == SDL_LIBRETRO_MENU_STYLE_DRACULA,
        "Menu theme persists through the config file");
    SDLTest_AssertCheck(menuLoad != NULL && menuLoad->muteChecked == nk_true, "Mute state persists through the config file");
    SDLTest_AssertCheck(SDL_Libretro_GetVolume(lrLoad) == 0.0f, "Volume stays muted after reload");
    SDLTest_AssertCheck(lrLoad->ini != NULL && SDL_strcmp(INI_GetString(lrLoad->ini, NULL, "hotkey_savestate", ""), "F5") == 0,
        "Hotkeys are saved by key name");
    SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkey(menuLoad, SDL_LIBRETRO_MENU_HOTKEY_SAVE_STATE) == SDLK_F5,
        "A rebound hotkey persists through the config file");
    SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkey(menuLoad, SDL_LIBRETRO_MENU_HOTKEY_RESET) == SDLK_SEMICOLON,
        "A hotkey on a comment character persists through the config file");
    SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkey(menuLoad, SDL_LIBRETRO_MENU_HOTKEY_VOLUME_UP) == SDLK_UNKNOWN,
        "An unbound hotkey stays unbound after reload");
    SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkey(menuLoad, SDL_LIBRETRO_MENU_HOTKEY_LOAD_STATE) == SDLK_F4 &&
        SDL_Libretro_GetMenuHotkey(menuLoad, SDL_LIBRETRO_MENU_HOTKEY_VOLUME_DOWN) == SDLK_MINUS,
        "Untouched hotkeys keep their defaults");
    SDLTest_AssertCheck(SDL_Libretro_GetMenuHotkeyButton(menuLoad, SDL_LIBRETRO_MENU_HOTKEY_SCREENSHOT) == SDL_GAMEPAD_BUTTON_BACK &&
        SDL_Libretro_GetMenuHotkeyButton(menuLoad, SDL_LIBRETRO_MENU_HOTKEY_MENU) == SDL_GAMEPAD_BUTTON_GUIDE,
        "Hotkey gamepad buttons persist through the config file");
    SDLTest_AssertCheck(menuLoad != NULL && SDL_Libretro_GetMenuHotkeysEnabled(menuLoad) == false,
        "Disable Hotkeys persists through the config file");
    SDLTest_AssertCheck(menuLoad != NULL && nk_console_is_disabled(menuLoad->hotkeysKeyboardButton) && nk_console_is_disabled(menuLoad->hotkeysGamepadButton),
        "Persisted Disable Hotkeys disables the Keyboard and Gamepad pages");
    SDLTest_AssertCheck(lrLoad->keyboardPlayer1[RETRO_DEVICE_ID_JOYPAD_B] == SDL_SCANCODE_K,
        "Keyboard bindings persist through the config file");
    SDLTest_AssertCheck(lrLoad->keyboardPlayer1[RETRO_DEVICE_ID_JOYPAD_A] == SDL_SCANCODE_X,
        "Untouched bindings keep their defaults");
    SDLTest_AssertCheck(lrLoad->gamepadButtons[1][RETRO_DEVICE_ID_JOYPAD_B] == SDL_GAMEPAD_BUTTON_NORTH,
        "Gamepad bindings persist through the config file per port");
    SDLTest_AssertCheck(lrLoad->gamepadButtons[0][RETRO_DEVICE_ID_JOYPAD_B] == SDL_GAMEPAD_BUTTON_SOUTH,
        "Untouched gamepad ports keep their defaults");
    SDLTest_AssertCheck(SDL_Libretro_GetAnalogToDigital(lrLoad, 1) == SDL_LIBRETRO_ANALOG_TO_DIGITAL_LEFT,
        "Analog to Digital persists through the config file per port");
    SDLTest_AssertCheck(SDL_Libretro_GetAnalogToDigital(lrLoad, 0) == SDL_LIBRETRO_ANALOG_TO_DIGITAL_NONE,
        "Analog to Digital elsewhere stays None");
    SDLTest_AssertCheck(SDL_Libretro_GetMousePort(lrLoad) == 1, "Mouse port persists through the config file");
    SDLTest_AssertCheck(lrLoad->language == RETRO_LANGUAGE_GERMAN, "Language persists through the config file");
    SDLTest_AssertCheck(menuLoad != NULL && menuLoad->languageIndex == RETRO_LANGUAGE_GERMAN + 1,
        "The Language combobox reflects the persisted language");
    SDLTest_AssertCheck(SDL_Libretro_GetRewindMemoryLimit(lrLoad) == (size_t)48 << 20,
        "Rewind memory limit persists through the config file");
    SDLTest_AssertCheck(SDL_Libretro_GetSRAMAutoSaveInterval(lrLoad) == 120, "SRAM auto-save interval persists through the config file");
    if (menuLoad != NULL) {
        menuLoad->muteChecked = nk_false;
        SDL_Libretro_MenuMuteChanged(menuLoad, NULL);
        SDLTest_AssertCheck(SDL_fabsf(SDL_Libretro_GetVolume(lrLoad) - 0.5f) < 0.001f,
            "Unmute restores the pre-mute volume");
    }
    SDL_Libretro_DestroyMenu(menuLoad);
    SDL_Libretro_Destroy(lrLoad);
    SDL_RemovePath("menu_test.cfg");

    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
}
#if defined(TEST_CORE_PATH) && defined(TEST_CORE_NOVFS_PATH) && defined(TEST_CONTENT_PATH)
static int SDLCALL test_MenuCorePicker(void *arg) {
    SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "offscreen");
    SDL_Init(SDL_INIT_VIDEO);
    SDL_Window* window = SDL_CreateWindow("test", 320, 240, SDL_WINDOW_HIDDEN);
    SDL_Renderer* renderer = SDL_CreateRenderer(window, NULL);

    // Write .info files next to the built test cores so the directory scan
    // offers two candidates for .txt content.
    char coreDir[4096];
    SDL_strlcpy(coreDir, TEST_CORE_PATH, sizeof(coreDir));
    char* slash = SDL_strrchr(coreDir, '/');
    if (slash != NULL) {
        *slash = '\0';
    }
    char infoPath[4096];
    char infoPathNovfs[4096];
    const char* info1 = "corename = \"Test Core\"\nsupported_extensions = \"txt\"\n";
    const char* info2 = "corename = \"Test Core NoVFS\"\nsupported_extensions = \"txt\"\ndatabase = \"Test System\"\n";
    SDL_snprintf(infoPath, sizeof(infoPath), "%s/test_core.info", coreDir);
    SDL_snprintf(infoPathNovfs, sizeof(infoPathNovfs), "%s/test_core_novfs.info", coreDir);
    SDL_SaveFile(infoPath, info1, SDL_strlen(info1));
    SDL_SaveFile(infoPathNovfs, info2, SDL_strlen(info2));

    SDL_Libretro* lr = SDL_Libretro_Create();
    SDL_Libretro_SetRenderer(lr, renderer);
    SDL_Libretro_SetCoreDirectory(lr, coreDir);
    SDLTest_AssertCheck(lr->coreLibraryCount == 2, "Core scan finds two cores, got %u", lr->coreLibraryCount);

    SDL_LibretroMenu* menu = SDL_Libretro_CreateMenu(lr);
    SDLTest_AssertCheck(menu != NULL, "CreateMenu succeeds");
    if (menu != NULL) {
        // Ambiguous content requests the picker instead of loading.
        SDL_strlcpy(menu->loadGamePath, TEST_CONTENT_PATH, sizeof(menu->loadGamePath));
        SDL_Libretro_MenuLoadPendingGame(menu);
        SDLTest_AssertCheck(menu->corePickerPending == true, "Ambiguous content queues the core picker");
        SDLTest_AssertCheck(menu->coreChoicesCount == 2, "Two candidates collected, got %d", menu->coreChoicesCount);
        SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == false, "Game is not loaded until a core is chosen");

        // The next update builds the picker and navigates into it.
        SDL_Libretro_SetMenuOpen(menu, true);
        SDL_Libretro_UpdateMenu(menu);
        SDL_Libretro_RenderMenu(menu);
        SDLTest_AssertCheck(nk_console_active_parent(menu->console) == menu->corePickerButton,
            "Picker is the active menu level");
        SDLTest_AssertCheck(test_MenuIsSubmenuPage(menu->corePickerButton), "The picker ends with a Back button");
        nk_console_set_active_parent(menu->corePickerButton);

        // Choosing a candidate loads the core and the pending game.
        SDL_Libretro_MenuCoreChoiceClicked(menu, (void*)menu->coreChoices[0]);
        SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Choosing a core loads the pending game");
        SDLTest_AssertCheck(SDL_Libretro_IsMenuOpen(menu) == false, "Menu closes after the picked core loads");
        SDLTest_AssertCheck(nk_console_active_parent(menu->console) == menu->console,
            "Navigation resets to the top level");

        // A folder named in a core's database narrows the candidates to it.
        SDLTest_AssertCheck(SDL_Libretro_MenuCollectCoreCandidates(menu, "/roms/Test System/game.txt") == 1 &&
            SDL_strcmp(menu->coreChoices[0]->corename, "Test Core NoVFS") == 0, "The folder narrows the candidates");
        SDLTest_AssertCheck(SDL_Libretro_MenuCollectCoreCandidates(menu, "/roms/Test System/game") == 1,
            "The folder alone finds a candidate");

        // An archive is matched by the content inside it.
#ifdef TEST_CONTENT_ZIP_PATH
        SDLTest_AssertCheck(SDL_Libretro_MenuCollectCoreCandidates(menu, TEST_CONTENT_ZIP_PATH) == 2,
            "Both cores fit the archive's content, got %d", menu->coreChoicesCount);
#else
        SDLTest_AssertCheck(SDL_Libretro_MenuCollectCoreCandidates(menu, "/roms/game.zip") == 0,
            "Without PhysFS, an archive is matched by its own extension");
#endif

        // With a single matching core, the game loads directly.
        SDL_RemovePath(infoPathNovfs);
        SDL_Libretro_SetCoreDirectory(lr, coreDir);
        SDL_Libretro_UnloadCore(lr);
        SDL_strlcpy(menu->loadGamePath, TEST_CONTENT_PATH, sizeof(menu->loadGamePath));
        SDL_Libretro_MenuLoadPendingGame(menu);
        SDLTest_AssertCheck(menu->corePickerPending == false, "Single match skips the picker");
        SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Single match loads the game directly");

        // Content no core can load leaves the running game alone.
        const char* unsupportedPath = "menu_unsupported.pdf";
        SDL_SaveFile(unsupportedPath, "%PDF", 4);
        SDL_Libretro_MenuLoadGame(menu, unsupportedPath);
        SDLTest_AssertCheck(SDL_Libretro_IsCoreReady(lr) == true, "Unsupported content keeps the core loaded");
        SDLTest_AssertCheck(SDL_Libretro_IsGameReady(lr) == true, "Unsupported content keeps the game running");
        SDLTest_AssertCheck(menu->loadGamePath[0] == '\0', "Unsupported content clears the pending load");
        const char* unsupportedMessage = SDL_Libretro_GetMessage(lr);
        SDLTest_AssertCheck(unsupportedMessage != NULL && SDL_strstr(unsupportedMessage, "menu_unsupported.pdf") != NULL,
            "Unsupported content reports which file no core can load");
        SDL_RemovePath(unsupportedPath);

        SDL_Libretro_DestroyMenu(menu);
    }

    SDL_RemovePath(infoPath);
    SDL_RemovePath(infoPathNovfs);
    SDL_Libretro_Destroy(lr);
    SDL_DestroyRenderer(renderer);
    SDL_DestroyWindow(window);
    SDL_Quit();
    return TEST_COMPLETED;
}
#endif /* TEST_CORE_NOVFS_PATH */
#endif /* SDL_LIBRETRO_ENABLE_MENU */

/* Test case references. The function name doubles as the test name via #fn,
   and file-scope compound literals let us list the cases inline. */
#define LIBRETRO_TEST_CASE(fn, desc) \
    &(const SDLTest_TestCaseReference){ fn, #fn, desc, TEST_ENABLED }

static const SDLTest_TestCaseReference *testCases[] = {
    LIBRETRO_TEST_CASE(test_CreateDestroy,    "Create context, verify defaults, destroy"),
    LIBRETRO_TEST_CASE(test_StateQueries,     "Query getters on fresh context"),
    LIBRETRO_TEST_CASE(test_NullSafety,       "All getters handle NULL without crashing"),
    LIBRETRO_TEST_CASE(test_DirectorySetters, "Directory and username setters"),
    LIBRETRO_TEST_CASE(test_CoreLoadError,     "A claimed core that fails to load reports why"),
    LIBRETRO_TEST_CASE(test_CoreLibrarySorted, "Core library is sorted by name"),
    LIBRETRO_TEST_CASE(test_CoreForFolder,     "Core picked by the content's folder"),
    LIBRETRO_TEST_CASE(test_VolumeSpeed,      "Volume and speed with clamping"),
    LIBRETRO_TEST_CASE(test_FastforwardOverrideSpeed, "Fast-forward override restores the user's speed"),
    LIBRETRO_TEST_CASE(test_DRCDisable,       "Disabling DRC unwinds the ratio nudge"),
    LIBRETRO_TEST_CASE(test_Input,            "Keyboard mapping, virtual buttons, port device"),
    LIBRETRO_TEST_CASE(test_GamepadEvents,    "Gamepad hotplug events update gamepadCount"),
    LIBRETRO_TEST_CASE(test_GamepadScan, "A new context opens the connected gamepads"),
    LIBRETRO_TEST_CASE(test_Options,          "Core options on empty list"),
    LIBRETRO_TEST_CASE(test_SetVariablesLegacy, "Legacy SET_VARIABLES parsing without truncation"),
    LIBRETRO_TEST_CASE(test_PerfInterface,   "Perf interface CPU features and counters"),
    LIBRETRO_TEST_CASE(test_Language,        "Language detection, override, and INTL option merges"),
    LIBRETRO_TEST_CASE(test_Rewind,           "Rewind buffer setup and speed"),
    LIBRETRO_TEST_CASE(test_RewindBuffer,     "Rewind codec round-trip and capture/step"),
    LIBRETRO_TEST_CASE(test_SRAMAutoSave,     "SRAM auto-save loads and saves with the game"),
    LIBRETRO_TEST_CASE(test_Memory,           "Memory get/set, save/load, and memory map"),
    LIBRETRO_TEST_CASE(test_PathHelpers,      "Path splitting and core name lookup"),
    LIBRETRO_TEST_CASE(test_SavePath,         "Derived save path and game reload"),
    LIBRETRO_TEST_CASE(test_OptionVisibility, "Core options, categories, and SET_CORE_OPTIONS_DISPLAY"),
    LIBRETRO_TEST_CASE(test_UpdateOptionVisibility, "Update option visibility via core callback"),
    LIBRETRO_TEST_CASE(test_OptionsDirtyIndependent, "Core and app consume independent dirty flags"),
    LIBRETRO_TEST_CASE(test_OptionValuesFull,  "An option can use every value slot"),
    LIBRETRO_TEST_CASE(test_SerializationQuirks, "SET_SERIALIZATION_QUIRKS and _2 are handled alike"),
    LIBRETRO_TEST_CASE(test_GetOverscan, "GET_OVERSCAN reports overscan is cropped"),
    LIBRETRO_TEST_CASE(test_EnvironmentQueries, "Preferred HW render and device power follow libretro.h"),
    LIBRETRO_TEST_CASE(test_ProcAddress, "SET_PROC_ADDRESS_CALLBACK backs GetProcAddress"),
    LIBRETRO_TEST_CASE(test_OptionReregister, "Re-registering an option updates it"),
    LIBRETRO_TEST_CASE(test_CategoryReregister, "Re-registering a category updates it"),
    LIBRETRO_TEST_CASE(test_OptionSetReplaced, "A new option set drops stale options"),
    LIBRETRO_TEST_CASE(test_RewindConfig,     "Rewind settings round-trip through the config"),
    LIBRETRO_TEST_CASE(test_LateOptionConfig, "Late-registered options get their saved values"),
    LIBRETRO_TEST_CASE(test_ConfigUnparseable, "An unparseable config is never overwritten"),
    LIBRETRO_TEST_CASE(test_SaveConfig,       "SaveConfig writes the config before Destroy"),
    LIBRETRO_TEST_CASE(test_InitConfig,       "InitConfig uses the pref path config"),
    LIBRETRO_TEST_CASE(test_LoadCore,         "Load test core and verify metadata"),
    LIBRETRO_TEST_CASE(test_Subsystem,        "Subsystem info incl. per-rom memory descriptors"),
    LIBRETRO_TEST_CASE(test_LoadGame,         "Load game, run frames, save/load state"),
    LIBRETRO_TEST_CASE(test_FrameTime,         "Frame-time callback receives measured deltas"),
    LIBRETRO_TEST_CASE(test_FramePacing,       "Core keeps its frame rate in off-rate and slow loops"),
    LIBRETRO_TEST_CASE(test_Shutdown,         "A shutdown request stops the core until its game unloads"),
    LIBRETRO_TEST_CASE(test_UnloadGameRunState, "Unloading a game resets rewind speed and run-loop state"),
    LIBRETRO_TEST_CASE(test_GameInfoExt,       "Extended game info via GET_GAME_INFO_EXT"),
    LIBRETRO_TEST_CASE(test_LoadGameNoContent, "Load game with no content file"),
    LIBRETRO_TEST_CASE(test_StartCoreWithoutContent, "Start a library core without content"),
    LIBRETRO_TEST_CASE(test_LoadGameSpecial,   "Load subsystem content by name, description, and id"),
    LIBRETRO_TEST_CASE(test_LoadGameIO,        "Load game from an SDL_IOStream"),
    LIBRETRO_TEST_CASE(test_LoadGameIOFullpath, "IO load spills need_fullpath content to disk"),
#ifdef TEST_CONTENT_ZIP_PATH
    LIBRETRO_TEST_CASE(test_PhysFSLoadGameZip, "Load game out of a zip via PhysFS"),
#ifdef TEST_CONTENT_7Z_PATH
    LIBRETRO_TEST_CASE(test_PhysFSLoadGame7z, "Load game out of a 7z via PhysFS"),
#endif
    LIBRETRO_TEST_CASE(test_PhysFSLoadGameZipFullpath, "need_fullpath content inside a zip served via the VFS"),
    LIBRETRO_TEST_CASE(test_PhysFSForeignMount, "Archives mounted by someone else are left alone"),
    LIBRETRO_TEST_CASE(test_PhysFSVFSNewer,    "VFS v5 and v6 callbacks on archive entries"),
    LIBRETRO_TEST_CASE(test_PhysFSBlockExtract, "block_extract cores receive the raw archive"),
    LIBRETRO_TEST_CASE(test_PhysFSBlockExtractLibrary, "block_extract library cores receive the raw archive"),
    LIBRETRO_TEST_CASE(test_PhysFSNonZip,      "PhysFS loader passes non-zip content through"),
    LIBRETRO_TEST_CASE(test_PhysFSLoadGameIO,  "Load game out of a zip stream via PhysFS"),
    LIBRETRO_TEST_CASE(test_PhysFSLeavesAppVFS, "PhysFS leaves an app VFS alone"),
    LIBRETRO_TEST_CASE(test_PhysFSPickPriority, "Content pick prefers disc metadata and base-name matches"),
    LIBRETRO_TEST_CASE(test_PhysFSNestedDir,   "Content in a zip subdirectory is found"),
    LIBRETRO_TEST_CASE(test_PhysFSLoadSecondZip, "Loading a second zip keeps it mounted"),
    LIBRETRO_TEST_CASE(test_PhysFSSpillFallback, "Full-path cores without VFS get an extracted file"),
#endif
    LIBRETRO_TEST_CASE(test_LoadGameNoRenderer, "Load game without a renderer, attach one later"),
    LIBRETRO_TEST_CASE(test_SetRenderer,       "SetRenderer NULL handling and renderer swap rebuild"),
    LIBRETRO_TEST_CASE(test_Rotation,          "Rotation-aware fit rect and pointer mapping"),
    LIBRETRO_TEST_CASE(test_VideoEdgeCases,    "Integer fit, empty frames, framebuffer lock and device reset"),
    LIBRETRO_TEST_CASE(test_MouseMotion,       "Mouse deltas come from relative motion events"),
    LIBRETRO_TEST_CASE(test_MousePort,         "Mouse, pointer, and lightgun answer one port"),
    LIBRETRO_TEST_CASE(test_PointerLightgun,   "Pointer press, lightgun bounds, wheel, and stale mouse deltas"),
    LIBRETRO_TEST_CASE(test_InputDescriptorCopy, "Input descriptors and controller info are deep-copied"),
    LIBRETRO_TEST_CASE(test_LoadGameFailure,   "Failed load resets content state cleanly"),
    LIBRETRO_TEST_CASE(test_EnvCopyAllocFailure, "Env copies fail cleanly when allocation fails"),
    LIBRETRO_TEST_CASE(test_ContentExtension,  "Content extension extraction"),
    LIBRETRO_TEST_CASE(test_ExtensionInList,   "Extension-in-pipe-list matching"),
    LIBRETRO_TEST_CASE(test_PortDeviceOnLoad, "Port devices re-applied after game load"),
    LIBRETRO_TEST_CASE(test_DiskControl,      "Disk control eject/insert/swap/add"),
    LIBRETRO_TEST_CASE(test_DiskImageIO,      "Disk images keep a path and buffer"),
    LIBRETRO_TEST_CASE(test_AudioLatency,     "Audio latency get/set and sample rate"),
    LIBRETRO_TEST_CASE(test_Microphone,       "Only one microphone opens at a time"),
    LIBRETRO_TEST_CASE(test_AudioInitPausedRewind, "Audio init survives paused and rewind speeds"),
    LIBRETRO_TEST_CASE(test_AudioZeroSampleRate, "Audio falls back to default sample rate when core reports 0"),
    LIBRETRO_TEST_CASE(test_AudioQueueOverflow, "Audio queue hard cap trims overflow"),
    LIBRETRO_TEST_CASE(test_AudioSingleSampleFlush, "Single audio samples flush at the end of each frame"),
    LIBRETRO_TEST_CASE(test_PixelFormats,     "Pixel format switch (RGB565, XRGB8888, 0RGB1555)"),
    LIBRETRO_TEST_CASE(test_Cheats,           "Cheat set/reset with and without core"),
    LIBRETRO_TEST_CASE(test_OSD,              "OSD message push, query, duplicate, and clear"),
    LIBRETRO_TEST_CASE(test_VFSTruncate,      "VFS truncate keeps the handle usable"),
    LIBRETRO_TEST_CASE(test_VFSContract,      "VFS open, mkdir and opendir follow the contract"),
    LIBRETRO_TEST_CASE(test_VFSMetadata,      "VFS v5 read-only state, mtime and dirent_stat"),
    LIBRETRO_TEST_CASE(test_VFSCopy,          "VFS v5 resumable copy"),
    LIBRETRO_TEST_CASE(test_VFSPositional,    "VFS v6 read_at and write_at"),
    LIBRETRO_TEST_CASE(test_VFSVersion,       "VFS version negotiation"),
    LIBRETRO_TEST_CASE(test_SetVFS,           "SetVFS overrides and PhysFS_Init routing"),
    LIBRETRO_TEST_CASE(test_Events,           "SDL event pushes: env dispatch, watches, and lifecycle"),
    LIBRETRO_TEST_CASE(test_EventsUnhandled,  "Unhandled env commands warn once and stay claimable"),
    LIBRETRO_TEST_CASE(test_EventRange,       "Create reserves the SDL_EVENT_LIBRETRO range"),
#ifdef SDL_LIBRETRO_ENABLE_MENU
    LIBRETRO_TEST_CASE(test_Menu,             "Menu create/toggle/update/render lifecycle"),
#if defined(TEST_CORE_PATH) && defined(TEST_CORE_NOVFS_PATH) && defined(TEST_CONTENT_PATH)
    LIBRETRO_TEST_CASE(test_MenuCorePicker,   "Select Core picker for ambiguous content"),
#endif
#endif
    NULL
};

static const SDLTest_TestSuiteReference testSuite = {
    "SDL_libretro",
    NULL, // Setup
    testCases,
    NULL // Teardown
};

int main(int argc, char *argv[]) {
    SDLTest_TestSuiteReference *suites[] = {
        (SDLTest_TestSuiteReference *)&testSuite,
        NULL
    };

    SDLTest_CommonState *state = SDLTest_CommonCreateState(argv, 0);
    SDLTest_TestSuiteRunner *runner = SDLTest_CreateTestSuiteRunner(state, suites);
    int result = SDLTest_ExecuteTestSuiteRunner(runner);
    SDLTest_DestroyTestSuiteRunner(runner);
    SDLTest_CommonDestroyState(state);

    return result;
}
