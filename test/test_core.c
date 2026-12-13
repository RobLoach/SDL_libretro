#include "libretro.h"
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#define WIDTH  320
#define HEIGHT 240

static retro_environment_t environ_cb;
static retro_video_refresh_t video_cb;
static retro_audio_sample_batch_t audio_batch_cb;
static retro_input_poll_t input_poll_cb;
static retro_input_state_t input_state_cb;

static uint16_t framebuffer[WIDTH * HEIGHT];
static uint8_t save_ram[64];
static uint8_t state_data[128];
static bool game_loaded;

#define MAX_DISK_IMAGES 16
static unsigned disk_count = 1;
static unsigned disk_index = 0;
static bool disk_ejected = false;

static bool RETRO_CALLCONV disk_set_eject_state(bool ejected) {
    disk_ejected = ejected;
    return true;
}
static bool RETRO_CALLCONV disk_get_eject_state(void) {
    return disk_ejected;
}
static unsigned RETRO_CALLCONV disk_get_image_index(void) {
    return disk_index;
}
static bool RETRO_CALLCONV disk_set_image_index(unsigned index) {
    if (!disk_ejected || index >= disk_count) return false;
    disk_index = index;
    return true;
}
static unsigned RETRO_CALLCONV disk_get_num_images(void) {
    return disk_count;
}
/* Like real cores, keep the frontend's info pointers (not copies) per disk,
 * so the frontend test can verify they stay valid; see test_core_get_disk(). */
static const char *disk_paths[MAX_DISK_IMAGES];
static const void *disk_data[MAX_DISK_IMAGES];
static size_t disk_sizes[MAX_DISK_IMAGES];

static bool RETRO_CALLCONV disk_replace_image_index(unsigned index, const struct retro_game_info *info) {
    if (index >= disk_count) return false;
    if (!info) {
        // A NULL info discards the image and shifts the later ones down.
        for (unsigned i = index; i + 1 < disk_count; i++) {
            disk_paths[i] = disk_paths[i + 1];
            disk_data[i] = disk_data[i + 1];
            disk_sizes[i] = disk_sizes[i + 1];
        }
        disk_count--;
        if (disk_index >= disk_count && disk_index > 0) disk_index--;
        return true;
    }
    // Test hook: images whose path mentions "reject" are refused.
    if (info->path && strstr(info->path, "reject")) return false;
    disk_paths[index] = info->path;
    disk_data[index] = info->data;
    disk_sizes[index] = info->size;
    return true;
}

/* Test hook: copy out what the core holds for a disk image. The path and data
 * are read through the pointers the frontend handed over. */
RETRO_API bool test_core_get_disk(unsigned index, char *path, size_t pathSize, void *data, size_t *size) {
    if (index >= disk_count) return false;
    path[0] = '\0';
    if (disk_paths[index] && pathSize > 0) {
        strncpy(path, disk_paths[index], pathSize - 1);
        path[pathSize - 1] = '\0';
    }
    size_t n = disk_sizes[index] < *size ? disk_sizes[index] : *size;
    if (disk_data[index] && n > 0) memcpy(data, disk_data[index], n);
    *size = disk_data[index] ? disk_sizes[index] : 0;
    return true;
}
static bool RETRO_CALLCONV disk_add_image_index(void) {
    if (disk_count >= MAX_DISK_IMAGES) return false;
    disk_count++;
    return true;
}

/* The initial disk the frontend asked for, read via test_core_get_initial_disk(). */
static unsigned disk_initial_index = (unsigned)-1;
static char disk_initial_path[256];

static bool RETRO_CALLCONV disk_set_initial_image(unsigned index, const char *path) {
    if (!path) return false;
    disk_initial_index = index;
    strncpy(disk_initial_path, path, sizeof(disk_initial_path) - 1);
    disk_initial_path[sizeof(disk_initial_path) - 1] = '\0';
    return true;
}

static bool RETRO_CALLCONV disk_get_image_label(unsigned index, char *label, size_t len) {
    if (index >= disk_count || !label || len == 0) return false;
    snprintf(label, len, "Test Disk %u", index + 1);
    return true;
}

RETRO_API bool test_core_get_initial_disk(unsigned *index, char *path, size_t pathSize) {
    if (disk_initial_index == (unsigned)-1 || pathSize == 0) return false;
    *index = disk_initial_index;
    strncpy(path, disk_initial_path, pathSize - 1);
    path[pathSize - 1] = '\0';
    return true;
}

