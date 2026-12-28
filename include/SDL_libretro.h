/**
 * SDL_libretro - SDL3 libretro frontend library
 *
 * Single-header library. To compile the implementation, define
 * SDL_LIBRETRO_IMPLEMENTATION in exactly ONE translation unit before
 * including this header:
 *
 *     #define SDL_LIBRETRO_IMPLEMENTATION
 *     #include "SDL_libretro.h"
 *
 * Every other translation unit includes "SDL_libretro.h" normally.
 *
 * Copyright (c) 2026 Rob Loach
 *
 * This software is provided "as-is", without any express or implied warranty.
 * In no event will the authors be held liable for any damages arising from
 * the use of this software.
 *
 * Permission is granted to anyone to use this software for any purpose,
 * including commercial applications, and to alter it and redistribute it
 * freely, subject to the following restrictions:
 *
 *   1. The origin of this software must not be misrepresented; you must not
 *      claim that you wrote the original software. If you use this software
 *      in a product, an acknowledgment in the product documentation would be
 *      appreciated but is not required.
 *
 *   2. Altered source versions must be plainly marked as such, and must not
 *      be misrepresented as being the original software.
 *
 *   3. This notice may not be removed or altered from any source distribution.
 *
 * @file SDL_libretro.h
 */

#ifndef SDL_LIBRETRO_H
#define SDL_LIBRETRO_H

#include <SDL3/SDL.h>
#include "libretro.h"

#if !SDL_VERSION_ATLEAST(3, 4, 14)
#error "SDL_libretro requires SDL 3.4.14 or newer"
#endif

/**
 * \defgroup SDL_Libretro SDL_Libretro
 * @{
 */

/**
 * The major version of SDL_Libretro.
 *
 * \see SDL_LIBRETRO_VERSION
 * \see SDL_LIBRETRO_VERSION_ATLEAST
 */
#define SDL_LIBRETRO_MAJOR_VERSION 0

/**
 * The minor version of SDL_Libretro.
 *
 * \see SDL_LIBRETRO_VERSION
 * \see SDL_LIBRETRO_VERSION_ATLEAST
 */
#define SDL_LIBRETRO_MINOR_VERSION 2

/**
 * The micro/patch version of SDL_Libretro.
 *
 * \see SDL_LIBRETRO_VERSION
 * \see SDL_LIBRETRO_VERSION_ATLEAST
 */
#define SDL_LIBRETRO_MICRO_VERSION 0

/**
 * Retrieves an integer representation of the of the SDL_Libretro version.
 */
#define SDL_LIBRETRO_VERSION SDL_VERSIONNUM(SDL_LIBRETRO_MAJOR_VERSION, SDL_LIBRETRO_MINOR_VERSION, SDL_LIBRETRO_MICRO_VERSION)

/**
 * Checks if SDL_Libretro is at least the given version.
 */
#define SDL_LIBRETRO_VERSION_ATLEAST(X, Y, Z) (SDL_LIBRETRO_VERSION >= SDL_VERSIONNUM(X, Y, Z))

/**
 * A libretro frontend context: one loaded core, its game, and the settings
 * that carry across cores.
 *
 * Treat it as an opaque handle. It is created with SDL_Libretro_Create() and
 * freed with SDL_Libretro_Destroy(), and there is one at a time. Its fields are only visible in the
 * translation unit that defines SDL_LIBRETRO_IMPLEMENTATION, and they are
 * implementation details that may change at any time; applications should
 * only use the SDL_Libretro_* functions to read or change its state.
 *
 * @see SDL_Libretro_Create()
 */
typedef struct SDL_Libretro SDL_Libretro;

/**
 * When rendering the libretro context, determine how to display within the destination.
 */
typedef enum SDL_LibretroFitMode {
    SDL_LIBRETRO_FIT_FIRST = 0, /**< The default fit mode to fit within the destination. */
    SDL_LIBRETRO_FIT_ASPECT = 0, /**< Keep the same aspect ratio, and fit within the confines of the destination. */
    SDL_LIBRETRO_FIT_INTEGER = 1, /**< Keep the same aspect ratio, scaling the core's frame height by a whole multiple within the confines of the destination; the width follows the aspect ratio, so it is a whole multiple only for square pixels. Same as SDL_LIBRETRO_FIT_ASPECT when the destination is smaller than the native frame. */
    SDL_LIBRETRO_FIT_STRETCH = 2, /**< Ignore the aspect ratio, and stretch the image to match the destination rectangle. */
    SDL_LIBRETRO_FIT_COUNT = 3 /**< The number of possible fit modes. */
} SDL_LibretroFitMode;

/**
 * Which analog stick, if any, also registers D-Pad presses for a controller port.
 *
 * @see SDL_Libretro_SetAnalogToDigital()
 */
typedef enum SDL_LibretroAnalogToDigital {
    SDL_LIBRETRO_ANALOG_TO_DIGITAL_NONE = 0, /**< Only the D-Pad drives the retro joypad's directions. */
    SDL_LIBRETRO_ANALOG_TO_DIGITAL_LEFT = 1, /**< The left analog stick also registers D-Pad presses. */
    SDL_LIBRETRO_ANALOG_TO_DIGITAL_RIGHT = 2, /**< The right analog stick also registers D-Pad presses. */
    SDL_LIBRETRO_ANALOG_TO_DIGITAL_COUNT = 3 /**< The number of possible modes. */
} SDL_LibretroAnalogToDigital;

