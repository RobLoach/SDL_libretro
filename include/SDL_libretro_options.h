/**
 * SDL_libretro - core options management
 * @file SDL_libretro_options.h
 */

#if defined(SDL_LIBRETRO_IMPLEMENTATION) && !defined(SDL_LIBRETRO_OPTIONS_IMPL_ONCE)
#define SDL_LIBRETRO_OPTIONS_IMPL_ONCE

/**
 * Reports SDL_EVENT_LIBRETRO_OPTIONS_CHANGED. At most one such event sits in
 * the queue at a time, so change bursts (option registration, a config load)
 * coalesce.
 *
 * @internal
 */
static void SDL_Libretro_PushOptionsChanged(SDL_Libretro* lr) {
    if (!SDL_HasEvent(SDL_EVENT_LIBRETRO_OPTIONS_CHANGED)) {
        SDL_Libretro_PushEvent(lr, SDL_EVENT_LIBRETRO_OPTIONS_CHANGED, NULL);
    }
}

/**
 * Flags a change only the application needs to see (visibility, text) for
 * SDL_Libretro_AreOptionsDirty(), and reports it. GET_VARIABLE_UPDATE is left
 * alone, since no value changed.
 *
 * @internal
 */
static void SDL_Libretro_MarkOptionsChanged(SDL_Libretro* lr) {
    lr->core.optionsDirtyApp = true;
    SDL_Libretro_PushOptionsChanged(lr);
}

/**
 * Flags an option value change for both the core (GET_VARIABLE_UPDATE) and
 * the application (SDL_Libretro_AreOptionsDirty()), and reports it.
 *
 * @internal
 */
static void SDL_Libretro_MarkOptionsDirty(SDL_Libretro* lr) {
    lr->core.optionsDirtyCore = true;
    SDL_Libretro_MarkOptionsChanged(lr);
}

static char* SDL_Libretro_Strdup(const char* s) {
    if (!s) return SDL_strdup("");
    return SDL_strdup(s);
}

/**
 * @internal
 * Whether the value is one the option declared. Options with no declared values accept anything.
 */
static bool SDL_Libretro_IsOptionValueValid(const SDL_LibretroOption* opt, const char* value) {
    if (!opt || !value) return false;
    if (opt->valuesCount == 0) return true;
    for (unsigned v = 0; v < opt->valuesCount; v++) {
        if (opt->values[v].value && SDL_strcmp(opt->values[v].value, value) == 0) {
            return true;
        }
    }
    return false;
}

/**
 * @internal
 * Free an option's declared values.
 */
static void SDL_Libretro_FreeOptionValues(SDL_LibretroOptionValue* values, unsigned count) {
    if (!values) return;
    for (unsigned v = 0; v < count; v++) {
        SDL_free((void*)values[v].value);
        SDL_free((void*)values[v].label);
    }
    SDL_free(values);
}

/**
 * @internal
 * Deep-copy the core's value list into an owned array.
 *
 * @param values the values, ending at a NULL value or after `valuesMax` entries.
 * @param valuesMax the size of a fixed-size `values` array, which needn't have a
 *                  NULL entry when every slot is used (RETRO_NUM_CORE_OPTION_VALUES_MAX).
 * @returns false when out of memory.
 */
static bool SDL_Libretro_CopyOptionValues(const struct retro_core_option_value* values, unsigned valuesMax, SDL_LibretroOptionValue** outValues, unsigned* outCount) {
    *outValues = NULL;
    *outCount = 0;
    if (!values) return true;

    // Count how many values there are available for the option.
    unsigned count = 0;
    while (count < valuesMax && values[count].value) count++;
    if (count == 0) return true;

    SDL_LibretroOptionValue* copy = (SDL_LibretroOptionValue*)SDL_calloc(count, sizeof(SDL_LibretroOptionValue));
    if (!copy) return false;
    for (unsigned v = 0; v < count; v++) {
        copy[v].value = SDL_strdup(values[v].value);
        copy[v].label = values[v].label ? SDL_strdup(values[v].label) : NULL;
        if (!copy[v].value || (values[v].label && !copy[v].label)) {
            SDL_Libretro_FreeOptionValues(copy, v + 1);
            return false;
        }
    }
    *outValues = copy;
    *outCount = count;
    return true;
}