/* Captures what GET_GAME_INFO_EXT returns during retro_load_game so the
 * frontend test can verify the extended-game-info wiring. Exposed as
 * SYSTEM_RAM: [0..15] lower-case ext, [16] persistent_data, [17] data != NULL,
 * [18] GET_INPUT_MAX_USERS result, [19] max users value,
 * [20] GET_JIT_CAPABLE result, [21] jit capable value,
 * [22] GET_PREFERRED_HW_RENDER result, [23] preferred context + 1,
 * [24] 1 if GET_VARIABLE gave test_option_late as "late_b".
 * Subsystem loads also record the second GET_GAME_INFO_EXT entry:
 * [32..47] name, [48..55] lower-case ext, [56] data != NULL,
 * [57] full_path matches info[1].path, [58] dir != NULL. */
static uint8_t game_info_probe[64];

/* Test hook: the last device set per port, read via test_core_get_port_device(). */
static unsigned port_devices[16];

/* Probe the trivial environment queries and record the results in
 * game_info_probe[18..23] for the frontend test to assert on. */
static void probe_env_queries(void) {
    if (!environ_cb) return;

    unsigned max_users = 0;
    game_info_probe[18] = environ_cb(RETRO_ENVIRONMENT_GET_INPUT_MAX_USERS, &max_users) ? 1 : 0;
    game_info_probe[19] = (uint8_t)max_users;

    bool jit_capable = false;
    game_info_probe[20] = environ_cb(RETRO_ENVIRONMENT_GET_JIT_CAPABLE, &jit_capable) ? 1 : 0;
    game_info_probe[21] = jit_capable ? 1 : 0;

    unsigned preferred = (unsigned)-1;
    game_info_probe[22] = environ_cb(RETRO_ENVIRONMENT_GET_PREFERRED_HW_RENDER, &preferred) ? 1 : 0;
    game_info_probe[23] = (uint8_t)(preferred + 1);
}

static bool RETRO_CALLCONV test_update_display_callback(void) {
    if (!environ_cb) return false;
    struct retro_variable var = { "test_option_b", NULL };
    environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var);
    bool hide_a = (var.value && strcmp(var.value, "no") == 0);
    struct retro_core_option_display disp = { "test_option_a", !hide_a };
    environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, &disp);
    return true;
}