#ifdef __cplusplus
extern "C" {
#endif

// Libretro Instance

SDL_Libretro* SDL_Libretro_Create(void);
void SDL_Libretro_Destroy(SDL_Libretro* lr);
int SDL_Libretro_GetVersion(void);

// Directories

bool SDL_Libretro_SetCoreDirectory(SDL_Libretro* lr, const char* path);
bool SDL_Libretro_SetSaveDirectory(SDL_Libretro* lr, const char* path);
bool SDL_Libretro_SetSystemDirectory(SDL_Libretro* lr, const char* path);
bool SDL_Libretro_SetCoreAssetsDirectory(SDL_Libretro* lr, const char* path);
const char* SDL_Libretro_GetCoreDirectory(SDL_Libretro* lr);
const char* SDL_Libretro_GetSaveDirectory(SDL_Libretro* lr);
const char* SDL_Libretro_GetSystemDirectory(SDL_Libretro* lr);
const char* SDL_Libretro_GetCoreAssetsDirectory(SDL_Libretro* lr);
bool SDL_Libretro_SetUsername(SDL_Libretro* lr, const char* username);
const char* SDL_Libretro_GetUsername(SDL_Libretro* lr);

/**
 * Override the language reported to cores through RETRO_ENVIRONMENT_GET_LANGUAGE.
 *
 * By default the language is detected from the first of SDL_GetPreferredLocales(), falling back to RETRO_LANGUAGE_ENGLISH. Cores usually query the language while loading, so set it before SDL_Libretro_LoadCore().
 *
 * @param lr The SDL_Libretro context.
 * @param language A RETRO_LANGUAGE_* value. A negative value, or RETRO_LANGUAGE_LAST and above, drops the override and goes back to detecting it from the system locale.
 * @see SDL_Libretro_GetLanguage()
 */
void SDL_Libretro_SetLanguage(SDL_Libretro* lr, int language);

/**
 * Get the language reported to cores through RETRO_ENVIRONMENT_GET_LANGUAGE.
 *
 * @param lr The SDL_Libretro context.
 * @return The RETRO_LANGUAGE_* override set with SDL_Libretro_SetLanguage(), or the one detected from the system locale when there is none. RETRO_LANGUAGE_ENGLISH when lr is NULL.
 * @see SDL_Libretro_SetLanguage()
 */
int SDL_Libretro_GetLanguage(const SDL_Libretro* lr);

// Config

bool SDL_Libretro_InitConfig(SDL_Libretro* lr, const char* org, const char* app);
bool SDL_Libretro_InitConfigFile(SDL_Libretro* lr, const char* file);
bool SDL_Libretro_SaveConfig(SDL_Libretro* lr);

// Core

bool SDL_Libretro_LoadCore(SDL_Libretro* lr, const char* core);
void SDL_Libretro_UnloadCore(SDL_Libretro* lr);
bool SDL_Libretro_IsCoreReady(const SDL_Libretro* lr);
bool SDL_Libretro_ShouldQuit(const SDL_Libretro* lr);

// Game

bool SDL_Libretro_LoadGame(SDL_Libretro* lr, const char* gamePath);
bool SDL_Libretro_LoadGame_IO(SDL_Libretro* lr, SDL_IOStream* src, const char* path, bool closeio);
void SDL_Libretro_UnloadGame(SDL_Libretro* lr);
bool SDL_Libretro_IsGameReady(const SDL_Libretro* lr);
bool SDL_Libretro_IsGameRequired(const SDL_Libretro* lr);
bool SDL_Libretro_Reset(SDL_Libretro* lr);
void SDL_Libretro_Update(SDL_Libretro* lr);

// Video

bool SDL_Libretro_SetRenderer(SDL_Libretro* lr, SDL_Renderer* renderer);
SDL_Renderer* SDL_Libretro_GetRenderer(const SDL_Libretro* lr);
SDL_Texture* SDL_Libretro_GetTexture(const SDL_Libretro* lr);
SDL_Surface* SDL_Libretro_CreateSurface(const SDL_Libretro* lr);
bool SDL_Libretro_SaveScreenshot(const SDL_Libretro* lr, const char* path);
bool SDL_Libretro_Render(SDL_Libretro* lr, SDL_Renderer* renderer, const SDL_FRect* dstRect);
void SDL_Libretro_GetSize(const SDL_Libretro* lr, int* w, int* h);
float SDL_Libretro_GetAspectRatio(const SDL_Libretro* lr);
double SDL_Libretro_GetFPS(const SDL_Libretro* lr);
int SDL_Libretro_GetRotation(const SDL_Libretro* lr);
bool SDL_Libretro_SetFitMode(SDL_Libretro* lr, SDL_LibretroFitMode mode);
SDL_LibretroFitMode SDL_Libretro_GetFitMode(const SDL_Libretro* lr);
bool SDL_Libretro_SetScaleMode(SDL_Libretro* lr, SDL_ScaleMode mode);
SDL_ScaleMode SDL_Libretro_GetScaleMode(const SDL_Libretro* lr);

// Audio

void SDL_Libretro_SetVolume(SDL_Libretro* lr, float volume);
float SDL_Libretro_GetVolume(const SDL_Libretro* lr);
void SDL_Libretro_SetSpeed(SDL_Libretro* lr, float speed);
float SDL_Libretro_GetSpeed(const SDL_Libretro* lr);
bool SDL_Libretro_IsFastforwardOverrideActive(const SDL_Libretro* lr);
void SDL_Libretro_SetAudioLatency(SDL_Libretro* lr, unsigned latencyMs);
unsigned SDL_Libretro_GetAudioLatency(const SDL_Libretro* lr);
double SDL_Libretro_GetSampleRate(const SDL_Libretro* lr);

// Input

void SDL_Libretro_HandleEvent(SDL_Libretro* lr, const SDL_Event* event);
bool SDL_Libretro_SetPortDevice(SDL_Libretro* lr, unsigned port, unsigned device);
unsigned SDL_Libretro_GetPortDevice(const SDL_Libretro* lr, unsigned port);
void SDL_Libretro_SetKeyboardMapping(SDL_Libretro* lr, int retroButton, SDL_Scancode scancode);
void SDL_Libretro_SetGamepadMapping(SDL_Libretro* lr, unsigned port, int retroButton, SDL_GamepadButton button);
void SDL_Libretro_SetAnalogToDigital(SDL_Libretro* lr, unsigned port, SDL_LibretroAnalogToDigital stick);
SDL_LibretroAnalogToDigital SDL_Libretro_GetAnalogToDigital(const SDL_Libretro* lr, unsigned port);
void SDL_Libretro_SetMousePort(SDL_Libretro* lr, unsigned port);
unsigned SDL_Libretro_GetMousePort(const SDL_Libretro* lr);
void SDL_Libretro_SetVirtualButton(SDL_Libretro* lr, unsigned port, int button, bool pressed);
unsigned SDL_Libretro_GetInputDescriptorCount(const SDL_Libretro* lr);
bool SDL_Libretro_GetInputDescriptor(const SDL_Libretro* lr, unsigned index, unsigned* port, unsigned* device, unsigned* id, const char** description);

// Events

/**
 * The base SDL event type for SDL_libretro events.
 *
 * SDL_libretro reports everything through the SDL event queue as
 * SDL_UserEvent, with event->user.data1 the SDL_Libretro* that sent it.
 *
 * Environment commands the library doesn't handle itself arrive as
 * `SDL_EVENT_LIBRETRO_ENVIRONMENT(RETRO_ENVIRONMENT_*)`, with the data pointer
 * the core passed in event->user.data2.
 *
 * The data pointer is only valid while the core waits inside the environment
 * call, so to implement a command, handle the event from an
 * SDL_AddEventWatch() callback — watches run synchronously during the push —
 * and set event->user.code to a non-zero value there to tell the core the
 * command succeeded. An SDL_SetEventFilter() filter can claim the same way,
 * and may return false to drop the event. A claimed command is consumed and
 * doesn't also reach the event queue; unclaimed commands arrive there once,
 * with the data pointer already expired. user.reserved is used internally to
 * tell queued copies of the same command apart.
 *
 * The range is a fixed offset into the SDL user events, so the types work as
 * `case` labels. The first SDL_Libretro_Create() in a process reserves
 * SDL_EVENT_LIBRETRO through SDL_EVENT_LIBRETRO_LAST with
 * SDL_RegisterEvents(), so events the application registers afterwards land
 * past it. Applications registering events before then should keep below
 * SDL_EVENT_LIBRETRO; a warning is logged when they've reached into it.
 */
#define SDL_EVENT_LIBRETRO (SDL_EVENT_USER + 0x1000)

/**
 * The last SDL event type in the SDL_libretro range. Every SDL_libretro
 * event falls within SDL_EVENT_LIBRETRO to SDL_EVENT_LIBRETRO_LAST.
 */
#define SDL_EVENT_LIBRETRO_LAST (SDL_EVENT_LIBRETRO | 0xFFF)

/**
 * The SDL event type a RETRO_ENVIRONMENT_* command arrives as, when
 * SDL_libretro leaves the command to the application.
 *
 * The command number takes the low ten bits, and the
 * RETRO_ENVIRONMENT_EXPERIMENTAL and RETRO_ENVIRONMENT_PRIVATE flags each get
 * a bit of their own, so commands that share a number, like
 * RETRO_ENVIRONMENT_SET_SERIALIZATION_QUIRKS and the experimental
 * RETRO_ENVIRONMENT_SET_HW_SHARED_CONTEXT, stay apart. Plain commands come out
 * as `SDL_EVENT_LIBRETRO | RETRO_ENVIRONMENT_*`. It's a constant expression,
 * so it works as a `case` label:
 *
 *     case SDL_EVENT_LIBRETRO_ENVIRONMENT(RETRO_ENVIRONMENT_GET_CAMERA_INTERFACE):
 *
 * Commands numbered 0x400 and up, or carrying both flags, aren't reported.
 *
 * @see SDL_LIBRETRO_ENVIRONMENT_COMMAND()
 * @see SDL_EVENT_LIBRETRO_ENVIRONMENT_LAST
 */
#define SDL_EVENT_LIBRETRO_ENVIRONMENT(cmd) (SDL_EVENT_LIBRETRO | ((cmd) & 0x3FF) | (((cmd) >> 6) & 0xC00))

/**
 * The last SDL event type an environment command can arrive as. Events from
 * SDL_EVENT_LIBRETRO to here are environment commands.
 *
 * @see SDL_EVENT_LIBRETRO_ENVIRONMENT()
 */
#define SDL_EVENT_LIBRETRO_ENVIRONMENT_LAST (SDL_EVENT_LIBRETRO | 0xBFF)

/**
 * The RETRO_ENVIRONMENT_* command, flags included, that an environment event
 * type stands for; the reverse of SDL_EVENT_LIBRETRO_ENVIRONMENT().
 *
 * @see SDL_EVENT_LIBRETRO_ENVIRONMENT()
 */
#define SDL_LIBRETRO_ENVIRONMENT_COMMAND(type) ((((type) - SDL_EVENT_LIBRETRO) & 0x3FF) | ((((type) - SDL_EVENT_LIBRETRO) & 0xC00) << 6))

#define SDL_EVENT_LIBRETRO_CORE_LOADED (SDL_EVENT_LIBRETRO | 0xF00) /**< A core finished loading; data2 is the core name, valid until the next load or unload. @see SDL_Libretro_GetCoreName() */
#define SDL_EVENT_LIBRETRO_GAME_LOADED (SDL_EVENT_LIBRETRO | 0xF01) /**< A game finished loading, whether directly or through the menu; data2 is the game name, valid until the next load or unload. @see SDL_Libretro_GetGameName() */
#define SDL_EVENT_LIBRETRO_MENU_OPENED (SDL_EVENT_LIBRETRO | 0xF02) /**< The menu became visible; the game pauses. data2 is the SDL_LibretroMenu. */
#define SDL_EVENT_LIBRETRO_MENU_CLOSED (SDL_EVENT_LIBRETRO | 0xF03) /**< The menu was dismissed; the game resumes. data2 is the SDL_LibretroMenu. */
#define SDL_EVENT_LIBRETRO_CORE_UNLOADED (SDL_EVENT_LIBRETRO | 0xF04) /**< The core was unloaded, along with any game it ran. */
#define SDL_EVENT_LIBRETRO_GAME_UNLOADED (SDL_EVENT_LIBRETRO | 0xF05) /**< The game was unloaded, whether directly or through the core unloading. */
#define SDL_EVENT_LIBRETRO_SHUTDOWN (SDL_EVENT_LIBRETRO | 0xF06) /**< The core requested shutdown. @see SDL_Libretro_ShouldQuit() */
#define SDL_EVENT_LIBRETRO_GEOMETRY_CHANGED (SDL_EVENT_LIBRETRO | 0xF07) /**< The video size, aspect ratio, or timing changed mid-game. @see SDL_Libretro_GetSize() */
#define SDL_EVENT_LIBRETRO_OPTIONS_CHANGED (SDL_EVENT_LIBRETRO | 0xF08) /**< The core options, their values, or their visibility changed; bursts coalesce into one queued event. @see SDL_Libretro_GetOptionCount() */
#define SDL_EVENT_LIBRETRO_MESSAGE (SDL_EVENT_LIBRETRO | 0xF09) /**< A new on-screen message was queued; data2 is the message text, valid while the message is queued; the event is withdrawn if the message clears, or is found expired by SDL_Libretro_Update(), SDL_Libretro_GetMessageCount() or a later message, before it is polled. @see SDL_Libretro_GetMessage() */

// Save States

size_t SDL_Libretro_GetStateSize(const SDL_Libretro* lr);
bool SDL_Libretro_SaveState(SDL_Libretro* lr, const char* file);
bool SDL_Libretro_SaveState_IO(SDL_Libretro* lr, SDL_IOStream* dst, bool closeio);
bool SDL_Libretro_LoadState(SDL_Libretro* lr, const char* file);
bool SDL_Libretro_LoadState_IO(SDL_Libretro* lr, SDL_IOStream* src, bool closeio);

// Memory

bool SDL_Libretro_SaveMemory(SDL_Libretro* lr, unsigned memoryType, const char* file);
bool SDL_Libretro_SaveMemory_IO(SDL_Libretro* lr, unsigned memoryType, SDL_IOStream* dst, bool closeio);
bool SDL_Libretro_LoadMemory(SDL_Libretro* lr, unsigned memoryType, const char* file);
bool SDL_Libretro_LoadMemory_IO(SDL_Libretro* lr, unsigned memoryType, SDL_IOStream* src, bool closeio);
void* SDL_Libretro_GetMemoryData(const SDL_Libretro* lr, unsigned memoryType, size_t* size);
bool SDL_Libretro_SetMemoryData(SDL_Libretro* lr, unsigned memoryType, const void* data, size_t size);
bool SDL_Libretro_SaveSRAM(SDL_Libretro* lr, const char* file);
bool SDL_Libretro_SaveSRAM_IO(SDL_Libretro* lr, SDL_IOStream* dst, bool closeio);
bool SDL_Libretro_LoadSRAM(SDL_Libretro* lr, const char* file);
bool SDL_Libretro_LoadSRAM_IO(SDL_Libretro* lr, SDL_IOStream* src, bool closeio);
void SDL_Libretro_SetSRAMAutoSave(SDL_Libretro* lr, bool enabled);
bool SDL_Libretro_GetSRAMAutoSave(const SDL_Libretro* lr);
void SDL_Libretro_SetSRAMAutoSaveInterval(SDL_Libretro* lr, unsigned seconds);
unsigned SDL_Libretro_GetSRAMAutoSaveInterval(const SDL_Libretro* lr);
unsigned SDL_Libretro_GetMemoryMapCount(const SDL_Libretro* lr);
bool SDL_Libretro_GetMemoryMapDescriptor(const SDL_Libretro* lr, unsigned index, Uint64* flags, void** ptr, size_t* offset, size_t* start, size_t* select, size_t* disconnect, size_t* len, const char** addrspace);
void* SDL_Libretro_GetMapAddress(const SDL_Libretro* lr, size_t address, size_t* regionRemaining);

// Core Options

/**
 * One selectable value for a core option.
 */
typedef struct SDL_LibretroOptionValue {
    const char* value; /**< The value the core stores. */
    const char* label; /**< Human-readable name; may be NULL, in which case display value itself. */
} SDL_LibretroOptionValue;

/**
 * A core option and its current state.
 */
typedef struct SDL_LibretroOption {
    const char* key; /**< Unique identifier the core queries. */
    const char* desc; /**< Human-readable name. */
    const char* info; /**< Description / help text; may be empty. */
    const char* value; /**< The current value. */
    const char* defaultValue; /**< The default value. */
    const char* category; /**< Key of the category it belongs to; empty if none. */
    bool visible; /**< Whether the frontend should display it. */
    unsigned valuesCount; /**< The number of populated entries in values. */
    SDL_LibretroOptionValue* values; /**< The selectable values; dynamically allocated. */
    unsigned valuesCapacity; /**< Allocated capacity of the values array. */
} SDL_LibretroOption;

/**
 * A group of related core options.
 */
typedef struct SDL_LibretroCategory {
    const char* key; /**< Unique identifier referenced by SDL_LibretroOption::category. */
    const char* desc; /**< Human-readable name. */
    const char* info; /**< Description / help text; may be empty. */
} SDL_LibretroCategory;

unsigned SDL_Libretro_GetOptionCount(const SDL_Libretro* lr);
const SDL_LibretroOption* SDL_Libretro_GetOption(const SDL_Libretro* lr, const char* key);
const SDL_LibretroOption* SDL_Libretro_GetOptionByIndex(const SDL_Libretro* lr, unsigned index);
bool SDL_Libretro_SetOptionValue(SDL_Libretro* lr, const char* key, const char* value);
const char* SDL_Libretro_GetOptionValue(SDL_Libretro* lr, const char* key);
const char* SDL_Libretro_GetOptionValueLabel(SDL_Libretro* lr, const char* key);
bool SDL_Libretro_CycleOptionValue(SDL_Libretro* lr, const char* key, int direction);
bool SDL_Libretro_ResetOption(SDL_Libretro* lr, const char* key);
void SDL_Libretro_ResetAllOptions(SDL_Libretro* lr);
bool SDL_Libretro_AreOptionsDirty(SDL_Libretro* lr);
bool SDL_Libretro_UpdateOptionVisibility(SDL_Libretro* lr);
unsigned SDL_Libretro_GetCategoryCount(const SDL_Libretro* lr);
const SDL_LibretroCategory* SDL_Libretro_GetCategory(const SDL_Libretro* lr, const char* key);
const SDL_LibretroCategory* SDL_Libretro_GetCategoryByIndex(const SDL_Libretro* lr, unsigned index);

// Subsystems

bool SDL_Libretro_LoadGameSpecial(SDL_Libretro* lr, const char* subsystem, const char** paths, unsigned numPaths);
bool SDL_Libretro_LoadGameSpecialById(SDL_Libretro* lr, unsigned subsystemId, const char** paths, unsigned numPaths);

// Disk Control

unsigned SDL_Libretro_GetDiskCount(const SDL_Libretro* lr);
unsigned SDL_Libretro_GetDiskIndex(const SDL_Libretro* lr);
bool SDL_Libretro_SetDiskIndex(SDL_Libretro* lr, unsigned index);
bool SDL_Libretro_EjectDisk(SDL_Libretro* lr);
bool SDL_Libretro_InsertDisk(SDL_Libretro* lr);
bool SDL_Libretro_AddDiskImage(SDL_Libretro* lr, const char* path);
bool SDL_Libretro_AddDiskImage_IO(SDL_Libretro* lr, SDL_IOStream* src, const char* path, bool closeio);
bool SDL_Libretro_GetDiskLabel(const SDL_Libretro* lr, unsigned index, char* label, size_t len);
bool SDL_Libretro_SetInitialDisk(SDL_Libretro* lr, unsigned index, const char* path);

// Cheats

bool SDL_Libretro_SetCheat(SDL_Libretro* lr, unsigned index, bool enabled, const char* code);
void SDL_Libretro_ResetCheats(SDL_Libretro* lr);

// Meta Data

const char* SDL_Libretro_GetCoreName(const SDL_Libretro* lr);
const char* SDL_Libretro_GetGameName(const SDL_Libretro* lr);
const char* SDL_Libretro_GetCoreVersion(const SDL_Libretro* lr);
const char* SDL_Libretro_GetValidExtensions(const SDL_Libretro* lr);
const char* SDL_Libretro_GetContentExtension(const SDL_Libretro* lr);
bool SDL_Libretro_GetBlockExtract(const SDL_Libretro* lr);
unsigned SDL_Libretro_GetPerformanceLevel(const SDL_Libretro* lr);
retro_proc_address_t SDL_Libretro_GetProcAddress(const SDL_Libretro* lr, const char* sym);
uint64_t SDL_Libretro_GetSerializationQuirks(const SDL_Libretro* lr);
enum retro_savestate_context SDL_Libretro_GetSavestateContext(const SDL_Libretro* lr);
void SDL_Libretro_SetSavestateContext(SDL_Libretro* lr, enum retro_savestate_context context);

// Utilities

size_t SDL_Libretro_GetFileName(char* dst, size_t dstSize, const char* path, bool withExtension);
size_t SDL_Libretro_GetSavePath(const SDL_Libretro* lr, const char* extension, char* dst, size_t dstSize);

// Rewind

bool SDL_Libretro_SetRewindEnabled(SDL_Libretro* lr, bool enabled, unsigned bufferFrames, unsigned captureInterval);
bool SDL_Libretro_GetRewindEnabled(const SDL_Libretro* lr);
double SDL_Libretro_GetRewindRemaining(const SDL_Libretro* lr);
size_t SDL_Libretro_GetRewindMemoryUsage(const SDL_Libretro* lr);
void SDL_Libretro_SetRewindMemoryLimit(SDL_Libretro* lr, size_t maxBytes);
size_t SDL_Libretro_GetRewindMemoryLimit(const SDL_Libretro* lr);
bool SDL_Libretro_SetRewindMemoryDuration(SDL_Libretro* lr, double seconds);

// VFS

void SDL_Libretro_SetVFS(SDL_Libretro* lr, void* vfs);

// Logging

void SDL_Libretro_SetLogLevel(SDL_Libretro* lr, SDL_LogPriority level);
SDL_LogPriority SDL_Libretro_GetLogLevel(const SDL_Libretro* lr);

// On-Screen Display

void SDL_Libretro_SetMessage(SDL_Libretro* lr, const char* msg, double duration);
const char* SDL_Libretro_GetMessage(SDL_Libretro* lr);
int SDL_Libretro_GetMessageProgress(SDL_Libretro* lr);
int SDL_Libretro_GetMessageType(SDL_Libretro* lr);
unsigned SDL_Libretro_GetMessageCount(SDL_Libretro* lr);
bool SDL_Libretro_GetMessageByIndex(SDL_Libretro* lr, int index, const char** msg, int* progress, int* type);

// PhysFS

bool SDL_Libretro_PhysFS_Init(SDL_Libretro* lr);
void SDL_Libretro_PhysFS_Quit(SDL_Libretro* lr);
bool SDL_Libretro_PhysFS_LoadGame(SDL_Libretro* lr, const char* gamePath);
bool SDL_Libretro_PhysFS_LoadGame_IO(SDL_Libretro* lr, SDL_IOStream* src, const char* path, bool closeio);

// Menu

/**
 * An in-app menu built on nuklear_console.
 *
 * Only available when the implementation is compiled with
 * SDL_LIBRETRO_ENABLE_MENU.
 *
 * @see SDL_Libretro_CreateMenu()
 */
typedef struct SDL_LibretroMenu SDL_LibretroMenu;

/**
 * Color themes for the menu.
 *
 * Every style but SDL_LIBRETRO_MENU_STYLE_DARK needs
 * SDL_LIBRETRO_ENABLE_MENU_THEMES.
 *
 * @see SDL_Libretro_SetMenuStyle()
 */
typedef enum SDL_LibretroMenuStyle {
    SDL_LIBRETRO_MENU_STYLE_CATPPUCCIN_MOCHA = 0, /**< Catppuccin Mocha, the darkest Catppuccin flavor. The default style. */
    SDL_LIBRETRO_MENU_STYLE_CATPPUCCIN_LATTE, /**< Catppuccin Latte, the light Catppuccin flavor. */
    SDL_LIBRETRO_MENU_STYLE_CATPPUCCIN_FRAPPE, /**< Catppuccin Frappe, a muted dark Catppuccin flavor. */
    SDL_LIBRETRO_MENU_STYLE_CATPPUCCIN_MACCHIATO, /**< Catppuccin Macchiato, a dark Catppuccin flavor between Frappe and Mocha. */
    SDL_LIBRETRO_MENU_STYLE_DRACULA, /**< The Dracula dark theme. */
    SDL_LIBRETRO_MENU_STYLE_DARK, /**< Nuklear's built-in default dark style. */
    SDL_LIBRETRO_MENU_STYLE_COUNT /**< The number of menu styles. */
} SDL_LibretroMenuStyle;

/**
 * The frontend actions the menu binds to keys and gamepad buttons.
 *
 * SDL_Libretro_HandleMenuEvent() runs them, and the Settings > Hot Keys page
 * rebinds them. Fast Forward, Slow Motion and Rewind last while held; the
 * rest fire on release.
 *
 * @see SDL_Libretro_SetMenuHotkey()
 */
typedef enum SDL_LibretroMenuHotkey {
    SDL_LIBRETRO_MENU_HOTKEY_MENU = 0, /**< Open or close the menu. F1 (SDL_LIBRETRO_MENU_TOGGLE_KEY) and the gamepad Guide button by default. */
    SDL_LIBRETRO_MENU_HOTKEY_FAST_FORWARD, /**< Run at double speed while held. Space by default. */
    SDL_LIBRETRO_MENU_HOTKEY_SLOW_MOTION, /**< Run at half speed while held. Tab by default. */
    SDL_LIBRETRO_MENU_HOTKEY_REWIND, /**< Rewind while held, when rewind is enabled. Backspace by default. */
    SDL_LIBRETRO_MENU_HOTKEY_SAVE_STATE, /**< Save the state. F2 by default. */
    SDL_LIBRETRO_MENU_HOTKEY_LOAD_STATE, /**< Load the state. F4 by default. */
    SDL_LIBRETRO_MENU_HOTKEY_SCREENSHOT, /**< Save a screenshot. F12 by default. */
    SDL_LIBRETRO_MENU_HOTKEY_VOLUME_UP, /**< Raise the volume by 10%. = by default. */
    SDL_LIBRETRO_MENU_HOTKEY_VOLUME_DOWN, /**< Lower the volume by 10%. - by default. */
    SDL_LIBRETRO_MENU_HOTKEY_MUTE, /**< Mute or unmute the audio. Unbound by default. */
    SDL_LIBRETRO_MENU_HOTKEY_FULLSCREEN, /**< Toggle fullscreen. F11 by default. */
    SDL_LIBRETRO_MENU_HOTKEY_RESET, /**< Reset the game. Unbound by default. */
    SDL_LIBRETRO_MENU_HOTKEY_QUIT, /**< Push SDL_EVENT_QUIT. Unbound by default. */
    SDL_LIBRETRO_MENU_HOTKEY_COUNT /**< The number of hotkeys. */
} SDL_LibretroMenuHotkey;

SDL_LibretroMenu* SDL_Libretro_CreateMenu(SDL_Libretro* lr);
void SDL_Libretro_DestroyMenu(SDL_LibretroMenu* menu);
void SDL_Libretro_UpdateMenu(SDL_LibretroMenu* menu);
void SDL_Libretro_RenderMenu(SDL_LibretroMenu* menu);

bool SDL_Libretro_HandleMenuEvent(SDL_LibretroMenu* menu, const SDL_Event* event);

void SDL_Libretro_SetMenuOpen(SDL_LibretroMenu* menu, bool open);
void SDL_Libretro_ToggleMenu(SDL_LibretroMenu* menu);
bool SDL_Libretro_IsMenuOpen(const SDL_LibretroMenu* menu);

bool SDL_Libretro_OpenMenuPath(SDL_LibretroMenu* menu, const char* path);
bool SDL_Libretro_SetMenuStyle(SDL_LibretroMenu* menu, SDL_LibretroMenuStyle style);
SDL_LibretroMenuStyle SDL_Libretro_GetMenuStyle(const SDL_LibretroMenu* menu);

bool SDL_Libretro_SetMenuHotkey(SDL_LibretroMenu* menu, SDL_LibretroMenuHotkey hotkey, SDL_Keycode key);
SDL_Keycode SDL_Libretro_GetMenuHotkey(const SDL_LibretroMenu* menu, SDL_LibretroMenuHotkey hotkey);
bool SDL_Libretro_SetMenuHotkeyButton(SDL_LibretroMenu* menu, SDL_LibretroMenuHotkey hotkey, SDL_GamepadButton button);
SDL_GamepadButton SDL_Libretro_GetMenuHotkeyButton(const SDL_LibretroMenu* menu, SDL_LibretroMenuHotkey hotkey);
void SDL_Libretro_SetMenuHotkeysEnabled(SDL_LibretroMenu* menu, bool enabled);
bool SDL_Libretro_GetMenuHotkeysEnabled(const SDL_LibretroMenu* menu);

/**
 * Loads a game through the menu, showing the "Select Core" picker when more
 * than one scanned core fits the content equally well. Use for external
 * triggers like drag & drop.
 */
void SDL_Libretro_MenuLoadGame(SDL_LibretroMenu* menu, const char* path);

/**
 * A callback for menu entries added by the application.
 *
 * \see SDL_Libretro_AddMenuButton()
 * \see SDL_Libretro_AddMenuCheckbox()
 */
typedef void (*SDL_LibretroMenuCallback)(SDL_LibretroMenu* menu, void* userdata);

bool SDL_Libretro_AddMenuButton(SDL_LibretroMenu* menu, const char* label, SDL_LibretroMenuCallback callback, void* userdata);

bool SDL_Libretro_AddMenuCheckbox(SDL_LibretroMenu* menu, const char* label, bool* value, SDL_LibretroMenuCallback callback, void* userdata);

void SDL_Libretro_MenuScreenshotClicked(SDL_LibretroMenu* menu, void* userdata);

SDL_Libretro* SDL_Libretro_GetMenuLibretro(const SDL_LibretroMenu* menu);

void SDL_Libretro_SetMenuUserData(SDL_LibretroMenu* menu, void* userData);

void* SDL_Libretro_GetMenuUserData(const SDL_LibretroMenu* menu);

/**
 * @}
 */

#ifdef __cplusplus
}
#endif