static void SDL_Libretro_InitCoreOption(SDL_Libretro* lr, const char* key, const char* defaultValue, const char* desc, const struct retro_core_option_value* values, unsigned valuesMax, const char* info, const char* categoryKey) {
    if (!lr || !key) return;

    SDL_LibretroOption* slot = (SDL_LibretroOption*)SDL_Libretro_GetOption(lr, key);
    bool reregistered = slot != NULL;

    // Grow array if needed
    if (!reregistered && lr->core.optionCount >= lr->core.optionCapacity) {
        unsigned newCap = lr->core.optionCapacity ? lr->core.optionCapacity * 2 : 16;
        SDL_LibretroOption* newOpts = (SDL_LibretroOption*)SDL_realloc(lr->core.options, newCap * sizeof(SDL_LibretroOption));
        if (!newOpts) return;
        lr->core.options = newOpts;
        lr->core.optionCapacity = newCap;
    }

    // Copy everything up front, so running out of memory leaves any existing
    // option untouched. Strings are deep-copied and owned by the context.
    SDL_LibretroOption copy = {0};
    copy.key = reregistered ? NULL : SDL_Libretro_Strdup(key);
    copy.defaultValue = SDL_Libretro_Strdup(defaultValue);
    copy.desc = SDL_Libretro_Strdup(desc);
    copy.info = SDL_Libretro_Strdup(info);
    copy.category = SDL_Libretro_Strdup(categoryKey);
    bool ok = (reregistered || copy.key) && copy.defaultValue && copy.desc && copy.info && copy.category;
    ok = ok && SDL_Libretro_CopyOptionValues(values, valuesMax, &copy.values, &copy.valuesCount);
    copy.valuesCapacity = copy.valuesCount;

    // A missing default, or one that isn't a declared value, falls back to the
    // first value, so the option never holds a value the core didn't declare.
    if (ok && copy.valuesCount > 0 && !SDL_Libretro_IsOptionValueValid(&copy, copy.defaultValue)) {
        SDL_free((void*)copy.defaultValue);
        copy.defaultValue = SDL_strdup(copy.values[0].value);
        ok = copy.defaultValue != NULL;
    }

    // Pick the value: a re-registered option keeps its current value while
    // it's still valid. Otherwise use the saved value, since cores may register
    // options after the saved core config was loaded (in retro_init() or
    // retro_load_game()), falling back to the default.
    const char* current = reregistered ? slot->value : NULL;
    bool keepCurrent = current && SDL_Libretro_IsOptionValueValid(&copy, current);
    if (ok && !keepCurrent) {
        const char* saved = SDL_Libretro_GetSavedCoreOption(lr, key);
        copy.value = SDL_strdup((saved && SDL_Libretro_IsOptionValueValid(&copy, saved)) ? saved : copy.defaultValue);
        ok = copy.value != NULL;
    }

    if (!ok) {
        SDL_free((void*)copy.key);
        SDL_free((void*)copy.value);
        SDL_free((void*)copy.defaultValue);
        SDL_free((void*)copy.desc);
        SDL_free((void*)copy.info);
        SDL_free((void*)copy.category);
        SDL_Libretro_FreeOptionValues(copy.values, copy.valuesCount);
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Out of memory registering option '%s'", key);
        return;
    }

    if (!reregistered) {
        // The core hasn't read a new option yet, so it isn't flagged as updated.
        // Nor are the saved values SDL_Libretro_LoadCore() applies before the
        // core has read any variable.
        copy.visible = true;
        lr->core.options[lr->core.optionCount++] = copy;
        SDL_Libretro_PushOptionsChanged(lr);
        return;
    }

    // Re-registration: the core may have changed the values, default, or text.
    SDL_free((void*)slot->defaultValue);
    SDL_free((void*)slot->desc);
    SDL_free((void*)slot->info);
    SDL_free((void*)slot->category);
    SDL_Libretro_FreeOptionValues(slot->values, slot->valuesCount);
    slot->defaultValue = copy.defaultValue;
    slot->desc = copy.desc;
    slot->info = copy.info;
    slot->category = copy.category;
    slot->values = copy.values;
    slot->valuesCount = copy.valuesCount;
    slot->valuesCapacity = copy.valuesCapacity;
    if (!keepCurrent) {
        SDL_free((void*)slot->value);
        slot->value = copy.value;
        lr->core.optionsDirtyCore = true;
    }
    SDL_Libretro_MarkOptionsChanged(lr);
}

