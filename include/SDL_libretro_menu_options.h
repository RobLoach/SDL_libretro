/**
 * SDL_libretro - menu core options
 *
 * The Core Options page, built from the options the core reports. Included
 * by SDL_libretro_menu.h.
 *
 * @file SDL_libretro_menu_options.h
 */

#if defined(SDL_LIBRETRO_MENU_IMPL_ONCE) && !defined(SDL_LIBRETRO_MENU_OPTIONS_IMPL_ONCE)
#define SDL_LIBRETRO_MENU_OPTIONS_IMPL_ONCE

/**
 * @internal
 * Whether the value reads as the "on" half of a boolean core option.
 */
static bool SDL_Libretro_MenuValueTruthy(const char* value) {
    return value != NULL && (SDL_strcasecmp(value, "enabled") == 0 ||
                             SDL_strcasecmp(value, "true") == 0 ||
                             SDL_strcasecmp(value, "on") == 0 ||
                             SDL_strcasecmp(value, "yes") == 0 ||
                             SDL_strcmp(value, "1") == 0);
}

/**
 * @internal
 * @see SDL_Libretro_MenuValueTruthy()
 */
static bool SDL_Libretro_MenuValueFalsy(const char* value) {
    return value != NULL && (SDL_strcasecmp(value, "disabled") == 0 ||
                             SDL_strcasecmp(value, "false") == 0 ||
                             SDL_strcasecmp(value, "off") == 0 ||
                             SDL_strcasecmp(value, "no") == 0 ||
                             SDL_strcmp(value, "0") == 0);
}

/**
 * @internal
 * Whether the option is exactly an on/off pair, in either order.
 */
static bool SDL_Libretro_MenuOptionIsBoolean(const SDL_LibretroOption* option) {
    if (option->valuesCount != 2) {
        return false;
    }
    const char* first = option->values[0].value;
    const char* second = option->values[1].value;
    return (SDL_Libretro_MenuValueTruthy(first) && SDL_Libretro_MenuValueFalsy(second)) ||
           (SDL_Libretro_MenuValueFalsy(first) && SDL_Libretro_MenuValueTruthy(second));
}

/**
 * @internal
 * Marks the Core Options submenu for a rebuild when the change flipped any
 * option visibility, consuming the dirty flag our own write raised, and
 * flags the config for saving.
 */
static void SDL_Libretro_MenuOptionWritten(SDL_LibretroMenu* menu) {
    menu->settingsDirty = true;
    SDL_Libretro_AreOptionsDirty(menu->lr);
    if (SDL_Libretro_UpdateOptionVisibility(menu->lr)) {
        SDL_Libretro_AreOptionsDirty(menu->lr);
        menu->optionsStale = true;
    }
}

/**
 * @internal
 */
static void SDL_Libretro_MenuOptionChanged(nk_console* widget, void* user_data) {
    (void)widget;
    SDL_LibretroMenuOptionState* state = (SDL_LibretroMenuOptionState*)user_data;
    SDL_LibretroMenu* menu = state->menu;
    const SDL_LibretroOption* option = SDL_Libretro_GetOptionByIndex(menu->lr, state->index);
    if (option == NULL || state->selected < 0 || (unsigned)state->selected >= option->valuesCount) {
        return;
    }
    SDL_Libretro_SetOptionValue(menu->lr, option->key, option->values[state->selected].value);
    SDL_Libretro_MenuOptionWritten(menu);
}

/**
 * @internal
 */
static void SDL_Libretro_MenuOptionCheckboxChanged(SDL_LibretroMenu* menu, void* userdata) {
    SDL_LibretroMenuOptionState* state = (SDL_LibretroMenuOptionState*)userdata;
    const SDL_LibretroOption* option = SDL_Libretro_GetOptionByIndex(menu->lr, state->index);
    if (option == NULL || option->valuesCount != 2) {
        return;
    }
    // Write back the token the core declared rather than assuming a fixed pair.
    bool firstTruthy = SDL_Libretro_MenuValueTruthy(option->values[0].value);
    const char* truthy = firstTruthy ? option->values[0].value : option->values[1].value;
    const char* falsy = firstTruthy ? option->values[1].value : option->values[0].value;
    SDL_Libretro_SetOptionValue(menu->lr, option->key, state->checked ? truthy : falsy);
    SDL_Libretro_MenuOptionWritten(menu);
}

/**
 * @internal
 */
