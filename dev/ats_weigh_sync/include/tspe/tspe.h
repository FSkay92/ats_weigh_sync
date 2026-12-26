/*
 * TSPE (Truck Simulator Plugin Extender) public API for plugins.
 *
 * Unofficial community project, not affiliated with SCS Software.
 * MIT license.
 *
 * A plugin is a DLL <game>\bin\win_x64\tspe\<id>\<id>.dll, in a folder of its own named after the
 * ID it declares (with any other files the plugin needs), that exports:
 *
 *     const tspe_plugin_info* tspe_plugin_query(void);      describe the plugin, no side effects
 *     int  tspe_plugin_load(const tspe_host* host);      start; return 0 on success
 *     void tspe_plugin_unload(void);                      stop; stop your own threads here
 *
 * Rules that make safe reload work:
 *   - Never hook the game yourself; register through TSPE. Everything you register is
 *     removed by TSPE when your plugin unloads, even if you forget.
 *   - Callbacks run on the game's main thread. Threads you start yourself must be
 *     stopped and joined in tspe_plugin_unload.
 *   - Strings you pass to TSPE are copied; TSPE never keeps a pointer into your DLL's
 *     memory except the callbacks you registered, which it removes before unloading.
 *
 * Threads: call TSPE from the main thread, that is inside tspe_plugin_load, tspe_plugin_unload or a
 * callback. The exceptions say so: core->log works from any thread. A function that needs the
 * main thread and is called from another refuses (returns 0 or does nothing) and says so in
 * the log.
 *
 * All strings are UTF-8. A string TSPE returns stays valid until your plugin unloads, unless its
 * comment says otherwise.
 */
#ifndef TSPE_H
#define TSPE_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#define TSPE_PLUGIN_EXPORT extern "C" __declspec(dllexport)
#else
#define TSPE_PLUGIN_EXPORT __declspec(dllexport)
#endif

/* ------------------------------------------------------------------ versions */

#define TSPE_MAKE_VERSION(major, minor, patch) \
    ((((uint32_t)(major)) << 22) | (((uint32_t)(minor)) << 12) | ((uint32_t)(patch)))
#define TSPE_VERSION_MAJOR(v) ((uint32_t)(v) >> 22)
#define TSPE_VERSION_MINOR(v) (((uint32_t)(v) >> 12) & 0x3FFu)
#define TSPE_VERSION_PATCH(v) ((uint32_t)(v) & 0xFFFu)

/* The TSPE version these headers describe. */
#define TSPE_VERSION TSPE_MAKE_VERSION(1, 1, 0)
/* A plugin loads on any TSPE of the same major version that is not older than its
   min_tspe_version: newer 1.x versions stay compatible. (Before 1.0, a plugin loaded only on the
   same 0.minor it was built for.) */

/* Every plugin built with these headers carries the TSPE SDK version it was built with, without
   any code of its own: TSPE reads it at load and shows it in the log and in "tspe list" (it
   helps when a player reports a problem). Nothing to do here; do not define TSPE_NO_SDK_VERSION
   in a plugin. */
#ifndef TSPE_NO_SDK_VERSION
/* Not const: MSVC merges a selectany variable from every file that includes this header only
   when it has external linkage, which const would take away in C++. */
__declspec(dllexport) __declspec(selectany) uint32_t tspe_sdk_version = TSPE_VERSION;
#endif

/* ------------------------------------------------------------------ basic types */

typedef struct tspe_plugin tspe_plugin; /* opaque: one per loaded plugin */
typedef uint64_t tspe_handle;     /* a registration; 0 means "failed" */

enum tspe_log_level {
    TSPE_LOG_DEBUG = 0,
    TSPE_LOG_INFO = 1,
    TSPE_LOG_WARNING = 2,
    TSPE_LOG_ERROR = 3
};

/* Returned by tspe_plugin_query. Keep it in static storage. */
typedef struct tspe_plugin_info {
    uint32_t struct_size;      /* sizeof(tspe_plugin_info) */
    const char* id;            /* unique ID: letters, digits, '_', '-', '.'; compared ignoring case.
                                  "tspe" and the prefix "tspe_" are reserved, and so is any
                                  name the game's console already has (its commands and
                                  settings, e.g. "warp") and "clear": such a plugin is refused */
    const char* name;          /* display name */
    uint32_t version;          /* TSPE_MAKE_VERSION(...) of the plugin */
    uint32_t min_tspe_version; /* usually TSPE_VERSION at build time */
    int32_t priority;          /* dispatch order: lower runs first; ties by id. 0 is a fine default */
} tspe_plugin_info;

/* ------------------------------------------------------------------ rendering */

/* The game picks its renderer at start (-rdevice). The frame says which one is running and
   carries a block for that backend only; the others are NULL. A plugin that does not support the
   running backend simply returns. Today TSPE implements DX11; the DX12 and Vulkan blocks are
   defined so plugins can be written against them once those backends exist. */
enum tspe_backend {
    TSPE_BACKEND_NONE = 0,
    TSPE_BACKEND_DX11 = 1,
    TSPE_BACKEND_DX12 = 2,  /* defined, not implemented yet */
    TSPE_BACKEND_VULKAN = 3 /* defined, not implemented yet */
};

/* DX11. Draw with the immediate context; restore any pipeline state you change. */
typedef struct tspe_frame_dx11 {
    uint32_t struct_size;
    void* device;    /* ID3D11Device* */
    void* context;   /* immediate ID3D11DeviceContext* */
    void* swapchain; /* IDXGISwapChain* of the game window */
} tspe_frame_dx11;

/* DX12. Record into command_list (open, back buffer in RENDER_TARGET state); TSPE executes it
   on queue before the game's Present. Keep per-frame resources for frames_in_flight frames. */
typedef struct tspe_frame_dx12 {
    uint32_t struct_size;
    void* device;        /* ID3D12Device* */
    void* queue;         /* ID3D12CommandQueue* the game presents with */
    void* swapchain;     /* IDXGISwapChain3* */
    void* command_list;  /* ID3D12GraphicsCommandList*, owned by TSPE */
    void* back_buffer;   /* ID3D12Resource* being presented */
    uint32_t buffer_index;
} tspe_frame_dx12;