RETRO_API void retro_set_environment(retro_environment_t cb) {
    environ_cb = cb;
    bool no_game = true; // retro_load_game(NULL) is handled, so advertise it
    cb(RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME, &no_game);

#ifndef TEST_CORE_NO_EARLY_VFS
    // Request the VFS "as early as possible" like real VFS-aware cores do;
    // this tells the frontend it may hand this core virtual paths. The
    // TEST_CORE_NO_EARLY_VFS build skips it so tests can cover the fallback
    // for cores that read files directly from the OS.
    struct retro_vfs_interface_info vfs_probe = { 1, NULL };
    cb(RETRO_ENVIRONMENT_GET_VFS_INTERFACE, &vfs_probe);
#endif

    unsigned perf_level = 2;
    cb(RETRO_ENVIRONMENT_SET_PERFORMANCE_LEVEL, &perf_level);

    // Mark "txt" content as loaded into a persistent buffer; the frontend test
    // checks this round-trips through GET_GAME_INFO_EXT. "vfs" content wants a
    // full path instead, so the frontend's stream/archive loaders route it
    // through the VFS (see retro_load_game).
    static const struct retro_system_content_info_override overrides[] = {
        { "txt", false, true },
        { "vfs", true, false },
        { NULL, false, false },
    };
    cb(RETRO_ENVIRONMENT_SET_CONTENT_INFO_OVERRIDE, (void *)overrides);

    // Register a dummy subsystem for testing SET_SUBSYSTEM_INFO.
    static const struct retro_subsystem_memory_info sgb_mem[] = {
        { "srm", 0x100 },
    };
    static const struct retro_subsystem_rom_info sgb_roms[] = {
        { "Game Boy ROM", "gb|gbc", false, false, true, sgb_mem, 1 },
        { "Super Game Boy BIOS", "sfc|smc", true, false, true, NULL, 0 },
    };
    static const struct retro_subsystem_info subsystems[] = {
        { "Super Game Boy", "sgb", sgb_roms, 2, 1 },
        { NULL, NULL, NULL, 0, 0 },
    };
    cb(RETRO_ENVIRONMENT_SET_SUBSYSTEM_INFO, (void *)subsystems);

    // Register two options under one category, then hide the second one to test
    // SET_CORE_OPTIONS_DISPLAY.
    static const struct retro_core_option_v2_category opt_cats[] = {
        { "test_category", "Test Category", "Category for test options" },
        { NULL, NULL, NULL },
    };
    static const struct retro_core_option_v2_definition opt_defs[] = {
        { "test_option_a", "Option A", "Option A Category",
          "First test option", NULL, "test_category",
          { {"on", NULL}, {"off", NULL}, {NULL, NULL} }, "on" },
        { "test_option_b", "Option B", "Option B Category",
          "Second test option", NULL, "test_category",
          { {"yes", NULL}, {"no", NULL}, {NULL, NULL} }, "yes" },
        { NULL, NULL, NULL, NULL, NULL, NULL, {{NULL, NULL}}, NULL },
    };
    static const struct retro_core_options_v2 opts = {
        (struct retro_core_option_v2_category *)opt_cats,
        (struct retro_core_option_v2_definition *)opt_defs };
    cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, (void *)&opts);

    // Hide option B; frontend can verify via SDL_Libretro_GetOption(...)->visible.
    static const struct retro_core_option_display hide_b = { "test_option_b", false };
    cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_DISPLAY, (void *)&hide_b);

    // Register an update-display callback that hides option A when option B is "no".
    static const struct retro_core_options_update_display_callback update_cb = {
        test_update_display_callback
    };
    cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_UPDATE_DISPLAY_CALLBACK, (void *)&update_cb);

    // Like real cores, use the extended disk interface when the frontend has it.
    unsigned disk_version = 0;
    if (cb(RETRO_ENVIRONMENT_GET_DISK_CONTROL_INTERFACE_VERSION, &disk_version) && disk_version >= 1) {
        static const struct retro_disk_control_ext_callback disk_ext_cb = {
            disk_set_eject_state,
            disk_get_eject_state,
            disk_get_image_index,
            disk_set_image_index,
            disk_get_num_images,
            disk_replace_image_index,
            disk_add_image_index,
            disk_set_initial_image,
            NULL,
            disk_get_image_label,
        };
        cb(RETRO_ENVIRONMENT_SET_DISK_CONTROL_EXT_INTERFACE, (void *)&disk_ext_cb);
    }
    else {
        static const struct retro_disk_control_callback disk_cb = {
            disk_set_eject_state,
            disk_get_eject_state,
            disk_get_image_index,
            disk_set_image_index,
            disk_get_num_images,
            disk_replace_image_index,
            disk_add_image_index,
        };
        cb(RETRO_ENVIRONMENT_SET_DISK_CONTROL_INTERFACE, (void *)&disk_cb);
    }
}

RETRO_API void retro_set_video_refresh(retro_video_refresh_t cb) { video_cb = cb; }
RETRO_API void retro_set_audio_sample(retro_audio_sample_t cb) { (void)cb; }
RETRO_API void retro_set_audio_sample_batch(retro_audio_sample_batch_t cb) { audio_batch_cb = cb; }
RETRO_API void retro_set_input_poll(retro_input_poll_t cb) { input_poll_cb = cb; }
RETRO_API void retro_set_input_state(retro_input_state_t cb) { input_state_cb = cb; }

RETRO_API void retro_init(void) {
    memset(framebuffer, 0, sizeof(framebuffer));
    memset(save_ram, 0, sizeof(save_ram));
    memset(state_data, 0, sizeof(state_data));

    // The statics only reset by themselves when the library is really unloaded
    // between loads, so start every session from the same state.
    game_loaded = false;
    disk_count = 1;
    disk_index = 0;
    disk_ejected = false;
    memset(disk_paths, 0, sizeof(disk_paths));
    memset(disk_data, 0, sizeof(disk_data));
    memset(disk_sizes, 0, sizeof(disk_sizes));
    disk_initial_index = (unsigned)-1;
    disk_initial_path[0] = '\0';
    memset(game_info_probe, 0, sizeof(game_info_probe));
    memset(port_devices, 0, sizeof(port_devices));

    // Test hook: a rotation set once, before any game is loaded.
    const char *init_rotation = getenv("TEST_CORE_INIT_ROTATION");
    if (init_rotation && environ_cb) {
        unsigned rotation = (unsigned)atoi(init_rotation);
        environ_cb(RETRO_ENVIRONMENT_SET_ROTATION, &rotation);
    }
}