static void SDL_Libretro_MenuResetOptionsClicked(SDL_LibretroMenu* menu, void* userdata) {
    (void)userdata;
    SDL_Libretro_ResetAllOptions(menu->lr);
    SDL_Libretro_MenuOptionWritten(menu);
    menu->optionsStale = true;
    nk_console_show_message(menu->console, "Core options reset to defaults");
}

/**
 * @internal
 */
static void SDL_Libretro_MenuFreeOptionStates(SDL_LibretroMenu* menu) {
    if (menu->optionStates != NULL) {
        for (unsigned i = 0; i < menu->optionStateCount; i++) {
            SDL_free(menu->optionStates[i].displayList);
            SDL_free(menu->optionStates[i].key);
            SDL_free(menu->optionStates[i].category);
        }
        SDL_free(menu->optionStates);
        menu->optionStates = NULL;
    }
    menu->optionStateCount = 0;
}

/**
 * @internal
 * Join count items into a freshly allocated "a|b|c" string for a combobox.
 * A '|' inside an item would split it in two and shift every later index, so
 * it's shown as a '/'.
 *
 * @param count the number of items.
 * @param item Returns the text for an index; must never return NULL.
 * @param userdata passed to item.
 */
static char* SDL_Libretro_MenuJoinPipeList(unsigned count, const char* (*item)(void* userdata, unsigned index), void* userdata) {
    size_t length = 0;
    for (unsigned i = 0; i < count; i++) {
        length += SDL_strlen(item(userdata, i)) + 1;
    }
    char* list = (char*)SDL_malloc(length + 1);
    if (list == NULL) {
        return NULL;
    }
    list[0] = '\0';
    size_t offset = 0;
    for (unsigned i = 0; i < count; i++) {
        if (i > 0) {
            list[offset++] = '|';
        }
        size_t start = offset;
        offset += SDL_strlcpy(list + offset, item(userdata, i), length + 1 - offset);
        for (char* c = list + start; *c != '\0'; c++) {
            if (*c == '|') {
                *c = '/';
            }
        }
    }
    return list;
}

/**
 * @internal
 * Whether the option should appear in the Core Options submenu.
 */
static bool SDL_Libretro_MenuOptionShown(const SDL_LibretroOption* option) {
    return option != NULL && option->visible && option->valuesCount > 0;
}

/**
 * @internal
 * The display text for one core option value: its label, or the raw value.
 *
 * @see SDL_Libretro_MenuJoinPipeList()
 */
static const char* SDL_Libretro_MenuOptionValueText(void* userdata, unsigned index) {
    const SDL_LibretroOption* option = (const SDL_LibretroOption*)userdata;
    const char* label = option->values[index].label;
    return (label != NULL && label[0] != '\0') ? label : option->values[index].value;
}

/**
 * @internal
 * Build the checkbox/combobox widget for the given option under parent.
 *
 * @param categoryKey the key of the category page parent is, or NULL for the
 *                    Core Options page itself.
 */
static void SDL_Libretro_MenuBuildOptionWidget(SDL_LibretroMenu* menu, nk_console* parent, unsigned index, const char* categoryKey) {
    const SDL_LibretroOption* option = SDL_Libretro_GetOptionByIndex(menu->lr, index);
    SDL_LibretroMenuOptionState* state = &menu->optionStates[index];
    state->menu = menu;
    state->index = index;

    const char* label = (option->desc != NULL && option->desc[0] != '\0') ? option->desc : option->key;
    nk_console* widget;

    if (SDL_Libretro_MenuOptionIsBoolean(option)) {
        state->checked = (nk_bool)SDL_Libretro_MenuValueTruthy(option->value);
        widget = SDL_Libretro_MenuAddCheckbox(menu, parent, label, &state->checked, NULL, &SDL_Libretro_MenuOptionCheckboxChanged, state);
    }
    else {
        // The combobox reads the pipe-separated list lazily, so keep it alive in the state.
        state->displayList = SDL_Libretro_MenuJoinPipeList(option->valuesCount, &SDL_Libretro_MenuOptionValueText, (void*)option);
        if (state->displayList == NULL) {
            return;
        }
        state->selected = 0;
        for (unsigned v = 0; v < option->valuesCount; v++) {
            if (option->value != NULL && SDL_strcmp(option->values[v].value, option->value) == 0) {
                state->selected = (int)v;
            }
        }

        widget = SDL_Libretro_MenuOnChanged(nk_console_combobox(parent, label, state->displayList, '|', &state->selected), &SDL_Libretro_MenuOptionChanged, state);
    }

    if (widget == NULL) {
        return;
    }
    if (option->info != NULL && option->info[0] != '\0') {
        nk_console_set_tooltip(widget, option->info);
    }

    // Copies, as the core's strings may be gone by the next rebuild.
    state->widget = widget;
    state->key = option->key != NULL ? SDL_strdup(option->key) : NULL;
    state->category = categoryKey != NULL ? SDL_strdup(categoryKey) : NULL;
}