/* What every render callback receives. Everything is owned by the game or TSPE: never Release. */
typedef struct tspe_frame {
    uint32_t struct_size;
    uint32_t backend;          /* enum tspe_backend */
    uint64_t index;            /* frames presented by the game since TSPE started */
    uint32_t width;            /* back buffer size in pixels */
    uint32_t height;
    uint32_t format;           /* back buffer format (DXGI_FORMAT for DX11/DX12, VkFormat for Vulkan) */
    uint32_t frames_in_flight; /* how many frames the GPU may still be working on (DX11: 1) */
    const tspe_frame_dx11* dx11;  /* set when backend == TSPE_BACKEND_DX11 */
    const tspe_frame_dx12* dx12;  /* set when backend == TSPE_BACKEND_DX12 */
    const void* vulkan;           /* reserved for TSPE_BACKEND_VULKAN */
} tspe_frame;

/* Called once per frame, right before the game's image is shown: draw on top of it. */
typedef void (*tspe_frame_fn)(const tspe_frame* frame, void* user);
/* The back buffers are about to change (resize, new swapchain): release every reference to
   them in "before", recreate what you need in "after". */
typedef void (*tspe_resize_fn)(const tspe_frame* frame, void* user);

/* ------------------------------------------------------------------ core interface */

#define TSPE_CORE_INTERFACE "tspe.core"
#define TSPE_CORE_INTERFACE_V1 1u

typedef struct tspe_core_v1 {
    uint32_t struct_size;

    /* Writes to Documents\<game>\.tspe\<id>\<id>.log (everything of a plugin sits in its own folder).
       Works from any thread. */
    void (*log)(tspe_plugin* plugin, int level, const char* message);

    /* Draw on the game's image, once per frame (see tspe_frame_fn). */
    tspe_handle (*on_render)(tspe_plugin* plugin, tspe_frame_fn fn, void* user);
    tspe_handle (*on_before_resize)(tspe_plugin* plugin, tspe_resize_fn fn, void* user);
    tspe_handle (*on_after_resize)(tspe_plugin* plugin, tspe_resize_fn fn, void* user);

    /* Removes one registration early. Returns 1 if it existed. */
    int (*unregister)(tspe_plugin* plugin, tspe_handle handle);

    /* Documents\<game>\.tspe\<id>\ : where the plugin writes (created on first call). */
    const char* (*data_dir)(tspe_plugin* plugin);
    /* <game>\bin\win_x64\tspe\<id>\ : the plugin's own folder, where its DLL and installed files
       are (read only). The DLLs the plugin imports are found there when it loads; a DLL it loads
       later (LoadLibrary, delay-load) needs its full path, built from this folder. */
    const char* (*install_dir)(tspe_plugin* plugin);
    /* "ats", "ets2" or "unknown". Valid for the whole game session. */
    const char* (*game)(void);
    uint32_t (*tspe_version)(void);
    /* 1 while the game is exiting (inside tspe_plugin_unload at exit): save, but skip GPU cleanup. */
    int (*game_exiting)(void);
    /* The game's version, as its program file states it ("1.62.2.2"), or "" if unknown. Valid
       for the whole game session. For logs and support: to know what the game can do, use the
       "available" functions of each interface instead. */
    const char* (*game_version)(void);
} tspe_core_v1;

/* ------------------------------------------------------------------ input interface */

#define TSPE_INPUT_INTERFACE "tspe.input"
#define TSPE_INPUT_INTERFACE_V1 1u

/* Modifier bits for hotkeys. A hotkey fires only when exactly these modifiers are held. */
#define TSPE_KEY_CTRL 1u
#define TSPE_KEY_SHIFT 2u
#define TSPE_KEY_ALT 4u

/* What a capture takes from the game. While any capture is active, the game sees none of it. */
#define TSPE_CAPTURE_MOUSE 1u    /* mouse movement, buttons and wheel; a virtual cursor is shown */
#define TSPE_CAPTURE_KEYBOARD 2u /* keys and text */

typedef struct tspe_hotkey_event {
    uint32_t struct_size;
    uint32_t vk;        /* Windows virtual-key code */
    uint32_t modifiers; /* TSPE_KEY_* */
} tspe_hotkey_event;
/* Runs on the main thread, once per press. The key is hidden from the game. */
typedef void (*tspe_hotkey_fn)(const tspe_hotkey_event* event, void* user);

/* A hotkey TSPE took back (on_hotkey_lost). Added in TSPE 1.1.0. */
typedef struct tspe_hotkey_lost_event {
    uint32_t struct_size;
    tspe_handle handle;  /* the hotkey the game's controls use */
    uint32_t vk;
    uint32_t modifiers;
    int reason;          /* TSPE_HOTKEY_GAME */
    char owner[64];      /* the game action's name, in the game's language (UTF-8) */
} tspe_hotkey_lost_event;
/* Runs on the main thread. Register another key from it (add_hotkey, e.g. your default): then
   TSPE removes the old one. Register none (or every key is refused) and the plugin keeps the old
   key, so the player can still open it; the conflict with the game stays. */
typedef void (*tspe_hotkey_lost_fn)(const tspe_hotkey_lost_event* event, void* user);

typedef struct tspe_mouse_state {
    uint32_t struct_size;
    float x, y;         /* virtual cursor, back-buffer pixels */
    float dx, dy;       /* movement this frame (raw mouse counts) */
    float wheel;        /* notches this frame */
    uint8_t buttons[5]; /* 1 = held: left, right, middle, x1, x2 */
    uint32_t captured;  /* TSPE_CAPTURE_* currently active (by any plugin) */
} tspe_mouse_state;

typedef struct tspe_message {
    uint32_t struct_size;
    void* hwnd;
    uint32_t msg;
    uint64_t wparam;
    int64_t lparam;
} tspe_message;
/* Keyboard and text messages of the game window, given only while the keyboard is captured. */
typedef void (*tspe_message_fn)(const tspe_message* message, void* user);

