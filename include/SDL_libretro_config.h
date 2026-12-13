/**
 * SDL_libretro config saving/loading.
 *
 * @file SDL_libretro_config.h
 */

#if defined(SDL_LIBRETRO_IMPLEMENTATION) && !defined(SDL_LIBRETRO_CONFIG_IMPL_ONCE)
#define SDL_LIBRETRO_CONFIG_IMPL_ONCE

/**
 * Cleans up a core name to be used as an .ini section name.
 */
static void SDL_Libretro_SanitizeSectionName(char* dst, size_t dstSize, const char* name) {
    // Replace [], new lines, and spaces with _.
    // This will make `Genesis Plus GX` match with `genesis_plus_gx`
    SDL_strlcpy(dst, name, dstSize);
    for (char* p = dst; *p; ++p) {
        if (*p == '[' || *p == ']' || *p == '\n' || *p == '\r' || *p == ' ') {
            *p = '_';
        }
    }
}

/**
 * Reads a top-level integer setting, when it's saved and within the given range.
 *
 * An out of range value is ignored with a warning, rather than being wrapped
 * or truncated by a cast into something the user never asked for.
 */
static bool SDL_Libretro_GetConfigInt(const SDL_ini* ini, const char* key, Sint64 min, Sint64 max, Sint64 current, Sint64* value) {
    if (!INI_HasValue(ini, NULL, key)) return false;
    Sint64 saved = INI_GetInt(ini, NULL, key, current);
    if (saved < min || saved > max) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Ignoring config '%s = %s': out of range", key, INI_GetString(ini, NULL, key, ""));
        return false;
    }
    *value = saved;
    return true;
}

/**
 * Initializes the config system based on the given file.
 *
 * Will load the configuration from the file, and save it when a game unloads, when destroying the instance, or with SDL_Libretro_SaveConfig().
 * A missing file is not an error: it starts out empty and is created on save.
 * A file that exists but can't be read or parsed is left untouched, and no
 * config is set up, so it isn't overwritten with defaults.
 * Any previously initialized config is discarded without being saved.
 *
 * Settings that are out of range, or not a number, are ignored with a warning
 * and keep their current value. An input binding or directory saved with an
 * empty value is loaded as unbound or unset.
 *
 * The saved options of a core are applied when it loads. When a core is
 * already loaded, its saved options are applied right away, replacing its
 * current option values.
 *
 * @param lr the libretro context.
 * @param file the path of the .ini file to load from and save to. The string is copied.
 * @returns true when the config was set up, false when lr or file is NULL, the existing file can't be loaded, or on allocation failure.
 *
 * @see SDL_Libretro_InitConfig()
 * @see SDL_Libretro_SaveConfig()
 */