#endif /* SDL_LIBRETRO_H */

/* ===================================================================== */
/*  Implementation                                                       */
/* ===================================================================== */
/* Outside the SDL_LIBRETRO_H include guard, so that defining
 * SDL_LIBRETRO_IMPLEMENTATION still compiles the implementation when this
 * header was already included earlier in the translation unit. */
#ifdef SDL_LIBRETRO_IMPLEMENTATION
#ifndef SDL_LIBRETRO_IMPLEMENTATION_ONCE
/**
 * @internal
 * Guards against compiling the implementation twice in one translation unit.
 */
#define SDL_LIBRETRO_IMPLEMENTATION_ONCE

#ifndef SDL_LIBRETRO_NO_INI_IMPLEMENTATION
#define SDL_INI_IMPLEMENTATION
#endif
#include "SDL_ini.h"

#ifndef SDL_LIBRETRO_MAX_PATH
/**
 * @internal
 * The maximum length for file system paths.
 */
#define SDL_LIBRETRO_MAX_PATH 4096
#endif
/**
 * @internal
 * The number of stereo frames buffered from retro_audio_sample_t before they are flushed to the audio stream.
 */
#define SDL_LIBRETRO_AUDIO_SINGLE_SAMPLE_BUFFER_SIZE 512

/**
 * @internal
 * The initial capacity of the on-screen display message queue.
 */