typedef struct tspe_input_v1 {
    uint32_t struct_size;
    /* Registers vk + modifiers. The key is hidden from the game while the hotkey is held.
       Returns 0 if another plugin already has that combination, or if vk is a key that types or
       edits text (letters, digits, punctuation, number pad, Space, Enter, Backspace, Tab, Esc,
       Delete, arrows, Home, End) without TSPE_KEY_CTRL or TSPE_KEY_ALT: alone or with Shift it
       would be taken from the console, text fields and the game's own bindings. F1-F24 and the
       other keys may stand alone. Also refused: a combination the player's game controls use
       (known once a profile is set); for a hotkey registered before that, see on_hotkey_lost.
       The player sees why a hotkey was refused. Hotkeys fire also
       while a plugin captures the keyboard; see pause_hotkeys for a "press the new key" field. */
    tspe_handle (*add_hotkey)(tspe_plugin* plugin, uint32_t vk, uint32_t modifiers, tspe_hotkey_fn fn, void* user);
    /* Takes input from the game until core->unregister(handle) (or the plugin unloads).
       The newest capture is the owner; captures stack. */
    tspe_handle (*capture)(tspe_plugin* plugin, uint32_t what);
    /* 1 if the newest capture belongs to this plugin. */
    int (*owns_capture)(tspe_plugin* plugin);
    /* Mouse state for this frame: set out->struct_size = sizeof(tspe_mouse_state) first (if it
       is too small, nothing is written). */
    void (*mouse)(tspe_mouse_state* out);
    tspe_handle (*on_message)(tspe_plugin* plugin, tspe_message_fn fn, void* user);
    /* Why add_hotkey would refuse vk + modifiers right now (TSPE_HOTKEY_*), for a plugin that shows
       it in its own window. When the combination is taken, owner gets the ID of the plugin that
       has it, or for TSPE_HOTKEY_GAME the game action's name (UTF-8, cut to owner_size; owner may
       be null). Added in TSPE 1.0.0. */
    int (*check_hotkey)(tspe_plugin* plugin, uint32_t vk, uint32_t modifiers, char* owner, uint32_t owner_size);
    /* For a "press the new key" field: while the returned handle lives, no hotkey fires (any
       plugin's, this one's too) and their keys are not hidden, so the field gets them like any key
       (capture the keyboard too, so the game does not). Call it when the field starts waiting
       and core->unregister(handle) when it stops; TSPE removes it if the plugin unloads. A key
       still held when the pause ends fires only when pressed again. During the pause every key is
       the field's: hidden from the game and its ImGui, so no window, menu or shortcut reacts to
       it too (read the keyboard with GetAsyncKeyState; Esc should cancel). Added in TSPE 1.0.0. */
    tspe_handle (*pause_hotkeys)(tspe_plugin* plugin);
    /* Plugins register hotkeys when they load; the player's game controls are known only when a
       profile is set (also at game start). Then fn is called once per hotkey of yours that the
       controls use: register another key there and the old one is removed. The player sees a
       toast either way. Without this registration
       (plugins built before 1.1.0) the plugin keeps the key and only the toast appears.
       Added in TSPE 1.1.0. */
    tspe_handle (*on_hotkey_lost)(tspe_plugin* plugin, tspe_hotkey_lost_fn fn, void* user);
} tspe_input_v1;

/* Results of check_hotkey(). */
#define TSPE_HOTKEY_OK 0          /* add_hotkey would accept it */
#define TSPE_HOTKEY_TAKEN 1       /* a plugin (owner, maybe this one) already has the combination */
#define TSPE_HOTKEY_TYPES_TEXT 2  /* the key types or edits text: it needs TSPE_KEY_CTRL or TSPE_KEY_ALT */
#define TSPE_HOTKEY_INVALID 3     /* vk is 0 or above 0xFF, or unknown modifier bits */
#define TSPE_HOTKEY_GAME 4        /* the player's game controls use the combination: owner gets the
                                     game action's name in the game's language. Added in TSPE 1.1.0 */

/* ------------------------------------------------------------------ console interface */

#define TSPE_CONSOLE_INTERFACE "tspe.console"
#define TSPE_CONSOLE_INTERFACE_V1 1u

/* Results of execute(). */
#define TSPE_CONSOLE_FAILED 0   /* not run: not available on this game version, bad input, off the
                                   main thread, it crashed, or the game rejected it */
#define TSPE_CONSOLE_ACCEPTED 1 /* the command exists and ran (a game command, "tspe ..." or a plugin's) */
#define TSPE_CONSOLE_UNKNOWN 2  /* no such command */

/* A command a plugin adds to the game console. The player types
       <plugin id> <name> [arguments]
   for example "myplugin reset" or "myplugin speed 80". "<plugin id>" alone (or "<plugin id> --help") lists
   the plugin's commands with their help text, and "<plugin id> <name> --help" prints that
   command's help (TSPE answers it; the command is not called). The game always comes first:
   a plugin whose ID is the name of a game command or setting is not loaded (tspe.log says so),
   so pick an ID the game does not use. */
typedef struct tspe_command_event {
    uint32_t struct_size;
    const char* name; /* the command, as registered */
    const char* args; /* the rest of the line, spaces around it trimmed; "" if none */
} tspe_command_event;
/* Runs on the main thread, inside the console's command handling. */
typedef void (*tspe_command_fn)(const tspe_command_event* event, void* user);

typedef struct tspe_console_v1 {
    uint32_t struct_size;
    /* 1 if the console functions work on this game version (a game update can make them
       unavailable until TSPE is updated). */
    int (*available)(void);
    /* Runs a console command exactly as if it were typed (up to 1000 characters): the game's
       commands, "tspe ..." and plugins' commands. Returns TSPE_CONSOLE_*. Main thread only. */
    int (*execute)(tspe_plugin* plugin, const char* line);
    /* Prints one line into the game console (and game.log), prefixed with [plugin id], at the
       game's own levels: TSPE_LOG_INFO (normal colour), TSPE_LOG_WARNING and TSPE_LOG_ERROR
       (shown by the console's "Errors & Warnings" filter; game.log marks them <WARNING> and
       <ERROR>). TSPE_LOG_DEBUG goes only to the plugin's own log file, never to the console.
       Also from tspe_plugin_load, even when it refuses to load: lines printed before the game's
       console exists wait and appear there, in order, when the game starts. Main thread only. */
    void (*print)(tspe_plugin* plugin, int level, const char* text);
    /* Adds the console command "<plugin id> <name>". name: 1-32 letters, digits, '_', '-', '.';
       compared ignoring case. help: one short line, usually the arguments and what it does
       (may be NULL). Both
       are copied. Returns 0 if the name is invalid or the plugin already has it. Removed with
       core->unregister(handle) or when the plugin unloads. */
    tspe_handle (*add_command)(tspe_plugin* plugin, const char* name, const char* help, tspe_command_fn fn, void* user);

    /* Reads one of the game's settings (its console variables) as the console shows it, without
       running anything. Writes the value as text into out and returns the size it needs,
       terminator included (like snprintf, plus one): a result larger than out_size means the
       value was cut to fit, so call again with a larger buffer. Returns 0 if the game has no
       such setting (or settings can't be read on this game version). Values are at most 256
       characters. Main thread only. Values change while the game runs (the player's settings,
       and the profile's own when a profile is set), so read them when needed instead of once.
       The game's language is "g_lang" ("en_us", "pt_br", "de_de", ...). The other regional
       settings are g_mph, g_pounds, g_psi, g_gallon, g_mpg, g_fahrenheit, g_currency and
       g_clock_24; typing a name in the game console shows its value.                       */
    int (*get_variable)(tspe_plugin* plugin, const char* name, char* out, uint32_t out_size);
} tspe_console_v1;