bool SDL_Libretro_InitConfigFile(SDL_Libretro* lr, const char* file) {
    if (!lr || !file) return false;

    // Clear our any existing config.
    SDL_free(lr->iniFile);
    lr->iniFile = NULL;
    INI_Destroy(lr->ini);
    lr->ini = NULL;

    // Load the file. Only a missing file starts out empty: saving over one
    // that failed to load would replace everything in it with defaults.
    SDL_ini* ini = INI_Load(file);
    if (!ini) {
        if (SDL_GetPathInfo(file, NULL)) {
            SDL_Libretro_SetErrorWithCause("[SDL_Libretro] Failed to load config '%s', leaving it untouched", file);
            SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "%s", SDL_GetError());
            return false;
        }
        ini = INI_Create();
        if (!ini) return false;
    }

    // Capture the ini file path.
    lr->iniFile = SDL_strdup(file);
    if (!lr->iniFile) {
        INI_Destroy(ini);
        return false;
    }
    lr->ini = ini;

    // Get all the configs. Numbers are range checked before they're cast for their setter.
    Sint64 number = 0;
    if (INI_HasValue(ini, NULL, "volume")) {
        float volume = INI_GetFloat(ini, NULL, "volume", SDL_Libretro_GetVolume(lr));
        if (SDL_isnanf(volume) || SDL_isinff(volume)) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Ignoring config 'volume = %s': not a finite number", INI_GetString(ini, NULL, "volume", ""));
        }
        else {
            SDL_Libretro_SetVolume(lr, volume);
        }
    }
    // An empty username or directory is a saved setting too, so only a missing key keeps the current one.
    if (INI_HasKey(ini, NULL, "username"))
        SDL_Libretro_SetUsername(lr, INI_GetString(ini, NULL, "username", ""));
    if (SDL_Libretro_GetConfigInt(ini, "audiolatency", 0, SDL_MAX_UINT32, (Sint64)SDL_Libretro_GetAudioLatency(lr), &number))
        SDL_Libretro_SetAudioLatency(lr, (unsigned)number);
    if (SDL_Libretro_GetConfigInt(ini, "fitmode", SDL_LIBRETRO_FIT_FIRST, SDL_LIBRETRO_FIT_COUNT - 1, (Sint64)SDL_Libretro_GetFitMode(lr), &number))
        SDL_Libretro_SetFitMode(lr, (SDL_LibretroFitMode)number);
    if (SDL_Libretro_GetConfigInt(ini, "scalemode", SDL_MIN_SINT32, SDL_MAX_SINT32, (Sint64)SDL_Libretro_GetScaleMode(lr), &number)) {
        // The setter knows which scale modes this SDL has.
        if (!SDL_Libretro_SetScaleMode(lr, (SDL_ScaleMode)number)) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Ignoring config 'scalemode = %s': not a scale mode", INI_GetString(ini, NULL, "scalemode", ""));
        }
    }
    if (INI_HasKey(ini, NULL, "savedirectory"))
        SDL_Libretro_SetSaveDirectory(lr, INI_GetString(ini, NULL, "savedirectory", ""));
    if (INI_HasKey(ini, NULL, "systemdirectory"))
        SDL_Libretro_SetSystemDirectory(lr, INI_GetString(ini, NULL, "systemdirectory", ""));
    if (INI_HasValue(ini, NULL, "coredirectory"))
        SDL_Libretro_SetCoreDirectory(lr, INI_GetString(ini, NULL, "coredirectory", SDL_Libretro_GetCoreDirectory(lr)));
    if (INI_HasValue(ini, NULL, "coreassetsdirectory"))
        SDL_Libretro_SetCoreAssetsDirectory(lr, INI_GetString(ini, NULL, "coreassetsdirectory", SDL_Libretro_GetCoreAssetsDirectory(lr)));
    if (INI_HasValue(ini, NULL, "rewindenabled") || INI_HasValue(ini, NULL, "rewindframes") || INI_HasValue(ini, NULL, "rewindinterval")) {
        // Keep the current snapshot count and capture interval unless saved; 0 means the default.
        bool enabled = INI_GetBoolean(ini, NULL, "rewindenabled", SDL_Libretro_GetRewindEnabled(lr));
        Sint64 frames = INI_GetInt(ini, NULL, "rewindframes", (Sint64)lr->rewindCapacity);
        Sint64 interval = INI_GetInt(ini, NULL, "rewindinterval", (Sint64)lr->rewindCaptureInterval);
        unsigned bufferFrames = (frames > 0 && frames <= SDL_MAX_UINT32) ? (unsigned)frames : 0;
        unsigned captureInterval = (interval > 0 && interval <= SDL_MAX_UINT32) ? (unsigned)interval : 0;
        SDL_Libretro_SetRewindEnabled(lr, enabled, bufferFrames, captureInterval);
        if (!enabled) {
            // Disabling frees the buffers without storing the settings, so keep them for re-enabling later.
            lr->rewindCapacity = bufferFrames;
            lr->rewindCaptureInterval = captureInterval;
        }
    }
    // The limit has to fit in a size_t, which is narrower than the saved number on 32-bit.
    Sint64 maxBytes = (Uint64)SDL_SIZE_MAX < (Uint64)SDL_MAX_SINT64 ? (Sint64)SDL_SIZE_MAX : SDL_MAX_SINT64;
    if (SDL_Libretro_GetConfigInt(ini, "rewindmemorylimit", 0, maxBytes, (Sint64)SDL_Libretro_GetRewindMemoryLimit(lr), &number))
        SDL_Libretro_SetRewindMemoryLimit(lr, (size_t)number);
    if (INI_HasValue(ini, NULL, "sramautosaveinterval")) {
        Sint64 seconds = INI_GetInt(ini, NULL, "sramautosaveinterval", (Sint64)SDL_Libretro_GetSRAMAutoSaveInterval(lr));
        SDL_Libretro_SetSRAMAutoSaveInterval(lr, (seconds > 0 && seconds <= SDL_MAX_UINT32) ? (unsigned)seconds : 0);
    }
    if (SDL_Libretro_GetConfigInt(ini, "mouseport", 0, SDL_LIBRETRO_MAX_USERS - 1, (Sint64)SDL_Libretro_GetMousePort(lr), &number))
        SDL_Libretro_SetMousePort(lr, (unsigned)number);
    if (INI_HasValue(ini, NULL, "language")) {
        // -1 (or anything out of range) detects it from the system locale.
        Sint64 language = INI_GetInt(ini, NULL, "language", (Sint64)lr->language);
        SDL_Libretro_SetLanguage(lr, (language >= 0 && language < RETRO_LANGUAGE_LAST) ? (int)language : -1);
    }
    if (INI_HasKey(ini, NULL, "filebrowserdirectory"))
        SDL_strlcpy(lr->fileBrowserStartDirectory, INI_GetString(ini, NULL, "filebrowserdirectory", ""), sizeof(lr->fileBrowserStartDirectory));

    // Player 1 keyboard bindings, stored as SDL scancode names. An unbound
    // button is saved with an empty value, which isn't the same as a missing
    // key: that one keeps the current binding.
    for (int button = 0; button < SDL_LIBRETRO_MAX_JOYPAD_BUTTONS; button++) {
        if (!INI_HasKey(ini, "keyboard", SDL_Libretro_JoypadButtonNames[button])) {
            continue;
        }
        const char* name = INI_GetString(ini, "keyboard", SDL_Libretro_JoypadButtonNames[button], "");
        SDL_Scancode scancode = SDL_GetScancodeFromName(name);
        if (scancode != SDL_SCANCODE_UNKNOWN || name[0] == '\0') {
            SDL_Libretro_SetKeyboardMapping(lr, button, scancode);
        }
    }

    // Per-port gamepad bindings ([gamepad1]..[gamepadN]), stored as SDL
    // gamepad button names, with the analog-to-digital stick by mode name.
    // As with the keyboard, an empty value is an unbound button.
    for (unsigned port = 0; port < SDL_LIBRETRO_MAX_USERS; port++) {
        char section[16];
        SDL_snprintf(section, sizeof(section), "gamepad%u", port + 1);
        for (int button = 0; button < SDL_LIBRETRO_MAX_JOYPAD_BUTTONS; button++) {
            if (!INI_HasKey(ini, section, SDL_Libretro_JoypadButtonNames[button])) {
                continue;
            }
            const char* name = INI_GetString(ini, section, SDL_Libretro_JoypadButtonNames[button], "");
            if (name[0] == '\0') {
                SDL_Libretro_SetGamepadMapping(lr, port, button, SDL_GAMEPAD_BUTTON_INVALID);
                continue;
            }
            SDL_GamepadButton pad = SDL_GetGamepadButtonFromString(name);
            if (pad != SDL_GAMEPAD_BUTTON_INVALID) {
                SDL_Libretro_SetGamepadMapping(lr, port, button, pad);
            }
        }

        const char* analog = INI_GetString(ini, section, "AnalogToDigital", NULL);
        if (analog != NULL) {
            for (int mode = 0; mode < SDL_LIBRETRO_ANALOG_TO_DIGITAL_COUNT; mode++) {
                if (SDL_strcasecmp(analog, SDL_Libretro_AnalogToDigitalNames[mode]) == 0) {
                    SDL_Libretro_SetAnalogToDigital(lr, port, (SDL_LibretroAnalogToDigital)mode);
                }
            }
        }
    }

    // A core loaded before the config gets its saved options now. Without
    // this it would keep its defaults, and the next save would write those
    // over the saved ones.
    if (SDL_Libretro_IsCoreReady(lr)) {
        SDL_Libretro_LoadCoreConfig(lr);
    }

    return true;
}