#define SDL_LIBRETRO_OSD_INITIAL_CAPACITY 4

#ifndef SDL_LIBRETRO_MAX_USERS
/**
 * The number of controller ports (gamepads) the frontend tracks.
 *
 * This is the single source of truth for every per-port cap: gamepad, rumble
 * and sensor arrays, port bound checks, and the value reported through
 * RETRO_ENVIRONMENT_GET_INPUT_MAX_USERS.
 */
#define SDL_LIBRETRO_MAX_USERS 4
#endif

/**
 * @internal
 * The number of RETRO_DEVICE_ID_JOYPAD_* button ids (0..R3 inclusive).
 *
 * RETRO_DEVICE_ID_JOYPAD_R3 + 1
 *
 * @see RETRO_DEVICE_ID_JOYPAD_R3
 */
#define SDL_LIBRETRO_MAX_JOYPAD_BUTTONS 16

/**
 * @internal
 * Display names for the RETRO_DEVICE_ID_JOYPAD_* buttons, indexed by id.
 * Doubles as the config keys for the player 1 keyboard bindings.
 */
// clang-format off
static const char* SDL_Libretro_JoypadButtonNames[SDL_LIBRETRO_MAX_JOYPAD_BUTTONS] = {
    "B", "Y", "Select", "Start", "Up", "Down", "Left", "Right",
    "A", "X", "L", "R", "L2", "R2", "L3", "R3",
};
// clang-format on