/**
 * @internal
 * Category index of the option, or -1 when uncategorized (or the category was
 * never registered, in which case the option is treated as flat).
 */
static int SDL_Libretro_MenuOptionCategory(SDL_Libretro* lr, const SDL_LibretroOption* option) {
    if (option->category == NULL || option->category[0] == '\0') {
        return -1;
    }
    unsigned count = SDL_Libretro_GetCategoryCount(lr);
    for (unsigned c = 0; c < count; c++) {
        const SDL_LibretroCategory* category = SDL_Libretro_GetCategoryByIndex(lr, c);
        if (category != NULL && category->key != NULL && SDL_strcmp(option->category, category->key) == 0) {
            return (int)c;
        }
    }
    return -1;
}

/**
 * @internal
 * Note where the user is inside Core Options before a rebuild frees its
 * widgets: the key of the open category page and of the focused option.
 * Each is NULL when there's none, and the caller's to SDL_free().
 *
 * @return Whether a page inside Core Options is open at all.
 */
static bool SDL_Libretro_MenuSaveOptionsPlace(SDL_LibretroMenu* menu, char** category, char** key) {
    *category = NULL;
    *key = NULL;
    nk_console* page = nk_console_active_parent(menu->console);
    bool inside = false;
    for (nk_console* it = page; it != NULL && !inside; it = it->parent) {
        inside = it == menu->optionsButton;
    }
    if (!inside) {
        return false;
    }

    // An open combobox is its own page: its option is the focused one.
    nk_console* focused = page->activeWidget;
    for (unsigned i = 0; i < menu->optionStateCount; i++) {
        if (menu->optionStates[i].widget != NULL && menu->optionStates[i].widget == page) {
            focused = page;
            page = page->parent;
            break;
        }
    }

    // Take the copies over from the states, which are about to be freed.
    for (unsigned i = 0; i < menu->optionStateCount; i++) {
        SDL_LibretroMenuOptionState* state = &menu->optionStates[i];
        if (state->widget == NULL || state->widget->parent != page) {
            continue;
        }
        if (*category == NULL && state->category != NULL) {
            *category = SDL_strdup(state->category);
        }
        if (state->widget == focused && state->key != NULL) {
            *key = SDL_strdup(state->key);
        }
    }
    return true;
}

/**
 * @internal
 * After a rebuild, go back to the category page and option noted by
 * SDL_Libretro_MenuSaveOptionsPlace(), as far as they still exist. A category
 * that's gone leaves the user on the Core Options page, and an option that's
 * gone leaves the page's focus on its first widget.
 */
static void SDL_Libretro_MenuRestoreOptionsPlace(SDL_LibretroMenu* menu, const char* category, const char* key) {
    nk_console* page = category == NULL ? menu->optionsButton : NULL;
    nk_console* focused = NULL;
    for (unsigned i = 0; i < menu->optionStateCount; i++) {
        const SDL_LibretroMenuOptionState* state = &menu->optionStates[i];
        if (state->widget == NULL) {
            continue;
        }
        bool sameCategory = (category == NULL && state->category == NULL) ||
                            (category != NULL && state->category != NULL && SDL_strcmp(category, state->category) == 0);
        if (!sameCategory) {
            continue;
        }
        page = state->widget->parent;
        if (key != NULL && state->key != NULL && SDL_strcmp(key, state->key) == 0) {
            focused = state->widget;
        }
    }
    if (page == NULL) {
        return;
    }
    if (page != menu->optionsButton) {
        nk_console_set_active_parent(page);
    }
    if (focused != NULL) {
        nk_console_set_active_widget(focused);
        // Bring it into view; a no-op when the page change does it anyway.
        ((nk_console_top_data*)menu->console->data)->scroll_to_widget = focused;
    }
}

/**
 * @internal
 * Populate the "Core Options" submenu from the loaded core's options. When
 * the user is inside it, they stay on the same category page with the same
 * option focused, where those survive the rebuild.
 */