RETRO_API void retro_deinit(void) {}

RETRO_API unsigned retro_api_version(void) { return RETRO_API_VERSION; }

RETRO_API void retro_get_system_info(struct retro_system_info *info) {
    memset(info, 0, sizeof(*info));
    info->library_name = "test_core";
    info->library_version = "1.0";
    // "cue" is claimed (loaded as a plain data buffer) so tests can exercise
    // the archive loader's disc-metadata pick priority.
    info->valid_extensions = "txt|vfs|cue";
    info->need_fullpath = false;
    info->block_extract = false;
}

RETRO_API void retro_get_system_av_info(struct retro_system_av_info *info) {
    info->geometry.base_width = WIDTH;
    info->geometry.base_height = HEIGHT;
    info->geometry.max_width = WIDTH;
    info->geometry.max_height = HEIGHT;
    info->geometry.aspect_ratio = (float)WIDTH / (float)HEIGHT;
    info->timing.fps = 60.0;
    info->timing.sample_rate = 44100.0;
}


RETRO_API unsigned test_core_get_port_device(unsigned port) {
    return port < 16 ? port_devices[port] : RETRO_DEVICE_NONE;
}

RETRO_API void retro_set_controller_port_device(unsigned port, unsigned device) {
    if (port < 16) port_devices[port] = device;
    // Test hook: device values >= 0x1000 forward (device - 0x1000) to SET_ROTATION
    // so the frontend test can exercise rotation clamping.
    if (device >= 0x1000 && environ_cb) {
        unsigned rotation = device - 0x1000;
        environ_cb(RETRO_ENVIRONMENT_SET_ROTATION, &rotation);
    }
}

RETRO_API void retro_reset(void) {
    memset(framebuffer, 0, sizeof(framebuffer));
}

RETRO_API void retro_run(void) {
    if (input_poll_cb) input_poll_cb();

    static uint16_t color = 0;
    color++;
    for (int i = 0; i < WIDTH * HEIGHT; i++) {
        framebuffer[i] = color;
    }

    if (video_cb) video_cb(framebuffer, WIDTH, HEIGHT, WIDTH * sizeof(uint16_t));

    // 44100 Hz at 60 fps is 735 frames of audio per video frame.
    int16_t audio[735 * 2];
    memset(audio, 0, sizeof(audio));
    if (audio_batch_cb) audio_batch_cb(audio, 735);

    struct retro_led_interface led_iface = {0};
    if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_LED_INTERFACE, &led_iface) && led_iface.set_led_state) {
        led_iface.set_led_state(0, 1);
        led_iface.set_led_state(0, 0);
    }
}

RETRO_API size_t retro_serialize_size(void) { return sizeof(state_data); }

RETRO_API bool retro_serialize(void *data, size_t len) {
    if (len < sizeof(state_data)) return false;
    memcpy(data, state_data, sizeof(state_data));
    return true;
}

RETRO_API bool retro_unserialize(const void *data, size_t len) {
    if (len < sizeof(state_data)) return false;
    memcpy(state_data, data, sizeof(state_data));
    return true;
}

RETRO_API void retro_cheat_reset(void) {}
RETRO_API void retro_cheat_set(unsigned index, bool enabled, const char *code) {
    (void)index; (void)enabled; (void)code;
}

/* Issue SET_INPUT_DESCRIPTORS and SET_CONTROLLER_INFO from stack-allocated
 * structures and strings; the frontend must deep-copy everything because none
 * of it survives this call. */
static void register_stack_input_info(void) {
    if (!environ_cb) return;

    char up_desc[16];
    strcpy(up_desc, "Stack Up");
    struct retro_input_descriptor descs[2];
    memset(descs, 0, sizeof(descs));
    descs[0].port = 0;
    descs[0].device = RETRO_DEVICE_JOYPAD;
    descs[0].index = 0;
    descs[0].id = RETRO_DEVICE_ID_JOYPAD_UP;
    descs[0].description = up_desc;
    environ_cb(RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS, descs);

    char pad_desc[16];
    strcpy(pad_desc, "Stack Pad");
    struct retro_controller_description types[1];
    types[0].desc = pad_desc;
    types[0].id = RETRO_DEVICE_JOYPAD;
    struct retro_controller_info cinfo[2];
    memset(cinfo, 0, sizeof(cinfo));
    cinfo[0].types = types;
    cinfo[0].num_types = 1;
    environ_cb(RETRO_ENVIRONMENT_SET_CONTROLLER_INFO, cinfo);
}