static void SDL_Libretro_InitCoreOptionCategory(SDL_Libretro* lr, const char* key, const char* desc, const char* info) {
    if (!lr || !key || key[0] == '\0') return;

    // Re-registration: the core may have changed the text.
    for (unsigned i = 0; i < lr->core.optionCategoriesCount; i++) {
        SDL_LibretroCategory* existing = &lr->core.optionCategories[i];
        if (existing->key && SDL_strcmp(existing->key, key) == 0) {
            // Copy first, so running out of memory leaves the category untouched.
            char* newDesc = SDL_Libretro_Strdup(desc);
            char* newInfo = SDL_Libretro_Strdup(info);
            if (!newDesc || !newInfo) {
                SDL_free(newDesc);
                SDL_free(newInfo);
                SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Out of memory registering option category '%s'", key);
                return;
            }
            SDL_free((void*)existing->desc);
            SDL_free((void*)existing->info);
            existing->desc = newDesc;
            existing->info = newInfo;
            SDL_Libretro_MarkOptionsChanged(lr);
            return;
        }
    }

    // Grow array if needed
    if (lr->core.optionCategoriesCount >= lr->core.optionCategoriesCapacity) {
        unsigned newCap = lr->core.optionCategoriesCapacity ? lr->core.optionCategoriesCapacity * 2 : 8;
        SDL_LibretroCategory* newCats = (SDL_LibretroCategory*)SDL_realloc(lr->core.optionCategories, newCap * sizeof(SDL_LibretroCategory));
        if (!newCats) return;
        lr->core.optionCategories = newCats;
        lr->core.optionCategoriesCapacity = newCap;
    }

    // Set the category; strings are deep-copied and owned by the context.
    SDL_LibretroCategory* cat = &lr->core.optionCategories[lr->core.optionCategoriesCount];
    cat->key = SDL_Libretro_Strdup(key);
    cat->desc = SDL_Libretro_Strdup(desc);
    cat->info = SDL_Libretro_Strdup(info);
    if (!cat->key || !cat->desc || !cat->info) {
        SDL_free((void*)cat->key);
        SDL_free((void*)cat->desc);
        SDL_free((void*)cat->info);
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION, "[SDL_Libretro] Out of memory registering option category '%s'", key);
        return;
    }

    lr->core.optionCategoriesCount++;
}

/**
 * @internal
 * Free an array of options, and everything they own.
 */
static void SDL_Libretro_FreeOptionArray(SDL_LibretroOption* options, unsigned count) {
    if (!options) return;
    for (unsigned i = 0; i < count; i++) {
        SDL_LibretroOption* opt = &options[i];
        SDL_free((void*)opt->key);
        SDL_free((void*)opt->value);
        SDL_free((void*)opt->defaultValue);
        SDL_free((void*)opt->desc);
        SDL_free((void*)opt->info);
        SDL_free((void*)opt->category);
        SDL_Libretro_FreeOptionValues(opt->values, opt->valuesCount);
    }
    SDL_free(options);
}

/**
 * @internal
 * Free the option categories.
 */
static void SDL_Libretro_FreeCoreOptionCategories(SDL_Libretro* lr) {
    if (lr->core.optionCategories) {
        for (unsigned i = 0; i < lr->core.optionCategoriesCount; i++) {
            SDL_free((void*)lr->core.optionCategories[i].key);
            SDL_free((void*)lr->core.optionCategories[i].desc);
            SDL_free((void*)lr->core.optionCategories[i].info);
        }
        SDL_free(lr->core.optionCategories);
        lr->core.optionCategories = NULL;
    }
    lr->core.optionCategoriesCount = 0;
    lr->core.optionCategoriesCapacity = 0;
}

static void SDL_Libretro_FreeCoreOptions(SDL_Libretro* lr) {
    if (!lr) return;
    SDL_Libretro_FreeOptionArray(lr->core.options, lr->core.optionCount);
    lr->core.options = NULL;
    lr->core.optionCount = 0;
    lr->core.optionCapacity = 0;
    SDL_Libretro_FreeCoreOptionCategories(lr);
}

/**
 * @internal
 * Start replacing the whole option set, as each SET_VARIABLES or
 * SET_CORE_OPTIONS* call declares every option the core has. The current
 * options are handed back for SDL_Libretro_EndCoreOptionSet(), and the
 * categories are dropped, so anything missing from the new set goes away.
 */