/* ------------------------------------------------------------------ profile interface */

/* The game's player profile. The game sets one on the title screen already (the last one used)
   and again whenever the player picks another. Each plugin gets a folder of its own per profile,
   inside TSPE's folder (never inside the game's profile folders):
       Documents\<game>\.tspe\<plugin id>\profiles\<profile folder>\                         */
#define TSPE_PROFILE_INTERFACE "tspe.profile"
#define TSPE_PROFILE_INTERFACE_V1 1u

#define TSPE_PROFILE_OTHER 0        /* a kind TSPE does not know (demo, academy, ...) */
#define TSPE_PROFILE_LOCAL 1        /* Documents\<game>\profiles\ */
#define TSPE_PROFILE_STEAM_CLOUD 2  /* synced by Steam Cloud */

typedef struct tspe_profile {
    uint32_t struct_size;
    int kind;              /* TSPE_PROFILE_* */
    const char* name;      /* as the game shows it (UTF-8) */
    const char* folder;    /* the game's folder name for it: the name in hexadecimal */
    const char* data_dir;  /* this plugin's folder for this profile, created, ending with a backslash */
    /* The game's own folders for this profile, each ending with a backslash, "" if unknown. The
       player's files: read them if you need to, never write there.
       game_dir: the profile itself (profile.sii, config.cfg, save\).
           local:       Documents\<game>\profiles\<folder>\
           Steam Cloud: <Steam>\userdata\<user>\<app id>\remote\profiles\<folder>\ (what Steam syncs)
       game_local_dir: the part that stays on this computer (config_local.cfg, controls.sii).
           local:       the same as game_dir
           Steam Cloud: Documents\<game>\steam_profiles\<folder>\                              */
    const char* game_dir;
    const char* game_local_dir;
} tspe_profile;
/* The strings stay valid for the whole game session. Main thread, between frames. */
typedef void (*tspe_profile_fn)(const tspe_profile* profile, void* user);

typedef struct tspe_profile_v1 {
    uint32_t struct_size;
    /* 1 if TSPE can tell when a profile is set on this game version (a game update can make it
       unavailable until TSPE is updated, like the console functions). */
    int (*available)(void);
    /* The profile set now: returns 1 and fills *out (struct_size set by the caller), or 0 if
       the game has not set one yet. */
    int (*current)(tspe_plugin* plugin, tspe_profile* out);
    /* Called each time the game sets a profile (also the same one again). A plugin loaded after
       that asks current() instead: this is not called for a profile already set. */
    tspe_handle (*on_profile)(tspe_plugin* plugin, tspe_profile_fn fn, void* user);
} tspe_profile_v1;

/* ------------------------------------------------------------------ telemetry interface */

/* The game's telemetry: the same channels, names, indexes and values the game gives SCS SDK
   telemetry plugins (see the SDK's scssdk_telemetry_*_channels.h for the list), with no DLL in
   the game's plugins folder. A channel the game adds in an update works here at once.
   Added in TSPE 1.1.0. */
#define TSPE_TELEMETRY_INTERFACE "tspe.telemetry"
#define TSPE_TELEMETRY_INTERFACE_V1 1u

/* Value types: the SCS SDK's SCS_VALUE_TYPE_* numbers. */
#define TSPE_VALUE_BOOL 1u
#define TSPE_VALUE_S32 2u
#define TSPE_VALUE_U32 3u
#define TSPE_VALUE_U64 4u
#define TSPE_VALUE_FLOAT 5u
#define TSPE_VALUE_DOUBLE 6u
#define TSPE_VALUE_FVECTOR 7u
#define TSPE_VALUE_DVECTOR 8u
#define TSPE_VALUE_EULER 9u
#define TSPE_VALUE_FPLACEMENT 10u
#define TSPE_VALUE_DPLACEMENT 11u
#define TSPE_VALUE_STRING 12u
#define TSPE_VALUE_S64 13u

typedef struct tspe_fvector { float x, y, z; } tspe_fvector;
typedef struct tspe_dvector { double x, y, z; } tspe_dvector;
typedef struct tspe_euler { float heading, pitch, roll; } tspe_euler; /* in turns: 0.25 = 90 degrees */
typedef struct tspe_fplacement { tspe_fvector position; tspe_euler orientation; } tspe_fplacement;
typedef struct tspe_dplacement { tspe_dvector position; tspe_euler orientation; uint32_t _padding; } tspe_dplacement;

/* One value, laid out exactly like the SDK's scs_value_t (48 bytes). Read the field type names. */
typedef struct tspe_value {
    uint32_t type; /* TSPE_VALUE_* */
    uint32_t _padding;
    union {
        uint8_t value_bool; /* nonzero is true */
        int32_t value_s32;
        uint32_t value_u32;
        uint64_t value_u64;
        int64_t value_s64;
        float value_float;
        double value_double;
        tspe_fvector value_fvector;
        tspe_dvector value_dvector;
        tspe_euler value_euler;
        tspe_fplacement value_fplacement;
        tspe_dplacement value_dplacement;
        const char* value_string; /* UTF-8, valid only during the callback */
    };
} tspe_value;