/* Overwrite the stack region just vacated by register_stack_input_info() so
 * any pointers the frontend retained into it now reference garbage. */
static void scribble_stack(void) {
    volatile unsigned char junk[1024];
    for (size_t i = 0; i < sizeof(junk); i++) junk[i] = 0xAA;
}

/* Register an option late, from retro_load_game, like cores that only know
 * their options once content is known, then record what value it reads. */
static void register_late_option(void) {
    if (!environ_cb) return;
    // Each call replaces the whole option set, so the early options come too.
    static const struct retro_core_option_v2_category late_cats[] = {
        { "test_category", "Test Category", "Category for test options" },
        { NULL, NULL, NULL },
    };
    static const struct retro_core_option_v2_definition late_defs[] = {
        { "test_option_a", "Option A", "Option A Category",
          "First test option", NULL, "test_category",
          { {"on", NULL}, {"off", NULL}, {NULL, NULL} }, "on" },
        { "test_option_b", "Option B", "Option B Category",
          "Second test option", NULL, "test_category",
          { {"yes", NULL}, {"no", NULL}, {NULL, NULL} }, "yes" },
        { "test_option_late", "Late Option", NULL, "Registered in retro_load_game", NULL, NULL,
          { {"late_a", NULL}, {"late_b", NULL}, {NULL, NULL} }, "late_a" },
        { NULL, NULL, NULL, NULL, NULL, NULL, {{NULL, NULL}}, NULL },
    };
    static const struct retro_core_options_v2 late_opts = {
        (struct retro_core_option_v2_category *)late_cats,
        (struct retro_core_option_v2_definition *)late_defs };
    environ_cb(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, (void *)&late_opts);

    struct retro_variable var = { "test_option_late", NULL };
    game_info_probe[24] = (environ_cb(RETRO_ENVIRONMENT_GET_VARIABLE, &var) && var.value &&
        strcmp(var.value, "late_b") == 0) ? 1 : 0;
}

RETRO_API bool retro_load_game(const struct retro_game_info *game) {
    // Like real cores, start each game with default devices so the test can
    // see the frontend re-apply them after the load.
    memset(port_devices, 0, sizeof(port_devices));
    register_stack_input_info();
    scribble_stack();

    enum retro_pixel_format fmt = RETRO_PIXEL_FORMAT_RGB565;
    if (environ_cb) environ_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &fmt);
    game_loaded = true;

    // Publish a one-entry memory map covering save_ram so the frontend's
    // memory-map accessors have something to read.
    static const struct retro_memory_descriptor mmap_desc[] = {
        { RETRO_MEMDESC_SYSTEM_RAM, save_ram, 0, 0x0000, 0, 0, sizeof(save_ram), "WRAM" },
    };
    static const struct retro_memory_map mmap = { mmap_desc, 1 };
    if (environ_cb) environ_cb(RETRO_ENVIRONMENT_SET_MEMORY_MAPS, (void *)&mmap);

    // Content named "fail_shutdown" is rejected after asking to rotate and shut down, so
    // tests can check that nothing from a failed load is left behind.
    if (game && game->path && strstr(game->path, "fail_shutdown")) {
        unsigned rotation = 1;
        if (environ_cb) environ_cb(RETRO_ENVIRONMENT_SET_ROTATION, &rotation);
        if (environ_cb) environ_cb(RETRO_ENVIRONMENT_SHUTDOWN, NULL);
        game_loaded = false;
        return false;
    }

    // "fopen.vfs" stands in for the files a VFS-aware core still opens with
    // plain stdio: it only loads from a real file, never from a virtual path.
    const char *base = (game && game->path) ? strrchr(game->path, '/') : NULL;
    bool plain_file = game && game->path && strcmp(base ? base + 1 : game->path, "fopen.vfs") == 0;

    if (game && game->data && game->size > 0) {
        size_t n = game->size < sizeof(save_ram) ? game->size : sizeof(save_ram);
        memcpy(save_ram, game->data, n);
    } else if (plain_file) {
        FILE *file = fopen(game->path, "rb");
        if (!file) {
            game_loaded = false;
            return false;
        }
        size_t n = fread(save_ram, 1, sizeof(save_ram), file);
        (void)n;
        fclose(file);
    } else if (game && game->path && environ_cb) {
        // Path-only content (need_fullpath): read it through the frontend VFS
        // into save_ram so tests can verify the bytes were reachable, even
        // when the path is virtual (e.g. inside a mounted archive).
        struct retro_vfs_interface_info vfs_info = { 1, NULL };
        if (environ_cb(RETRO_ENVIRONMENT_GET_VFS_INTERFACE, &vfs_info) && vfs_info.iface) {
            struct retro_vfs_file_handle *file = vfs_info.iface->open(
                game->path, RETRO_VFS_FILE_ACCESS_READ, RETRO_VFS_FILE_ACCESS_HINT_NONE);
            if (file) {
                vfs_info.iface->read(file, save_ram, sizeof(save_ram));
                vfs_info.iface->close(file);
            }
        }
    }

    // Probe the extended game info the frontend published for this content.
    memset(game_info_probe, 0, sizeof(game_info_probe));
    const struct retro_game_info_ext *ext = NULL;
    if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_GAME_INFO_EXT, &ext) && ext) {
        if (ext->ext) strncpy((char *)game_info_probe, ext->ext, 15);
        game_info_probe[16] = ext->persistent_data ? 1 : 0;
        game_info_probe[17] = ext->data != NULL ? 1 : 0;
    }
    probe_env_queries();
    register_late_option();
    return true;
}