static void SDL_Libretro_BeginCoreOptionSet(SDL_Libretro* lr, SDL_LibretroOption** outOptions, unsigned* outCount) {
    *outOptions = lr->core.options;
    *outCount = lr->core.optionCount;
    lr->core.options = NULL;
    lr->core.optionCount = 0;
    lr->core.optionCapacity = 0;
    SDL_Libretro_FreeCoreOptionCategories(lr);
}

/**
 * @internal
 * Finish replacing the option set: options that remain keep their current
 * value (while it's still valid) and visibility, then the old set is freed.
 * Values for dropped options stay in the config, should the core bring them back.
 */
static void SDL_Libretro_EndCoreOptionSet(SDL_Libretro* lr, SDL_LibretroOption* oldOptions, unsigned oldCount) {
    for (unsigned i = 0; i < oldCount; i++) {
        SDL_LibretroOption* old = &oldOptions[i];
        SDL_LibretroOption* opt = (SDL_LibretroOption*)SDL_Libretro_GetOption(lr, old->key);
        if (!opt) continue;
        opt->visible = old->visible;
        if (!old->value || (opt->value && SDL_strcmp(opt->value, old->value) == 0)) continue;
        if (SDL_Libretro_IsOptionValueValid(opt, old->value)) {
            // Take the old value over, rather than copying it.
            SDL_free((void*)opt->value);
            opt->value = old->value;
            old->value = NULL;
        } else {
            // The core already read the old value, so it needs to see the new one.
            lr->core.optionsDirtyCore = true;
        }
    }
    SDL_Libretro_FreeOptionArray(oldOptions, oldCount);
    // The old option strings are gone, so anything borrowing them must rebuild.
    lr->coreGeneration++;
    SDL_Libretro_MarkOptionsChanged(lr);
}

/**
 * Get the number of core options that have been set.
 *
 * @param lr the libretro context.
 * @returns the number of options the core registered, or 0 if none.
 *
 * @see SDL_Libretro_GetOptionByIndex()
 */
unsigned SDL_Libretro_GetOptionCount(const SDL_Libretro* lr) {
    return lr ? lr->core.optionCount : 0;
}

/**
 * Retrieve details about a given core option.
 *
 * The returned option is owned by the context and stays valid until the core
 * is unloaded or registers more options.
 *
 * @param lr the libretro context.
 * @param key the option's key.
 * @returns the option, or NULL if there's no such option.
 *
 * @see SDL_Libretro_GetOptionByIndex()
 * @see SDL_Libretro_GetOptionValue()
 */
const SDL_LibretroOption* SDL_Libretro_GetOption(const SDL_Libretro* lr, const char* key) {
    if (!lr || !key) return NULL;
    for (unsigned i = 0; i < lr->core.optionCount; i++) {
        if (lr->core.options[i].key && SDL_strcmp(lr->core.options[i].key, key) == 0) {
            return &lr->core.options[i];
        }
    }
    return NULL;
}

/**
 * Retrieve a core option by its registration index.
 *
 * The returned option is owned by the context and stays valid until the core
 * is unloaded or registers more options.
 *
 * @param lr the libretro context.
 * @param index the option index, from 0 to SDL_Libretro_GetOptionCount() - 1.
 * @returns the option, or NULL if out of range.
 *
 * @see SDL_Libretro_GetOptionCount()
 */
const SDL_LibretroOption* SDL_Libretro_GetOptionByIndex(const SDL_Libretro* lr, unsigned index) {
    if (!lr || index >= lr->core.optionCount) return NULL;
    return &lr->core.options[index];
}

/**
 * Set a core option's value; fails if the value isn't one the core declared.
 *
 * Options that declare no values accept any value. The value is copied, and the
 * core sees the change the next time it checks for updated variables.
 *
 * @param lr the libretro context.
 * @param key the option's key.
 * @param value the new value.
 * @returns true on success, false if there's no such option, the value isn't valid for it, or on invalid arguments.
 *
 * @see SDL_Libretro_GetOptionValue()
 * @see SDL_Libretro_CycleOptionValue()
 */