/**
 * Sets up the config file to be the default path, accoring to the organization and app name.
 *
 * The file is "<app>.cfg" inside SDL_GetPrefPath(org, app). Any previously
 * initialized config is discarded without being saved.
 *
 * @param lr the libretro context.
 * @param org the organization name, or NULL/empty for "SDL_libretro".
 * @param app the application name, or NULL/empty for "SDL_libretro".
 * @returns true when the config was set up, false when lr is NULL, no pref path is available, or SDL_Libretro_InitConfigFile() fails.
 *
 * @see SDL_Libretro_InitConfigFile()
 * @see SDL_GetPrefPath()
 * @see https://wiki.libsdl.org/SDL3/SDL_GetPrefPath
 */
bool SDL_Libretro_InitConfig(SDL_Libretro* lr, const char* org, const char* app) {
    if (!lr) return false;
    if (!org || org[0] == '\0') org = "SDL_libretro";
    if (!app || app[0] == '\0') app = "SDL_libretro";
    char* prefPath = SDL_GetPrefPath(org, app);
    if (!prefPath) return false;
    char path[SDL_LIBRETRO_MAX_PATH];
    SDL_snprintf(path, sizeof(path), "%s%s.cfg", prefPath, app);
    SDL_free(prefPath);
    return SDL_Libretro_InitConfigFile(lr, path);
}