/**
 * @internal
 * Display names for the SDL_LibretroAnalogToDigital modes, indexed by mode.
 * Doubles as the config values for the per-port analog-to-digital setting.
 */
// clang-format off
static const char* SDL_Libretro_AnalogToDigitalNames[SDL_LIBRETRO_ANALOG_TO_DIGITAL_COUNT] = {
    "None", "Left", "Right",
};
// clang-format on

/**
 * @internal
 * A core discovered in the core directory, read from its libretro .info file.
 *
 * Used to pick a core by name, by content extension, or by the folders the
 * content is in.
 *
 * @see SDL_Libretro_SetCoreDirectory()
 */
typedef struct SDL_Libretro_CoreInfo {
    char* corename; /**< The core's display name (corename in the .info file). */
    char* supported_extensions; /**< The content extensions the core supports, separated by "|". */
    char* database; /**< The No-Intro/Redump names of the core's systems, separated by "|" (like "Nintendo - Game Boy"), or NULL. */
    char* path; /**< The path to the core's shared library. */
    bool needs_fullpath; /**< The core loads content from its path rather than from memory. */
    bool supports_no_game; /**< The core can start without content. */
    bool block_extract; /**< The core wants archives handed to it unextracted. */
} SDL_Libretro_CoreInfo;

/**
 * @internal
 * A message in the on-screen display queue.
 */
typedef struct SDL_LibretroOsdEntry {
    char* msg;
    Uint64 endTimeMs;
    unsigned priority;
    enum retro_message_type type;
    int8_t progress;
} SDL_LibretroOsdEntry;

/**
 * @internal
 * The libretro API functions resolved from a loaded core's shared library.
 */
typedef struct SDL_LibretroCoreSymbols {
    SDL_SharedObject* handle;
    void (*retro_init)(void);
    void (*retro_deinit)(void);
    unsigned (*retro_api_version)(void);
    void (*retro_set_environment)(retro_environment_t);
    void (*retro_set_video_refresh)(retro_video_refresh_t);
    void (*retro_set_audio_sample)(retro_audio_sample_t);
    void (*retro_set_audio_sample_batch)(retro_audio_sample_batch_t);
    void (*retro_set_input_poll)(retro_input_poll_t);
    void (*retro_set_input_state)(retro_input_state_t);
    void (*retro_get_system_info)(struct retro_system_info*);
    void (*retro_get_system_av_info)(struct retro_system_av_info*);
    void (*retro_set_controller_port_device)(unsigned port, unsigned device);
    void (*retro_reset)(void);
    void (*retro_run)(void);
    size_t (*retro_serialize_size)(void);
    bool (*retro_serialize)(void*, size_t);
    bool (*retro_unserialize)(const void*, size_t);
    void (*retro_cheat_reset)(void);
    void (*retro_cheat_set)(unsigned index, bool enabled, const char* code);
    bool (*retro_load_game)(const struct retro_game_info*);
    bool (*retro_load_game_special)(unsigned, const struct retro_game_info*, size_t);
    void (*retro_unload_game)(void);
    unsigned (*retro_get_region)(void);
    void* (*retro_get_memory_data)(unsigned);
    size_t (*retro_get_memory_size)(unsigned);
} SDL_LibretroCoreSymbols;

/**
 * @internal
 * A microphone opened by the core through the microphone interface.
 *
 * @see SDL_Libretro_MicOpen()
 */
typedef struct SDL_LibretroMicrophone {
    SDL_AudioStream* stream;
    unsigned rate; /**< The sample rate. */
    bool active; /**< Whether or not the micropohne device is active. */
    SDL_Libretro* lr; /**< A pointer back to the libretro data, used to dereference itself in case the core doesn't close for us. */
} SDL_LibretroMicrophone;