bool SDL_Libretro_SetOptionValue(SDL_Libretro* lr, const char* key, const char* value) {
    if (!lr || !key || !value) {
        SDL_SetError("[SDL_Libretro] Invalid SetOptionValue arguments");
        return false;
    }
    SDL_LibretroOption* opt = (SDL_LibretroOption*)SDL_Libretro_GetOption(lr, key);
    if (!opt) {
        return SDL_SetError("[SDL_Libretro] No such option '%s'", key);
    }

    // Reject values the core never offered, so GET_VARIABLE only ever hands the
    // core a value it declared. Options with no declared values accept anything.
    if (!SDL_Libretro_IsOptionValueValid(opt, value)) {
        return SDL_SetError("[SDL_Libretro] '%s' is not a valid value for option '%s'", value, key);
    }

    // Allocate before freeing so a failed allocation never leaves opt->value
    // NULL (which GET_VARIABLE would then hand to the core).
    char* dup = SDL_strdup(value);
    if (!dup) {
        return SDL_SetError("[SDL_Libretro] Out of memory setting option '%s'", key);
    }
    SDL_free((void*)opt->value);
    opt->value = dup;
    SDL_Libretro_MarkOptionsDirty(lr);
    return true;
}

/**
 * Get a core option's current value.
 *
 * The string is owned by the context and stays valid until the option's value changes.
 *
 * @param lr the libretro context.
 * @param key the option's key.
 * @returns the current value, or NULL if there's no such option.
 *
 * @see SDL_Libretro_SetOptionValue()
 * @see SDL_Libretro_GetOptionValueLabel()
 */
const char* SDL_Libretro_GetOptionValue(SDL_Libretro* lr, const char* key) {
    const SDL_LibretroOption* opt = SDL_Libretro_GetOption(lr, key);
    if (!opt) return NULL;
    return opt->value;
}

/**
 * Get the human-readable label for a core option's current value.
 *
 * Falls back to the raw value when the core supplied no label, like in
 * core option variables API version 0 or 1.
 *
 * @param lr the libretro context.
 * @param key the option's key.
 * @returns the label for the current value, or NULL if there's no such option.
 *
 * @see SDL_Libretro_GetOptionValue()
 */
const char* SDL_Libretro_GetOptionValueLabel(SDL_Libretro* lr, const char* key) {
    const SDL_LibretroOption* opt = SDL_Libretro_GetOption(lr, key);
    if (!opt || !opt->value) return NULL;
    for (unsigned v = 0; v < opt->valuesCount; v++) {
        if (opt->values[v].value && SDL_strcmp(opt->values[v].value, opt->value) == 0) {
            return opt->values[v].label ? opt->values[v].label : opt->values[v].value;
        }
    }
    return opt->value;
}

/**
 * Advance a core option to the next (+1) or previous (-1) value.
 *
 * Wraps around at either end of the option's declared values.
 *
 * @param lr the libretro context.
 * @param key the option's key.
 * @param direction a positive number for the next value, or a negative number for the previous value.
 * @returns true on success, false if `direction` is 0, there's no such option, or it has no declared values.
 *
 * @see SDL_Libretro_SetOptionValue()
 */
bool SDL_Libretro_CycleOptionValue(SDL_Libretro* lr, const char* key, int direction) {
    if (direction == 0) {
        return SDL_InvalidParamError("direction");
    }
    SDL_LibretroOption* opt = (SDL_LibretroOption*)SDL_Libretro_GetOption(lr, key);
    if (!opt) {
        return SDL_SetError("[SDL_Libretro] No such option '%s'", key);
    }
    if (opt->valuesCount == 0) {
        return SDL_SetError("[SDL_Libretro] Option '%s' has no declared values to cycle", key);
    }

    // Find the current value's index; default to 0 if it isn't in the list.
    unsigned current = 0;
    for (unsigned v = 0; v < opt->valuesCount; v++) {
        if (opt->values[v].value && opt->value && SDL_strcmp(opt->values[v].value, opt->value) == 0) {
            current = v;
            break;
        }
    }

    unsigned count = opt->valuesCount;
    unsigned step = (direction > 0) ? 1 : count - 1;
    unsigned next = (current + step) % count;
    return SDL_Libretro_SetOptionValue(lr, key, opt->values[next].value);
}

/**
 * Reset a core option to its default value.
 *
 * @param lr the libretro context.
 * @param key the key to revert to the default value.
 * @returns true on success, false if there's no such option or out of memory.
 *
 * @see SDL_Libretro_ResetAllOptions()
 */