/**
 * Callback to set the given config option as a core option.
 */
static void SDL_Libretro_SetCoreConfigOption(void* userdata, const SDL_ini* ini, const char* section, const char* key, const char* value) {
    (void)ini;
    (void)section;
    SDL_Libretro_SetOptionValue((SDL_Libretro*)userdata, key, value);
}

/**
 * Loads the core options from the config, if it exists.
 */
static bool SDL_Libretro_LoadCoreConfig(SDL_Libretro* lr) {
    if (!lr || !lr->ini || !SDL_Libretro_IsCoreReady(lr)) return false;

    // Set the library name as the section name.
    char section[128];
    SDL_Libretro_SanitizeSectionName(section, sizeof(section), lr->core.libraryName);

    // Ensure there's a valid section name to enumerate.
    if (section[0] == '\0') {
        return false;
    }
    INI_EnumerateKeys(lr->ini, section, &SDL_Libretro_SetCoreConfigOption, (void*)lr);
    return true;
}

/**
 * Get the saved config value for a core option, or NULL if there isn't one.
 *
 * Lets options registered after SDL_Libretro_LoadCoreConfig() ran, such as in retro_init() or retro_load_game(), pick up their saved value.
 */
static const char* SDL_Libretro_GetSavedCoreOption(const SDL_Libretro* lr, const char* key) {
    if (!lr || !lr->ini || !key || lr->core.libraryName[0] == '\0') return NULL;
    char section[128];
    SDL_Libretro_SanitizeSectionName(section, sizeof(section), lr->core.libraryName);
    if (section[0] == '\0') return NULL;
    return INI_GetString(lr->ini, section, key, NULL);
}

/**
 * Set the core options directly into the config.
 */
static bool SDL_Libretro_SaveCoreConfig(SDL_Libretro* lr) {
    if (!SDL_Libretro_IsCoreReady(lr) || !lr->ini) return false;
    char section[128];
    SDL_Libretro_SanitizeSectionName(section, sizeof(section), lr->core.libraryName);
    if (section[0] == '\0') {
        return false;
    }
    int count = SDL_Libretro_GetOptionCount(lr);
    for (int i = 0; i < count; i++) {
        const SDL_LibretroOption* option = SDL_Libretro_GetOptionByIndex(lr, i);
        if (!option) continue;
        const char* val = option->value ? option->value : option->defaultValue;
        // Save the value in the config even if it matches the default.
        if (!INI_SetString(lr->ini, section, option->key, val)) {
            SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Core option '%s' can't be saved to the config: %s", option->key, SDL_GetError());
        }
    }
    return true;
}

/**
 * Writes the config to the file set up with SDL_Libretro_InitConfigFile().
 *
 * Writes the frontend settings (volume, directories, input bindings, and so
 * on) along with the loaded core's current options. The config is also
 * saved when a game unloads and when the context is destroyed; call this to
 * persist settings sooner, e.g. when the app goes to the background, since a
 * crash or a killed mobile or web app never reaches those. Safe to call
 * repeatedly.
 *
 * @param lr the libretro context.
 * @returns true when the file was written, false when lr is NULL, no config file was initialized, or writing fails.
 *
 * @see SDL_Libretro_InitConfigFile()
 */