static void SDL_Libretro_MenuBuildOptions(SDL_LibretroMenu* menu) {
    if (menu->optionsButton == NULL) {
        return;
    }
    SDL_Libretro* lr = menu->lr;

    char* placeCategory = NULL;
    char* placeKey = NULL;
    bool restorePlace = SDL_Libretro_MenuSaveOptionsPlace(menu, &placeCategory, &placeKey);

    // Drop the previous widgets before the option states they point into.
    SDL_Libretro_MenuGuardActiveParent(menu, menu->optionsButton);
    nk_console_free_children(menu->optionsButton);
    SDL_Libretro_MenuFreeOptionStates(menu);

    unsigned count = SDL_Libretro_GetOptionCount(lr);
    unsigned shown = 0;
    for (unsigned i = 0; i < count; i++) {
        if (SDL_Libretro_MenuOptionShown(SDL_Libretro_GetOptionByIndex(lr, i))) {
            shown++;
        }
    }
    if (shown == 0) {
        // The page is going away; don't strand the user on it with nothing
        // left to navigate, not even a way back.
        if (nk_console_active_parent(menu->console) == menu->optionsButton) {
            nk_console_set_active_parent(menu->optionsButton->parent);
        }
        menu->optionsButton->visible = nk_false;
        SDL_free(placeCategory);
        SDL_free(placeKey);
        return;
    }
    menu->optionsButton->visible = nk_true;

    menu->optionStates = (SDL_LibretroMenuOptionState*)SDL_calloc(count, sizeof(SDL_LibretroMenuOptionState));
    if (menu->optionStates == NULL) {
        if (nk_console_active_parent(menu->console) == menu->optionsButton) {
            nk_console_set_active_parent(menu->optionsButton->parent);
        }
        menu->optionsButton->visible = nk_false;
        SDL_free(placeCategory);
        SDL_free(placeKey);
        return;
    }
    menu->optionStateCount = count;

    // Uncategorized options first, directly under Core Options.
    for (unsigned i = 0; i < count; i++) {
        const SDL_LibretroOption* option = SDL_Libretro_GetOptionByIndex(lr, i);
        if (!SDL_Libretro_MenuOptionShown(option) || SDL_Libretro_MenuOptionCategory(lr, option) >= 0) {
            continue;
        }
        SDL_Libretro_MenuBuildOptionWidget(menu, menu->optionsButton, i, NULL);
    }

    // Then a submenu per category holding its options.
    unsigned categoryCount = SDL_Libretro_GetCategoryCount(lr);
    for (unsigned c = 0; c < categoryCount; c++) {
        const SDL_LibretroCategory* category = SDL_Libretro_GetCategoryByIndex(lr, c);
        bool hasVisible = false;
        for (unsigned i = 0; i < count; i++) {
            const SDL_LibretroOption* option = SDL_Libretro_GetOptionByIndex(lr, i);
            if (SDL_Libretro_MenuOptionShown(option) && SDL_Libretro_MenuOptionCategory(lr, option) == (int)c) {
                hasVisible = true;
                break;
            }
        }
        if (!hasVisible) {
            continue;
        }

        const char* categoryLabel = (category->desc != NULL && category->desc[0] != '\0') ? category->desc : category->key;
        nk_console* categoryButton = SDL_Libretro_MenuAddSubmenu(menu->optionsButton, categoryLabel, NK_SYMBOL_TRIANGLE_RIGHT);
        if (category->info != NULL && category->info[0] != '\0') {
            nk_console_set_tooltip(categoryButton, category->info);
        }

        for (unsigned i = 0; i < count; i++) {
            const SDL_LibretroOption* option = SDL_Libretro_GetOptionByIndex(lr, i);
            if (SDL_Libretro_MenuOptionShown(option) && SDL_Libretro_MenuOptionCategory(lr, option) == (int)c) {
                SDL_Libretro_MenuBuildOptionWidget(menu, categoryButton, i, category->key);
            }
        }
        SDL_Libretro_MenuAddBackButton(categoryButton);
    }

    SDL_Libretro_MenuAddButton(menu, menu->optionsButton, "Reset to Defaults", NK_SYMBOL_TRIANGLE_LEFT, &SDL_Libretro_MenuResetOptionsClicked, NULL);
    SDL_Libretro_MenuAddBackButton(menu->optionsButton);

    if (restorePlace) {
        SDL_Libretro_MenuRestoreOptionsPlace(menu, placeCategory, placeKey);
    }
    SDL_free(placeCategory);
    SDL_free(placeKey);
}

#endif /* SDL_LIBRETRO_MENU_OPTIONS_IMPL_ONCE */