bool SDL_Libretro_ResetOption(SDL_Libretro* lr, const char* key) {
    SDL_LibretroOption* opt = (SDL_LibretroOption*)SDL_Libretro_GetOption(lr, key);
    if (!opt) {
        return SDL_InvalidParamError("opt");
    }
    char* dupicateValue = SDL_Libretro_Strdup(opt->defaultValue);
    if (!dupicateValue) {
        return SDL_SetError("[SDL_Libretro] Out of memory resetting option '%s'", key);
    }
    SDL_free((void*)opt->value);
    opt->value = dupicateValue;
    SDL_Libretro_MarkOptionsDirty(lr);
    return true;
}

/**
 * Reset every core option to its default value.
 *
 * @param lr the libretro context.
 *
 * @see SDL_Libretro_ResetOption()
 */
void SDL_Libretro_ResetAllOptions(SDL_Libretro* lr) {
    if (!lr) return;
    for (unsigned i = 0; i < lr->core.optionCount; i++) {
        SDL_LibretroOption* opt = &lr->core.options[i];
        char* dupicateValue = SDL_Libretro_Strdup(opt->defaultValue);
        if (!dupicateValue) continue; // keep the previous value rather than nulling it
        SDL_free((void*)opt->value);
        opt->value = dupicateValue;
    }
    SDL_Libretro_MarkOptionsDirty(lr);
}

/**
 * Retrieves whether the options have been changed since the last time they were checked.
 *
 * Checking clears the flag, so the next call returns false until an option
 * changes again. Useful to know when to persist options.
 *
 * @param lr the libretro context.
 * @returns true if an option changed since the last call, false otherwise.
 */
bool SDL_Libretro_AreOptionsDirty(SDL_Libretro* lr) {
    if (!lr) return false;
    bool dirty = lr->core.optionsDirtyApp;
    lr->core.optionsDirtyApp = false;
    return dirty;
}

/**
 * Ask the core to refresh which of its options should be displayed.
 *
 * Calls the core's update display callback, which may update each option's
 * `visible` flag based on the current option values. Call this before showing
 * an options menu, or after changing a value while one is shown.
 *
 * @param lr the libretro context.
 * @returns true if the core reports that the visibility of any option changed,
 *          false if nothing changed or the core provides no such callback.
 *
 * @see SDL_Libretro_GetOptionByIndex()
 */
bool SDL_Libretro_UpdateOptionVisibility(SDL_Libretro* lr) {
    if (!lr || !lr->core.optionsUpdateDisplayCallback) return false;
    return lr->core.optionsUpdateDisplayCallback();
}

/**
 * Get the number of option categories registered by the core.
 *
 * @param lr the libretro context.
 * @returns the number of categories, or 0 if none.
 *
 * @see SDL_Libretro_GetCategoryByIndex()
 */
unsigned SDL_Libretro_GetCategoryCount(const SDL_Libretro* lr) {
    return lr ? lr->core.optionCategoriesCount : 0;
}

/**
 * Retrieve an option category by key.
 *
 * @param lr the libretro context.
 * @param key the category's key, as found in SDL_LibretroOption's `category`.
 * @returns the category, owned by the context, or NULL if there's no such category.
 *
 * @see SDL_Libretro_GetCategoryByIndex()
 */
const SDL_LibretroCategory* SDL_Libretro_GetCategory(const SDL_Libretro* lr, const char* key) {
    if (!lr || !key) return NULL;
    for (unsigned i = 0; i < lr->core.optionCategoriesCount; i++) {
        if (lr->core.optionCategories[i].key && SDL_strcmp(lr->core.optionCategories[i].key, key) == 0) {
            return &lr->core.optionCategories[i];
        }
    }
    return NULL;
}

/**
 * Retrieve an option category by index.
 *
 * @param lr the libretro context.
 * @param index the category index, from 0 to SDL_Libretro_GetCategoryCount() - 1.
 * @returns the category, owned by the context, or NULL if out of range.
 *
 * @see SDL_Libretro_GetCategoryCount()
 */
const SDL_LibretroCategory* SDL_Libretro_GetCategoryByIndex(const SDL_Libretro* lr, unsigned index) {
    if (!lr || index >= lr->core.optionCategoriesCount) return NULL;
    return &lr->core.optionCategories[index];
}

#endif /* SDL_LIBRETRO_OPTIONS_IMPL_ONCE */