bool SDL_Libretro_SaveConfig(SDL_Libretro* lr) {
    if (!lr || !lr->ini || !lr->iniFile) return false;

    // Save the core options if needed.
    SDL_Libretro_SaveCoreConfig(lr);

    INI_SetFloat(lr->ini, NULL, "volume", SDL_Libretro_GetVolume(lr));
    INI_SetString(lr->ini, NULL, "username", SDL_Libretro_GetUsername(lr));
    INI_SetInt(lr->ini, NULL, "audiolatency", (Sint64)SDL_Libretro_GetAudioLatency(lr));
    INI_SetInt(lr->ini, NULL, "fitmode", (Sint64)SDL_Libretro_GetFitMode(lr));
    INI_SetInt(lr->ini, NULL, "scalemode", (Sint64)SDL_Libretro_GetScaleMode(lr));
    INI_SetString(lr->ini, NULL, "savedirectory", SDL_Libretro_GetSaveDirectory(lr));
    INI_SetString(lr->ini, NULL, "systemdirectory", SDL_Libretro_GetSystemDirectory(lr));
    INI_SetString(lr->ini, NULL, "coredirectory", SDL_Libretro_GetCoreDirectory(lr));
    INI_SetString(lr->ini, NULL, "coreassetsdirectory", SDL_Libretro_GetCoreAssetsDirectory(lr));
    INI_SetBoolean(lr->ini, NULL, "rewindenabled", SDL_Libretro_GetRewindEnabled(lr));
    INI_SetInt(lr->ini, NULL, "rewindframes", (Sint64)lr->rewindCapacity);
    INI_SetInt(lr->ini, NULL, "rewindinterval", (Sint64)lr->rewindCaptureInterval);
    INI_SetInt(lr->ini, NULL, "rewindmemorylimit", (Sint64)SDL_Libretro_GetRewindMemoryLimit(lr));
    INI_SetInt(lr->ini, NULL, "sramautosaveinterval", (Sint64)SDL_Libretro_GetSRAMAutoSaveInterval(lr));
    INI_SetInt(lr->ini, NULL, "mouseport", (Sint64)SDL_Libretro_GetMousePort(lr));
    // The raw override, so -1 keeps following the system locale.
    INI_SetInt(lr->ini, NULL, "language", (Sint64)lr->language);
    INI_SetString(lr->ini, NULL, "filebrowserdirectory", lr->fileBrowserStartDirectory);

    for (int button = 0; button < SDL_LIBRETRO_MAX_JOYPAD_BUTTONS; button++) {
        INI_SetString(lr->ini, "keyboard", SDL_Libretro_JoypadButtonNames[button], SDL_GetScancodeName(lr->keyboardPlayer1[button]));
    }

    // Per-port gamepad bindings ([gamepad1]..[gamepadN]).
    for (unsigned port = 0; port < SDL_LIBRETRO_MAX_USERS; port++) {
        char section[16];
        SDL_snprintf(section, sizeof(section), "gamepad%u", port + 1);
        for (int button = 0; button < SDL_LIBRETRO_MAX_JOYPAD_BUTTONS; button++) {
            const char* padName = SDL_GetGamepadStringForButton(lr->gamepadButtons[port][button]);
            INI_SetString(lr->ini, section, SDL_Libretro_JoypadButtonNames[button], padName != NULL ? padName : "");
        }
        INI_SetString(lr->ini, section, "AnalogToDigital", SDL_Libretro_AnalogToDigitalNames[lr->analogToDigital[port]]);
    }

    // Write through a temporary file, so a failed save can't truncate the config.
    char tempPath[SDL_LIBRETRO_MAX_PATH];
    SDL_IOStream* io = SDL_Libretro_OpenSaveFile(lr->iniFile, tempPath, sizeof(tempPath));
    if (!io) return false;
    return SDL_Libretro_CommitSaveFile(io, INI_Save_IO(lr->ini, io, false), tempPath, lr->iniFile);
}

/**
 * Called when closing the instance to save the config and close.
 */
static bool SDL_Libretro_CloseConfig(SDL_Libretro* lr) {
    if (!lr) return false;
    bool ok = SDL_Libretro_SaveConfig(lr);
    SDL_free(lr->iniFile);
    lr->iniFile = NULL;
    INI_Destroy(lr->ini);
    lr->ini = NULL;
    return ok;
}

#endif