/* on_channel flags: the SDK's SCS_TELEMETRY_CHANNEL_FLAG_* values. */
#define TSPE_CHANNEL_EACH_FRAME 1u /* call every frame, not only when the value changes */
#define TSPE_CHANNEL_NO_VALUE 2u   /* also call (value NULL) when the channel has no value */
/* index for a channel that is not indexed (the SDK's SCS_U32_NIL). Indexed channels (wheels,
   trailers, gears) count from 0. */
#define TSPE_CHANNEL_NO_INDEX 0xFFFFFFFFu

typedef struct tspe_channel_event {
    uint32_t struct_size;
    const char* name;        /* as registered, e.g. "truck.speed" */
    uint32_t index;
    const tspe_value* value; /* NULL only with TSPE_CHANNEL_NO_VALUE */
} tspe_channel_event;
/* Runs on the main thread, during the game's simulation step. The game sends no channel while it
   is paused (as for SDK plugins). */
typedef void (*tspe_channel_fn)(const tspe_channel_event* event, void* user);

/* One attribute of a configuration, laid out exactly like the SDK's scs_named_value_t (64 bytes). */
typedef struct tspe_attribute {
    const char* name;  /* the SDK's attribute name, e.g. "rpm.limit" */
    uint32_t index;    /* TSPE_CHANNEL_NO_INDEX, or the entry of an indexed attribute (wheel, gear) */
    uint32_t _padding;
    tspe_value value;
} tspe_attribute;

/* A configuration: values that change only now and then, such as the truck's brand, tank size,
   gear count and wheel positions. id is the SDK's configuration id: "truck", "trailer.0" to
   "trailer.9", "job", "controls", "hshifter", "substances"... count 0 means that the game has no
   such thing now (for example "job" when the player has no job). */
typedef struct tspe_configuration_event {
    uint32_t struct_size;
    uint32_t count;                   /* entries in attributes */
    const char* id;
    const tspe_attribute* attributes; /* count entries; every pointer is valid only during the callback */
} tspe_configuration_event;
/* Runs on the main thread. */
typedef void (*tspe_configuration_fn)(const tspe_configuration_event* event, void* user);

/* Something that happened in the game, with its details. id is the SDK's gameplay event id:
   "job.delivered", "job.cancelled", "car_job.delivered", "car_job.cancelled", "player.fined",
   "player.tollgate.paid", "player.use.ferry", "player.use.train"... */
typedef struct tspe_gameplay_event {
    uint32_t struct_size;
    uint32_t count;                   /* entries in attributes, e.g. "revenue", "fine.amount" */
    const char* id;
    const tspe_attribute* attributes; /* count entries; every pointer is valid only during the callback */
} tspe_gameplay_event;
/* Runs on the main thread, when it happens (events are not kept for plugins that register later). */
typedef void (*tspe_gameplay_fn)(const tspe_gameplay_event* event, void* user);

typedef struct tspe_pause_event {
    uint32_t struct_size;
    int paused; /* 1: the game is paused (menu, loading, not driving) and sends no channel; 0: driving */
} tspe_pause_event;
/* Runs on the main thread. */
typedef void (*tspe_pause_fn)(const tspe_pause_event* event, void* user);

typedef struct tspe_telemetry_v1 {
    uint32_t struct_size;
    /* 1 if telemetry works on this game version (a game update can make it unavailable until TSPE
       is updated). */
    int (*available)(void);
    /* Calls fn with the channel's value (by default once when it starts and then each time the
       value changes; see TSPE_CHANNEL_*). name is the SDK's channel name, e.g. "truck.speed"
       (copied); type is the value type wanted, one the channel offers (TSPE_VALUE_*). As in the SDK,
       the game also converts: a float channel can be read as double (and the reverse, also for
       vectors and placements), u32 as u64, and a placement as just its euler or its vector. Can be called
       at any time, also from tspe_plugin_load: values start arriving once the game's telemetry
       runs (soon after the player's profile is set). A name or type the game does not have is
       written to the plugin's log, and fn is never called. Returns 0 for invalid arguments.
       Removed with core->unregister(handle) or when the plugin unloads. */
    tspe_handle (*on_channel)(tspe_plugin* plugin, const char* name, uint32_t index, uint32_t type, uint32_t flags,
                              tspe_channel_fn fn, void* user);
    /* Calls fn with each configuration the game has sent so far (its latest version), then each
       time one changes. id NULL means every configuration; otherwise only the one with that id
       (copied), e.g. "truck". Can be called at any time, also from tspe_plugin_load. Returns 0 for
       invalid arguments. Removed with core->unregister(handle) or when the plugin unloads. */
    tspe_handle (*on_configuration)(tspe_plugin* plugin, const char* id, tspe_configuration_fn fn, void* user);
    /* Calls fn with the current state once the game's telemetry runs, then each time the game
       pauses or the player starts driving again. Also paused while the game's telemetry is
       stopped (the console's sdk commands stop it for a moment). Removed like on_configuration. */
    tspe_handle (*on_pause)(tspe_plugin* plugin, tspe_pause_fn fn, void* user);
    /* Calls fn each time a gameplay event happens. id NULL means every event; otherwise only the
       one with that id (copied), e.g. "job.delivered". Removed like on_configuration. */
    tspe_handle (*on_gameplay)(tspe_plugin* plugin, const char* id, tspe_gameplay_fn fn, void* user);
} tspe_telemetry_v1;

/* ------------------------------------------------------------------ toasts (tspe.toast)
   Added in TSPE 1.1.0. A short message to the player at the top of the screen, for a problem that
   is not a crash (a bad setting, a missing file). TSPE stacks the toasts of every plugin, shows each
   for a few seconds once the player is looking (after a key or mouse move, or while driving), always with
   your plugin's name, and copies each into your log. A look of your own: tspe_ui on_toast_draw. */

#define TSPE_TOAST_INTERFACE "tspe.toast"
#define TSPE_TOAST_INTERFACE_V1 1u
#define TSPE_TOAST_MAX_TEXT 200 /* bytes of UTF-8; longer is cut */

typedef struct tspe_toast_v1 {
    uint32_t struct_size;
    /* Shows text (UTF-8, one line, copied) with your plugin's name. level: TSPE_LOG_INFO,
       TSPE_LOG_WARNING or TSPE_LOG_ERROR. The same text again while yours is still on screen is
       folded into it ("x2") and does not count against the limit. Limit per plugin: 5 at once,
       then one more every 12 seconds; more go to your log only. Returns 1 shown (or folded), 0 not shown (invalid
       arguments, or over the limit). Any thread. */
    int (*show)(tspe_plugin* plugin, int level, const char* text);
} tspe_toast_v1;