/**
 * @internal
 * A disk image added by SDL_Libretro_AddDiskImage() or SDL_Libretro_AddDiskImage_IO(), kept alive until the game unloads.
 */
typedef struct SDL_LibretroDiskImage {
    char* path; /**< The path handed to the core (the temp file, or the caller's path). */
    void* data; /**< The image bytes handed to the core, or NULL when passed by path. */
    bool temp; /**< `path` is a temp file to remove when the game unloads. */
} SDL_LibretroDiskImage;

/**
 * @internal
 * The state of the loaded core and its game; zeroed whenever the core unloads.
 */
typedef struct SDL_LibretroCoreData {
    SDL_LibretroCoreSymbols symbols;

    bool gameLoaded; /**< A game is currently loaded into the core (content or no-content). */
    bool shutdown; /**< Whether or not the core has requested to shutdown. */
    float speed; /**< The speed the core is running. 1.0f is normal, 0.5f slow motion, 1.5f fast forward, -1.0f rewind. Reset to 1.0f each time a core is loaded, and from rewind when the game unloads. */
    double speedAccumulator; /**< Fractional frames accumulated for run-loop pacing; reset with the game. */
    Uint64 lastTickNS; /**< Wall-clock of the previous RunFrame (SDL_GetTicksNS); 0 until first call, reset with the game. */
    Uint64 sramSavedNS; /**< When SRAM was last loaded, saved, or checked for the auto-save interval (SDL_GetTicksNS). */
    Uint32 sramSavedCRC; /**< CRC-32 of SRAM as of sramSavedNS, so unchanged SRAM isn't rewritten. */
    unsigned width, height;
    unsigned reportedWidth, reportedHeight; /**< The video size last announced with SDL_EVENT_LIBRETRO_GEOMETRY_CHANGED, so one change isn't reported twice. */
    double fps;
    double sampleRate;
    float aspectRatio;
    char corePath[SDL_LIBRETRO_MAX_PATH];
    char libraryName[128];
    char libraryVersion[128];
    char validExtensions[512];
    bool needFullpath;
    bool blockExtract; /**< True if the core wants to restrict extracting any archives prior to loading the real content. */
    bool usedVFS; /**< The core requested RETRO_ENVIRONMENT_GET_VFS_INTERFACE. */
    bool supportNoGame;
    unsigned apiVersion;
    enum retro_pixel_format pixelFormat;
    unsigned performanceLevel; /**< @see SDL_Libretro_GetPerformanceLevel() */
    struct retro_get_proc_address_interface procAddress; /**< @see SDL_Libretro_GetProcAddress() */
    uint64_t serializationQuirks; /**< The RETRO_SERIALIZATION_QUIRK_* flags the core set, less any the frontend doesn't know. @see SDL_Libretro_GetSerializationQuirks() */
    bool frameRun; /**< retro_run() has been called since the game loaded; states of RETRO_SERIALIZATION_QUIRK_MUST_INITIALIZE cores wait for it. */
    enum retro_savestate_context savestateContext;
    int rotation;
    int defaultRotation; /**< The rotation the core set before any game was loaded, which each game starts from. */

    // Video
    SDL_Texture* texture;
    SDL_FRect renderDstRect; /**< The desired destination rendering rectangle. */
    bool videoReinitPending; /**< True when the video requires a re-initialization. */

    /**
     * Non-NULL while a software buffer lock is active.
     * @see RETRO_ENVIRONMENT_GET_CURRENT_SOFTWARE_FRAMEBUFFER
     */
    void* softwareFramebufferPixels;

    // Audio
    SDL_AudioStream* audioStream;
    int audioQueueThresholdBytes;
    unsigned minimumAudioLatencyMs; /**< The core's RETRO_ENVIRONMENT_SET_MINIMUM_AUDIO_LATENCY request; 0 when it made none. */
    int16_t singleSampleBuffer[SDL_LIBRETRO_AUDIO_SINGLE_SAMPLE_BUFFER_SIZE * 2];
    size_t singleSampleCount;
    int audioDropWarnCount;
    bool audioReinitPending;
    struct retro_audio_callback audio_callback;
    struct retro_audio_buffer_status_callback audio_buffer_status; /**< @see SDL_Libretro_ReportAudioBufferStatus() */

    // Input
    float inputMouseX, inputMouseY; /**< Absolute mouse position in window coordinates, for the pointer and lightgun. */
    SDL_MouseButtonFlags inputMouseButtons; /**< Mouse buttons held this frame, snapshotted in SDL_Libretro_InputPoll(). */
    float inputMotionAccumX, inputMotionAccumY; /**< Relative mouse motion accumulated between frames via SDL_Libretro_HandleEvent(). */
    float inputMotionX, inputMotionY; /**< Relative mouse motion for the current frame, snapshotted in SDL_Libretro_InputPoll(). */
    float inputWheelAccumX, inputWheelAccumY; /**< Wheel delta accumulated between frames via SDL_Libretro_HandleEvent(). */
    float inputWheelX, inputWheelY; /**< Wheel deltas for the current frame, snapshotted in SDL_Libretro_InputPoll(). */
    unsigned portDeviceMap[SDL_LIBRETRO_MAX_USERS];
    bool virtualJoypadState[SDL_LIBRETRO_MAX_USERS][SDL_LIBRETRO_MAX_JOYPAD_BUTTONS];
    retro_keyboard_event_t keyboard_event;

    // Timing
    struct retro_frame_time_callback runloop_frame_time;
    Uint64 runloop_frame_time_last; /**< SDL_GetTicksNS() of the last frame-time callback tick batch; 0 restarts the clock so the next tick reports the core's reference. */

    // Fast-forward override
    struct retro_fastforwarding_override fastforwardOverride;
    bool fastforwardOverrideActive; /**< The core is forcing fast-forward. fastforwardOverride.inhibit_toggle applies whether or not this is set. */
    float fastforwardOverrideSavedSpeed; /**< The speed in effect when the core's fast-forward override became active, restored when it ends. */

    // Core Options
    SDL_LibretroOption* options; /**< The options that have been set by the core. The strings are owned by the context. */
    unsigned optionCount; /**< The number of options. */
    unsigned optionCapacity; /**< The capacity of the options array. */
    bool optionsDirtyCore; /**< An option changed since the core last polled GET_VARIABLE_UPDATE. */
    bool optionsReadByCore; /**< The core has read a variable with GET_VARIABLE. */
    bool optionsDirtyApp; /**< An option changed since the app last called SDL_Libretro_AreOptionsDirty(). */

    retro_core_options_update_display_callback_t optionsUpdateDisplayCallback; /**< A callback used to determine the visibility of options. */
    SDL_LibretroCategory* optionCategories; /**< Categories registered by the core. The strings are owned by the context. */
    unsigned optionCategoriesCount;
    unsigned optionCategoriesCapacity;

    // Input Descriptors
    struct retro_input_descriptor* inputDescriptors;
    unsigned inputDescriptorsCount;

    // Controller Information
    struct retro_controller_info* controllerInfo;
    unsigned controllerInfoCount;

    // Game Content
    char contentPath[SDL_LIBRETRO_MAX_PATH]; /**< The path to the content that's being loaded. */
    char contentName[SDL_LIBRETRO_MAX_PATH]; /**< The human-readable content name. */
    char contentDir[SDL_LIBRETRO_MAX_PATH]; /**< Directory of the content file, or of the archive when gameInfoExt.file_in_archive; backs gameInfoExt.dir. */
    char contentExt[32]; /**< Lower-case content extension; backs gameInfoExt.ext. */
    char contentArchive[SDL_LIBRETRO_MAX_PATH]; /**< Archive the content was read out of; backs gameInfoExt.archive_path when file_in_archive. */
    char contentFileName[SDL_LIBRETRO_MAX_PATH]; /**< Base name of the content file; backs gameInfoExt.name when contentName is an archive's and file_in_archive isn't set. */
    char contentTempPath[SDL_LIBRETRO_MAX_PATH]; /**< File spilled to the temp directory by SDL_Libretro_LoadGame_IO() for a need_fullpath core; removed when the content unloads. */
    char contentTempDir[SDL_LIBRETRO_MAX_PATH]; /**< Directory an archive was extracted into for a need_fullpath core that reads files from the OS; removed with its contents when the content unloads. */

    struct retro_game_info_ext gameInfoExt; /**< Extended game info handed to cores via GET_GAME_INFO_EXT for single-file loads (a 1-entry array). A non-NULL full_path marks it valid; .data owns the content buffer when persistent. */
    struct retro_game_info_ext* gameInfoExtArray; /**< Subsystem loads: one GET_GAME_INFO_EXT entry per content file, in subsystem order. The strings are owned by the context; NULL for single-file loads. */
    unsigned gameInfoExtCount; /**< Number of entries in gameInfoExtArray. */

    // Content Info Overrides
    struct retro_system_content_info_override* contentInfoOverrides; /**< Deep-copied; owned by the context. */
    unsigned contentInfoOverrideCount; /**< The number of content info overrides. @see contentInfoOverrides */

    // Subsystems
    struct retro_subsystem_info* subsystems; /**< Deep-copied from RETRO_ENVIRONMENT_SET_SUBSYSTEM_INFO; owned by the context. */
    unsigned subsystemCount;

    // Rumble
    float rumbleStrong[SDL_LIBRETRO_MAX_USERS];
    float rumbleWeak[SDL_LIBRETRO_MAX_USERS];

    // Sensors
    SDL_Sensor* sensorAccel[SDL_LIBRETRO_MAX_USERS];
    SDL_Sensor* sensorGyro[SDL_LIBRETRO_MAX_USERS];
    float sensorAccelData[SDL_LIBRETRO_MAX_USERS][3];
    float sensorGyroData[SDL_LIBRETRO_MAX_USERS][3];

    // Microphone
    SDL_LibretroMicrophone* microphone;

    // Disk control
    struct retro_disk_control_ext_callback disk_control;
    SDL_LibretroDiskImage* diskImages; /**< Images kept by SDL_Libretro_AddDiskImage() and SDL_Libretro_AddDiskImage_IO(); freed when the game unloads. */
    unsigned diskImageCount;

    // Memory Maps
    struct retro_memory_descriptor* memoryMapDescriptors;
    unsigned memoryMapDescriptorCount;

    // Dynamic Rate Control
    bool drcEnabled; /**< Dynamic Rate Control. @see SDL_Libretro_UpdateDRC() */
    float drcAdjustment; /**< How much the dynamic rate control should be adjusted. */
    double drcDriftAvg;

    // Performance Counter
    struct retro_perf_counter* perfCounters[64];
    unsigned perfCounterCount;
    retro_perf_tick_t gameTimeNSEC;

    Uint32 unhandledEnvWarned[0x400 / 32]; /**< One bit per environment command number already warned about as unhandled. */
} SDL_LibretroCoreData;