RETRO_API bool retro_load_game_special(unsigned type, const struct retro_game_info *info, size_t num) {
    // Only the registered "sgb" subsystem (id 1) with its two ROMs is valid.
    if (type != 1 || num != 2 || !info) return false;

    // ROM 0 declares need_fullpath=false, so the frontend loads it into memory;
    // ROM 1 declares need_fullpath=true, so only its path is passed through.
    if (info[0].data == NULL || info[1].data != NULL) return false;

    enum retro_pixel_format fmt = RETRO_PIXEL_FORMAT_RGB565;
    if (environ_cb) environ_cb(RETRO_ENVIRONMENT_SET_PIXEL_FORMAT, &fmt);
    game_loaded = true;

    if (info[0].size > 0) {
        size_t n = info[0].size < sizeof(save_ram) ? info[0].size : sizeof(save_ram);
        memcpy(save_ram, info[0].data, n);
    }

    // Probe the extended game info the frontend published: one entry per ROM.
    memset(game_info_probe, 0, sizeof(game_info_probe));
    const struct retro_game_info_ext *ext = NULL;
    if (environ_cb && environ_cb(RETRO_ENVIRONMENT_GET_GAME_INFO_EXT, &ext) && ext) {
        if (ext[0].ext) strncpy((char *)game_info_probe, ext[0].ext, 15);
        game_info_probe[16] = ext[0].persistent_data ? 1 : 0;
        game_info_probe[17] = ext[0].data != NULL ? 1 : 0;
        if (ext[1].name) strncpy((char *)game_info_probe + 32, ext[1].name, 15);
        if (ext[1].ext) strncpy((char *)game_info_probe + 48, ext[1].ext, 7);
        game_info_probe[56] = ext[1].data != NULL ? 1 : 0;
        game_info_probe[57] = (ext[1].full_path && info[1].path && strcmp(ext[1].full_path, info[1].path) == 0) ? 1 : 0;
        game_info_probe[58] = ext[1].dir != NULL ? 1 : 0;
    }
    return true;
}

RETRO_API void retro_unload_game(void) { game_loaded = false; }

RETRO_API unsigned retro_get_region(void) { return RETRO_REGION_NTSC; }

RETRO_API void *retro_get_memory_data(unsigned id) {
    if (id == RETRO_MEMORY_SAVE_RAM) return save_ram;
    if (id == RETRO_MEMORY_SYSTEM_RAM) return game_info_probe;
    return NULL;
}

RETRO_API size_t retro_get_memory_size(unsigned id) {
    if (id == RETRO_MEMORY_SAVE_RAM) return sizeof(save_ram);
    if (id == RETRO_MEMORY_SYSTEM_RAM) return sizeof(game_info_probe);
    return 0;
}