/* ------------------------------------------------------------------ traffic (tspe.traffic)
   Added in TSPE 1.1.0. The AI vehicles around the player, read from the game (the SDK has no
   traffic). Read only. A vehicle appears when the game spawns it near the player and disappears
   when the game removes it; a vehicle missing from the next call is gone.
   Ids are per kind: vehicle 5, road event 5 and light 5 are three different things. Call every
   function from the main thread (a draw, frame or command callback): from another thread they
   return 0 (available() works from any thread). */

#define TSPE_TRAFFIC_INTERFACE "tspe.traffic"
#define TSPE_TRAFFIC_INTERFACE_V1 1u
#define TSPE_TRAFFIC_UNIT_MAX 64 /* bytes of unit, its terminator included */
#define TSPE_TRAFFIC_TYPE_MAX 32 /* bytes of type, its terminator included */
#define TSPE_TRAFFIC_STATE_MAX 256 /* bytes of state, its terminator included */

typedef struct tspe_traffic_vehicle {
    uint32_t struct_size;  /* set by TSPE */
    uint32_t id;           /* TSPE's id for this vehicle, never reused while the game runs */
    double position[3];    /* world x, y, z in meters: the space of the SDK's truck.world.placement.
                              The point that follows its lane: the middle of its front axle, on the
                              ground, not the middle of the vehicle (that is center) */
    float heading;         /* 0..1 turns, the SDK's convention (0 north, counterclockwise) */
    float speed;           /* m/s; negative backwards */
    float target_speed;    /* m/s: the speed its driver aims for right now (lower behind a slower
                              vehicle, at a junction...); -1 unknown */
    float lane_speed;      /* m/s: the speed its driver chooses on this lane when free; -1 unknown */
    char unit[TSPE_TRAFFIC_UNIT_MAX]; /* the game's unit name, e.g. "traffic.f350_amb.city"; "" unknown */
    char type[TSPE_TRAFFIC_TYPE_MAX]; /* the game's traffic type, e.g. "car", "truck_heavy",
                                         "police", "medical"; "" unknown */
    char state[TSPE_TRAFFIC_STATE_MAX]; /* what its driver is doing, the game's own words separated by
                              spaces, e.g. "change_lane overtake left_blink_on"; "" nothing special
                              or unknown. Words seen: overtake, change_lane, yield, avoid_obstacle,
                              actor_ahead, left_blink_on, right_blink_on, engine_off, crash... A game
                              update can add words: compare the ones you need, ignore the rest. */
    float size[3];         /* width, height, length in meters: the game's collision box of the
                              vehicle without its trailers; 0 unknown */
    float center[3];       /* the middle of that box from position, in meters, in the vehicle's own
                              axes (x right, y up, z back: positive z is behind position) */
    uint32_t trailers;     /* how many trailers it pulls (see trailers()); 0 none or unknown */
    uint32_t light;        /* the traffic light its driver obeys next: the signal number of the lights
                              that show it (tspe_traffic_light.signal); 0 none on its way, or those
                              lights are not near the player (light_state still says the color) */
    uint32_t light_state;  /* TSPE_TRAFFIC_LIGHT_* of that light; 0 none on its way or unknown */
    float light_distance;  /* meters along its way to that light's stop; -1 none or unknown */
    uint32_t lane;         /* its lane, counted from the middle of the road: 1 the lane next to the
                              center line or the median; 0 unknown */
    uint32_t lanes;        /* the lanes going its way on this piece of road; 0 unknown */
    uint32_t lane_flags;   /* TSPE_TRAFFIC_LANE_*: the lanes beside it. Inside a junction the game
                              gives none: see TSPE_TRAFFIC_LANE_SIDES_KNOWN. */
    float lane_end;        /* meters to the end of its lane's piece of road (where the road meets a
                              junction or the next piece); -1 unknown */
} tspe_traffic_vehicle;

/* tspe_traffic_vehicle.lane_flags. "Inner" is the side of the middle of the road, "outer" the side
   of its edge. */
#define TSPE_TRAFFIC_LANE_INNER 0x1u          /* a lane beside it on the inner side, going its way */
#define TSPE_TRAFFIC_LANE_INNER_ONCOMING 0x2u /* a lane beside it on the inner side, coming the
                                                 other way (a road without a median) */
#define TSPE_TRAFFIC_LANE_OUTER 0x4u          /* a lane beside it on the outer side, going its way */
#define TSPE_TRAFFIC_LANE_OUTER_ONCOMING 0x8u /* a lane beside it on the outer side, coming the
                                                 other way */
#define TSPE_TRAFFIC_LANE_SIDES_KNOWN 0x10u   /* the bits above are known: without them there is no
                                                 lane on that side. Not set: they are all 0 because
                                                 the game does not say (inside a junction). lane and
                                                 lanes are often still known there: lane above 1 has
                                                 a lane on its inner side, lane below lanes one on
                                                 its outer side. */

/* A trailer pulled by an AI vehicle (a truck's trailer, a train's cars...). */
typedef struct tspe_traffic_trailer {
    uint32_t struct_size;  /* set by TSPE */
    uint32_t vehicle;      /* the id of the vehicle that pulls it (tspe_traffic_vehicle.id) */
    uint32_t index;        /* 0 the trailer hitched to the vehicle, 1 the one behind it... */
    float heading;         /* 0..1 turns, the SDK's convention */
    double position[3];    /* world x, y, z in meters (the SDK's space): the middle of its last axle */
    float size[3];         /* width, height, length in meters, as a vehicle's; 0 unknown */
    float center[3];       /* the middle of that box from position, as a vehicle's (mostly ahead of the
                              last axle: negative z) */
    char unit[TSPE_TRAFFIC_UNIT_MAX]; /* the game's unit name, e.g. "traffic.trailer.scs_flat28";
                                         "" unknown */
} tspe_traffic_trailer;

#define TSPE_TRAFFIC_NAME_MAX 64 /* bytes of a road event's name, its terminator included */