/**
 * @internal
 * One entry of the rewind buffer: an encoded save state delta, or a full state.
 */
typedef struct SDL_LibretroRewindDelta {
    unsigned char* data;
    size_t length; /* used bytes of the encoded delta */
    size_t capacity; /* allocated bytes of data (>= length); enables in-place reuse */
} SDL_LibretroRewindDelta;

/**
 * @internal
 * The definition of the SDL_Libretro context.
 *
 * Applications should treat SDL_Libretro as opaque and use the SDL_Libretro_*
 * functions instead of these fields.
 */
struct SDL_Libretro {
    // Persistent Settings Across Cores
    float volume; /**< The audio volume. */
    unsigned audioLatencyMs; /**< The application's audio latency, or 0 for SDL_LIBRETRO_AUDIO_DEFAULT_LATENCY_MS. @see SDL_Libretro_SetAudioLatency() */
    SDL_LibretroFitMode fitMode; /**< How the libretro context should fit into its destination when rendering. */
    SDL_ScaleMode scaleMode; /**< The texture filtering used when the libretro frame is scaled. @see SDL_Libretro_SetScaleMode() */
    SDL_Scancode keyboardPlayer1[SDL_LIBRETRO_MAX_JOYPAD_BUTTONS];
    SDL_GamepadButton gamepadButtons[SDL_LIBRETRO_MAX_USERS][SDL_LIBRETRO_MAX_JOYPAD_BUTTONS]; /**< SDL button per port and RETRO_DEVICE_ID_JOYPAD_*. @see SDL_Libretro_SetGamepadMapping() */
    SDL_LibretroAnalogToDigital analogToDigital[SDL_LIBRETRO_MAX_USERS]; /**< Which stick, if any, also drives each port's D-Pad. @see SDL_Libretro_SetAnalogToDigital() */
    unsigned mousePort; /**< The only port the mouse, pointer, and lightgun answer on. @see SDL_Libretro_SetMousePort() */
    bool sramAutoSave; /**< Load SRAM when a game loads, and save it when the game unloads. @see SDL_Libretro_SetSRAMAutoSave() */
    unsigned sramAutoSaveInterval; /**< Seconds between SRAM auto-saves while the game runs, or 0 for none. @see SDL_Libretro_SetSRAMAutoSaveInterval() */
    char coreDirectory[SDL_LIBRETRO_MAX_PATH];
    char saveDirectory[SDL_LIBRETRO_MAX_PATH];
    char systemDirectory[SDL_LIBRETRO_MAX_PATH];
    char coreAssetsDirectory[SDL_LIBRETRO_MAX_PATH];
    char playlistDirectory[SDL_LIBRETRO_MAX_PATH];
    char fileBrowserStartDirectory[SDL_LIBRETRO_MAX_PATH];
    char username[64];
    int language; /**< RETRO_LANGUAGE_* override, or -1 to detect from the system locale. @see SDL_Libretro_SetLanguage() */

    // Video
    SDL_Renderer* renderer; /**< The render target. @see SDL_Libretro_SetRenderer() */
    SDL_Window* window; /**< Derived from the renderer via SDL_GetRenderWindow(). */

    // Logging
    enum retro_log_level logLevel;

    // On-Screen Display Message Queue
    SDL_LibretroOsdEntry* osdQueue;
    int osdQueueCount;
    int osdQueueCapacity;

    // Virtual File System
    struct retro_vfs_interface vfs_interface;

    // Rewind (delta-compressed circular buffer)
    unsigned char* rewindReference;
    unsigned char* rewindScratch;
    unsigned char* rewindEncodeScratch; /* reusable worst-case-sized buffer for one-pass delta encoding */
    SDL_LibretroRewindDelta* rewindEntries;
    size_t rewindSlotSize;
    size_t rewindBytes; /* live encoded delta bytes currently stored */
    size_t rewindMaxBytes; /* memory budget for delta data; 0 = unbounded */
    unsigned rewindCapacity;
    unsigned rewindHead;
    unsigned rewindCount;
    unsigned rewindCaptureInterval;
    unsigned rewindFrameCounter;
    bool rewindEnabled; /**< When enabled, will capture serialized frames to allow rewinding. */
    bool rewindHasReference;
    bool rewindActive; /**< true only during a backward step's re-run (mutes audio, neutralizes input) */

    // Input
    SDL_Gamepad* gamepads[SDL_LIBRETRO_MAX_USERS];
    unsigned gamepadCount;

    SDL_LibretroCoreData core; /**< The loaded core state. */
    unsigned coreGeneration; /**< Bumped each time the core unloads or replaces its option set, freeing its options, descriptors, or other core-owned strings, so anything borrowing them can tell even a reload of the same core apart. */

    // Configuration
    char* iniFile;
    SDL_ini* ini;

    // Core Library
    SDL_Libretro_CoreInfo* coreLibrary; /**< The list of cores that were discovered in the "cores" directory, sorted by case-insensitive core name, then path. Lookups take the first match in sorted order. */
    unsigned coreLibraryCount; /**< The number of core libraries represented in coreLibrary. */

    void* userData; /**< Generic data available to the implementation. */

#if defined(SDL_LIBRETRO_ENABLE_PHYSFS) && !defined(SDL_LIBRETRO_DISABLE_PHYSFS)
    char physfsMountSource[SDL_LIBRETRO_MAX_PATH]; /**< The archive currently mounted at the mount point. */
#endif
};

/**
 * @internal
 * The context, from SDL_Libretro_Create() to SDL_Libretro_Destroy().
 *
 * libretro callbacks carry no userdata, and a process runs one core, so there
 * is only ever one context, which the callbacks reach through this.
 */
static SDL_Libretro* SDL_Libretro_active = NULL;

/*
 * @internal
 * Forward declarations of the implementation's static helpers, shared between
 * the implementation fragments included below. None of them are part of the
 * public API.
 */
static bool SDL_Libretro_InitVideo(SDL_Libretro* lr);
static void SDL_Libretro_CloseVideo(SDL_Libretro* lr);
static void SDL_Libretro_VideoRefresh(const void* data, unsigned width, unsigned height, size_t pitch);
static void SDL_Libretro_ReleaseSoftwareFramebuffer(SDL_Libretro* lr);

static void SDL_Libretro_AudioSample(int16_t left, int16_t right);
static size_t SDL_Libretro_AudioSampleBatch(const int16_t* data, size_t frames);
static void SDL_Libretro_FlushSingleSamples(SDL_Libretro* lr);
static void SDL_Libretro_UpdateDRC(SDL_Libretro* lr, float speed);
static unsigned SDL_Libretro_UpdateAudioThreshold(SDL_Libretro* lr);
static void SDL_Libretro_ReportAudioBufferStatus(SDL_Libretro* lr);

static bool SDL_Libretro_InitAudio(SDL_Libretro* lr);
static void SDL_Libretro_CloseAudio(SDL_Libretro* lr);
static void SDL_Libretro_InputPoll(void);
static int16_t SDL_Libretro_InputState(unsigned port, unsigned device, unsigned index, unsigned id);
static bool SDL_Libretro_RewindStep(SDL_Libretro* lr);
static void SDL_Libretro_OsdPush(SDL_Libretro* lr, const char* msg, double durationSec, unsigned priority, enum retro_message_type type, int8_t progress);
static void SDL_Libretro_OsdExpire(SDL_Libretro* lr);
static void SDL_Libretro_FreeMessages(SDL_Libretro* lr);
static bool SDL_Libretro_EnvironmentCallback(unsigned cmd, void* data);
static void SDL_Libretro_PushEvent(SDL_Libretro* lr, Uint32 type, void* data);
static bool SDL_Libretro_PushEnvEvent(SDL_Libretro* lr, unsigned cmd, void* data);
static void SDL_Libretro_ClearRewind(SDL_Libretro* lr);

static SDL_Scancode SDL_Libretro_RetroKeyToScancode(unsigned key);
static unsigned SDL_Libretro_ScancodeToRetroKey(SDL_Scancode scancode);
static uint16_t SDL_Libretro_KeymodToRetroMod(SDL_Keymod mod);
static SDL_GamepadButton SDL_Libretro_RetroJoypadToGamepadButton(const SDL_Libretro* lr, unsigned port, unsigned button);

// Sensors

static bool SDL_Libretro_SetSensorState(unsigned port, enum retro_sensor_action action, unsigned rate);
static float SDL_Libretro_GetSensorInput(unsigned port, unsigned id);
static void SDL_Libretro_CloseSensors(SDL_Libretro* lr);

// Microphone

static retro_microphone_t* SDL_Libretro_MicOpen(const retro_microphone_params_t* params);
static void SDL_Libretro_MicClose(retro_microphone_t* microphone);
static bool SDL_Libretro_MicGetParams(const retro_microphone_t* microphone, retro_microphone_params_t* params);
static bool SDL_Libretro_MicSetState(retro_microphone_t* microphone, bool state);
static bool SDL_Libretro_MicGetState(const retro_microphone_t* microphone);
static int SDL_Libretro_MicRead(retro_microphone_t* microphone, int16_t* samples, size_t num_samples);
static void SDL_Libretro_CloseMicrophone(SDL_Libretro* lr);

// Rewind

#ifdef SDL_LIBRETRO_ENABLE_REWIND_DELTA
static size_t SDL_Libretro_RewindEncodeDelta(const unsigned char* cur, const unsigned char* ref, size_t len, unsigned char* out, size_t outCap);
static bool SDL_Libretro_RewindDecodeDelta(const unsigned char* delta, size_t deltaLen, unsigned char* state, size_t stateLen);
#endif
static void SDL_Libretro_RewindCapture(SDL_Libretro* lr);
static bool SDL_Libretro_RewindStepState(SDL_Libretro* lr);
static void SDL_Libretro_RewindFreeEntry(SDL_Libretro* lr, SDL_LibretroRewindDelta* entry);
static void SDL_Libretro_RewindEvictToBudget(SDL_Libretro* lr);
static void SDL_Libretro_RewindFree(SDL_Libretro* lr);

static bool SDL_Libretro_ExtensionInList(const char* ext, const char* pipeList);

static void SDL_Libretro_InitCoreOption(SDL_Libretro* lr, const char* key, const char* defaultValue, const char* desc, const struct retro_core_option_value* values, unsigned valuesMax, const char* info, const char* categoryKey);
static void SDL_Libretro_InitCoreOptionCategory(SDL_Libretro* lr, const char* key, const char* desc, const char* info);
static void SDL_Libretro_FreeCoreOptions(SDL_Libretro* lr);

static void SDL_Libretro_FreeMemoryMap(SDL_Libretro* lr);
static void SDL_Libretro_FreeContentInfoOverrides(SDL_Libretro* lr);
static void SDL_Libretro_FreeSubsystems(SDL_Libretro* lr);
static void SDL_Libretro_FreeInputDescriptors(SDL_Libretro* lr);
static void SDL_Libretro_FreeControllerInfo(SDL_Libretro* lr);
static const struct retro_subsystem_info* SDL_Libretro_GetSubsystemById(const SDL_Libretro* lr, unsigned subsystemId);
static const struct retro_subsystem_info* SDL_Libretro_GetSubsystemByName(const SDL_Libretro* lr, const char* name);

// Content

static bool SDL_Libretro_GetPrefDirectory(char* dst, size_t dstSize);
static void SDL_Libretro_FreeDiskImages(SDL_Libretro* lr);
static const char* SDL_Libretro_GetBaseName(const char* path);
static const char* SDL_Libretro_GetExtension(const char* path);
static bool SDL_Libretro_ContentNeedsFullpath(const SDL_Libretro* lr, const char* ext);
static bool SDL_Libretro_SpillToTempFile(SDL_Libretro* lr, SDL_IOStream* src, const char* path, bool closeio, char* tempPath, size_t tempPathSize);
static bool SDL_Libretro_GetTempDirectory(SDL_Libretro* lr, char* dir, size_t dirSize);
static void SDL_Libretro_RemoveTree(const char* path);

// Directory

static void SDL_Libretro_FreeCoreLibrary(SDL_Libretro* lr);

// Config

static bool SDL_Libretro_LoadCoreConfig(SDL_Libretro* lr);
static bool SDL_Libretro_SaveCoreConfig(SDL_Libretro* lr);
static const char* SDL_Libretro_GetSavedCoreOption(const SDL_Libretro* lr, const char* key);
static bool SDL_Libretro_CloseConfig(SDL_Libretro* lr);

// PhysFS

static void SDL_Libretro_PhysFS_ClearMount(SDL_Libretro* lr);

/**
 * Sets the error to the formatted message, followed by ": " and the error that was set before it.
 *
 * Passing SDL_GetError() straight to SDL_SetError() loses the cause, as the
 * message is formatted into the same buffer SDL_GetError() points at.
 *
 * @returns false, like SDL_SetError().
 */
static bool SDL_Libretro_SetErrorWithCause(SDL_PRINTF_FORMAT_STRING const char* fmt, ...) SDL_PRINTF_VARARG_FUNC(1);
static bool SDL_Libretro_SetErrorWithCause(SDL_PRINTF_FORMAT_STRING const char* fmt, ...) {
    char cause[256];
    char* message = NULL;
    SDL_strlcpy(cause, SDL_GetError(), sizeof(cause));
    va_list ap;
    va_start(ap, fmt);
    if (SDL_vasprintf(&message, fmt, ap) < 0) message = NULL;
    va_end(ap);
    SDL_SetError("%s: %s", message ? message : fmt, cause);
    SDL_free(message);
    return false;
}

/**
 * The clock that paces SDL_Libretro_Update() and the frame-time callback, in nanoseconds.
 *
 * Define before including the implementation to substitute a custom clock, e.g. a fake one in tests.
 */
#ifndef SDL_LIBRETRO_GET_TICKS_NS
#define SDL_LIBRETRO_GET_TICKS_NS() SDL_GetTicksNS()
#endif

/**
 * @internal
 * The fastest speed the core runs at, forward or in rewind.
 */
#define SDL_LIBRETRO_MAX_SPEED 100.0f

// Implementation fragments are included in dependency order.
// clang-format off
#include "SDL_libretro_video.h"
#include "SDL_libretro_audio.h"
#include "SDL_libretro_input.h"
#include "SDL_libretro_options.h"
#include "SDL_libretro_serialize.h"
#include "SDL_libretro_vfs.h"
#include "SDL_libretro_messages.h"
#include "SDL_libretro_env.h"
#include "SDL_libretro_core.h"
#include "SDL_libretro_config.h"
#include "SDL_libretro_physfs.h"
#include "SDL_libretro_menu.h"
// clang-format on

#endif /* SDL_LIBRETRO_IMPLEMENTATION_ONCE */
#endif /* SDL_LIBRETRO_IMPLEMENTATION */