/* A road event the game has placed on the road near the player (an accident, roadworks...). It
   appears when the game generates it and disappears when the game removes it; one missing from
   the next call is gone. */
typedef struct tspe_traffic_road_event {
    uint32_t struct_size;  /* set by TSPE */
    uint32_t id;           /* TSPE's id for this event, never reused while the game runs */
    double position[3];    /* world x, y, z in meters (the SDK's space): the middle of the piece of
                              road it is on, so it can be off by up to half that piece's length */
    char unit[TSPE_TRAFFIC_UNIT_MAX]; /* the game's unit name, e.g. "j_re.crash_in"; "" unknown */
    char name[TSPE_TRAFFIC_NAME_MAX]; /* the name the game's data gives it, e.g. "Accident city
                              inner (2)": English, not translated; "" none */
} tspe_traffic_road_event;

/* A traffic light's state. The game's states, in TSPE's own numbers. */
#define TSPE_TRAFFIC_LIGHT_UNKNOWN 0u   /* a state this TSPE does not know (a newer game) */
#define TSPE_TRAFFIC_LIGHT_OFF 1u
#define TSPE_TRAFFIC_LIGHT_RED 2u
#define TSPE_TRAFFIC_LIGHT_YELLOW 3u    /* green turning red (the game: "orange_to_red") */
#define TSPE_TRAFFIC_LIGHT_GREEN 4u
#define TSPE_TRAFFIC_LIGHT_RED_YELLOW 5u /* red turning green (the game: "orange_to_green") */
#define TSPE_TRAFFIC_LIGHT_SLEEP 6u     /* the game's "sleep": not cycling */

/* A traffic light at a junction near the player. The game runs the lights of a junction only
   while the player is near it (about 1 km): farther lights are not given. One missing from the
   next call is gone; it comes back with the same id when the player returns. */
typedef struct tspe_traffic_light {
    uint32_t struct_size;  /* set by TSPE */
    uint32_t id;           /* TSPE's id for this light, never reused while the game runs */
    uint64_t junction;     /* the same for every light of one junction (the game's id of that
                              junction, the same in every session) */
    double position[3];    /* world x, y, z in meters (the SDK's space) */
    float heading;         /* 0..1 turns, the SDK's convention: the light model's heading; for a junction's
                                main lights it equals the heading of the traffic they control, but
                                some models are placed turned, so don't pick a lane by it alone */
    uint32_t state;        /* TSPE_TRAFFIC_LIGHT_* */
    uint32_t signal;       /* the same for the lights that always show the same color (one flow of
                              traffic's signal): the id of the first of them. A vehicle's light gives
                              this number. 0 unknown. */
} tspe_traffic_light;

#define TSPE_TRAFFIC_TURN_STRAIGHT 0x1u /* turns: on through the junction (within 30 degrees) */
#define TSPE_TRAFFIC_TURN_LEFT 0x2u     /* a left turn (30 to 150 degrees) */
#define TSPE_TRAFFIC_TURN_RIGHT 0x4u    /* a right turn (30 to 150 degrees) */
#define TSPE_TRAFFIC_TURN_BACK 0x8u     /* turning back (more than 150 degrees) */
#define TSPE_TRAFFIC_LANE_KIND_MAX 64   /* bytes of kind, its terminator included */
#define TSPE_TRAFFIC_ROAD_MAX 64        /* bytes of road, its terminator included */
#define TSPE_TRAFFIC_LANES_JOIN 1u       /* join_split: lanes join into one (a lane ends) */
#define TSPE_TRAFFIC_LANES_SPLIT 2u      /* join_split: a lane splits in two (a lane begins) */

/* More about the lane an AI vehicle drives on (vehicles() gives its number and neighbors). */
typedef struct tspe_traffic_lane {
    uint32_t struct_size;  /* set by TSPE */
    uint32_t vehicle;      /* the vehicle's id (tspe_traffic_vehicle.id) */
    char kind[TSPE_TRAFFIC_LANE_KIND_MAX]; /* the game's lane unit, e.g. "traffic_lane.road.local",
                              "traffic_lane.road.divided"; "" inside a junction or unknown */
    char road[TSPE_TRAFFIC_ROAD_MAX]; /* the game's road look unit, e.g. "road.us_tmpl30l"; "" inside
                              a junction or unknown */
    float width;           /* meters between the middle of its lane and the middle of the lane
                              beside it (measured on the road where the vehicle is); -1 no lane
                              beside it, inside a junction or unknown */
    float shoulder;        /* the road look's shoulder_space on the vehicle's side, meters (the
                              game's own value; negative: no shoulder); -1000 unknown */
    uint32_t turns;        /* TSPE_TRAFFIC_TURN_*: where its lane can go at the next junction (for a
                              vehicle inside a junction, the one it is crossing); a lane with turns
                              but no STRAIGHT is a turn lane; 0 unknown */
    uint32_t turn;         /* the one TSPE_TRAFFIC_TURN_* bit of the way it will take there; 0 unknown */
    float junction_distance; /* meters along its lane to that junction; 0 inside it; -1 no junction on
                              the way it has planned, or unknown. A junction is what the map builds as
                              one: also ramps and pieces of freeway, not only intersections. One with
                              only STRAIGHT in turns has no turn to take. */
    float turn_angle;      /* degrees of that turn, negative left, positive right; only when turn
                              is not 0 */
    uint32_t join_split;  /* TSPE_TRAFFIC_LANES_JOIN or _SPLIT: the next place on its way where the
                              map makes lanes join or split (the mark the game's drivers react to).
                              It does not say which lane ends; 0 none ahead or unknown */
    float join_split_distance; /* meters ahead to that place; -1 none or unknown */
} tspe_traffic_lane;

#define TSPE_TRAFFIC_PARKED_TRAILER 1u /* flags: a trailer is parked hitched to it */

/* A vehicle the game has parked near the player (truck stops, gas stations, cities...). The map
   gives each parking spot a choice of models and a time of day, so a spot can stay empty; the
   game places them only while the player is near. One missing from the next call is gone; it
   comes back with the same id (and maybe another model) when the player returns. */
typedef struct tspe_traffic_parked {
    uint32_t struct_size;  /* set by TSPE */
    uint32_t id;           /* TSPE's id for this parking spot, never reused while the game runs */
    uint64_t item;         /* the game's id of the map item that holds the spot (the same in every
                              session; one item can hold several spots) */
    double position[3];    /* world x, y, z in meters (the SDK's space) */
    float heading;         /* 0..1 turns, the SDK's convention */
    uint32_t flags;        /* TSPE_TRAFFIC_PARKED_* */
    char unit[TSPE_TRAFFIC_UNIT_MAX]; /* the game's unit name, e.g. "traffic.dodge.ram"; "" unknown */
    char type[TSPE_TRAFFIC_TYPE_MAX]; /* the game's traffic type, e.g. "car", "truck", "police";
                                         "" unknown */
} tspe_traffic_parked;

/* What available() found, as bits. A function whose bit is missing returns 0 on this game
   version, and a field it fills reads "unknown"; with the bit set, 0 means "none right now". */
#define TSPE_TRAFFIC_HAS_VEHICLES 0x1u      /* vehicles() */
#define TSPE_TRAFFIC_HAS_ROAD_EVENTS 0x2u   /* road_events() */
#define TSPE_TRAFFIC_HAS_LIGHTS 0x4u        /* traffic_lights() */
#define TSPE_TRAFFIC_HAS_PARKED 0x8u        /* parked_vehicles() */
#define TSPE_TRAFFIC_HAS_SIZES 0x10u        /* size, center and trailers of a vehicle; trailers() */
#define TSPE_TRAFFIC_HAS_TRAILER_UNITS 0x20u /* tspe_traffic_trailer.unit */
#define TSPE_TRAFFIC_HAS_VEHICLE_LIGHTS 0x40u /* light, light_state, light_distance of a vehicle;
                                                 tspe_traffic_light.signal */
#define TSPE_TRAFFIC_HAS_LANES 0x80u        /* lane, lanes, lane_flags, lane_end of a vehicle (the
                                               lanes() function has the three bits below) */
#define TSPE_TRAFFIC_HAS_LANE_SHAPE 0x100u  /* lanes() with width, turns, turn, junction_distance,
                                               turn_angle; lane_path() */
#define TSPE_TRAFFIC_HAS_ROADS 0x200u       /* lanes() with kind, road, shoulder */
#define TSPE_TRAFFIC_HAS_JOIN_SPLIT 0x400u /* lanes() with join_split, join_split_distance */

typedef struct tspe_traffic_v1 {
    uint32_t struct_size;
    /* What TSPE found of the game's traffic on this game version: TSPE_TRAFFIC_HAS_* bits; 0
       nothing (every function returns 0). Fixed while the game runs. A newer TSPE can add bits. */
    uint32_t (*available)(void);
    /* Copies up to max vehicles into out, each item_size bytes apart (pass
       sizeof(tspe_traffic_vehicle)), and returns how many there are now (more than max: the rest
       were left out). Outside a game, or none: 0. An item_size smaller than the struct in TSPE
       1.1.0 returns 0. Main thread. */
    uint32_t (*vehicles)(tspe_traffic_vehicle* out, uint32_t max, uint32_t item_size);
    /* The road events active now, the same way as vehicles() (pass
       sizeof(tspe_traffic_road_event)). 0 also when TSPE did not find them on this game version. */
    uint32_t (*road_events)(tspe_traffic_road_event* out, uint32_t max, uint32_t item_size);
    /* The traffic lights near the player now, the same way as vehicles() (pass
       sizeof(tspe_traffic_light)). 0 also when TSPE did not find them on this game version. */
    uint32_t (*traffic_lights)(tspe_traffic_light* out, uint32_t max, uint32_t item_size);
    /* The parked vehicles near the player now, the same way as vehicles() (pass
       sizeof(tspe_traffic_parked)). 0 also when TSPE did not find them on this game version. */
    uint32_t (*parked_vehicles)(tspe_traffic_parked* out, uint32_t max, uint32_t item_size);
    /* The trailers of the AI vehicles now, the same way as vehicles() (pass
       sizeof(tspe_traffic_trailer)), each vehicle's in order from index 0. 0 also when TSPE did not
       find them on this game version. Parked vehicles' trailers are not given. */
    uint32_t (*trailers)(tspe_traffic_trailer* out, uint32_t max, uint32_t item_size);
    /* The lanes of the AI vehicles now, the same way as vehicles() (pass sizeof(tspe_traffic_lane)),
       one per vehicle on a lane, in the order of vehicles(). 0 also when TSPE found neither
       TSPE_TRAFFIC_HAS_LANE_SHAPE, TSPE_TRAFFIC_HAS_ROADS nor TSPE_TRAFFIC_HAS_JOIN_SPLIT on this
       game version. It looks through the junction ahead of every vehicle, so it costs more than
       vehicles(): call it once per frame at most and keep the result. */
    uint32_t (*lanes)(tspe_traffic_lane* out, uint32_t max, uint32_t item_size);
    /* The way ahead of one AI vehicle: points along the middle of the lanes it plans to drive, the
       first where it is, then every step meters (1 to 50; another step returns 0), through the
       junctions on its way, up to max points (and never more than 1024). out holds 3 doubles per point: world x, y, z (the SDK's space). Returns how many
       points it wrote; 0 for an unknown vehicle, one without a way, or when
       TSPE_TRAFFIC_HAS_LANE_SHAPE is missing. Its way ends where its driver has not planned yet
       (often 100 to 300 m). Main thread. */
    uint32_t (*lane_path)(uint32_t vehicle, float step, double* out, uint32_t max);
} tspe_traffic_v1;

/* ------------------------------------------------------------------ entry points */

typedef struct tspe_host {
    uint32_t struct_size;
    uint32_t tspe_version;
    tspe_plugin* self; /* pass this to every API call */
    /* Returns the interface table, or NULL if this TSPE does not have that version. A table
       stays valid until your plugin unloads. Names starting with "tspe." are TSPE's own; any
       interface a plugin offers to other plugins will be named "<plugin id>.<name>". */
    const void* (*get_interface)(const char* name, uint32_t version);
} tspe_host;

typedef const tspe_plugin_info* (*tspe_plugin_query_fn)(void);
typedef int (*tspe_plugin_load_fn)(const tspe_host* host);
typedef void (*tspe_plugin_unload_fn)(void);

#ifdef __cplusplus
}
#endif

#endif /* TSPE_H */
