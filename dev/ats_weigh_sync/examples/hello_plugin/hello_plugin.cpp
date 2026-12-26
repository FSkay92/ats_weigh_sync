// Example TSPE plugin: draws a small square in the top-left corner of the game image
// (green in version 1.0, blue in 1.1) and logs a line every 300 frames.
//
// Shows the three exports, the render callbacks, and the cleanup a plugin must do:
// release GPU resources that point at the back buffer before a resize and on unload.
// Also adds console commands: "hello say", "levels", "profile", "setting" and "run".
#include <d3d11_1.h>
#include <cstdarg>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include "tspe/tspe.h"

#ifndef HELLO_MINOR
#define HELLO_MINOR 0
#endif

static const tspe_core_v1* core;
static const tspe_console_v1* console;
static tspe_plugin* self;
static ID3D11RenderTargetView* rtv;
static uint64_t frames;

static void logf(int level, const char* fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    core->log(self, level, buf);
}

static void release_rtv() {
    if (rtv) {
        rtv->Release();
        rtv = nullptr;
    }
}

static void on_render(const tspe_frame* f, void*) {
    if (f->backend != TSPE_BACKEND_DX11) return;  // this example only draws with DX11
    auto sc = (IDXGISwapChain*)f->dx11->swapchain;
    auto dev = (ID3D11Device*)f->dx11->device;
    if (!rtv) {
        ID3D11Texture2D* bb = nullptr;
        if (FAILED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb))) return;
        HRESULT hr = dev->CreateRenderTargetView(bb, nullptr, &rtv);
        bb->Release();
        if (FAILED(hr)) return;
        logf(TSPE_LOG_INFO, "drawing on a %ux%u back buffer", f->width, f->height);
    }
    ID3D11DeviceContext1* ctx1 = nullptr;
    if (SUCCEEDED(((ID3D11DeviceContext*)f->dx11->context)->QueryInterface(__uuidof(ID3D11DeviceContext1), (void**)&ctx1))) {
        const float green[4] = {0.1f, 0.8f, 0.3f, 1.0f};
        const float blue[4] = {0.2f, 0.4f, 1.0f, 1.0f};
        D3D11_RECT r = {16, 16, 56, 56};
        ctx1->ClearView(rtv, HELLO_MINOR ? blue : green, &r, 1);
        ctx1->Release();
    }
    if (++frames % 300 == 0) logf(TSPE_LOG_INFO, "%llu frames (TSPE frame %llu)", frames, f->index);
}

static void before_resize(const tspe_frame*, void*) { release_rtv(); }
static void after_resize(const tspe_frame* f, void*) { logf(TSPE_LOG_INFO, "resized to %ux%u", f->width, f->height); }

// "hello say <text>": prints the text back. "hello levels": one line at each game level.
static void cmd_say(const tspe_command_event* e, void*) {
    console->print(self, TSPE_LOG_INFO, *e->args ? e->args : "say what? try: hello say hi");
}
static void cmd_levels(const tspe_command_event*, void*) {
    console->print(self, TSPE_LOG_INFO, "a normal line");
    console->print(self, TSPE_LOG_WARNING, "a warning (shown by the Errors & Warnings filter)");
    console->print(self, TSPE_LOG_ERROR, "an error (shown by the Errors & Warnings filter)");
    console->print(self, TSPE_LOG_DEBUG, "a debug line: only in hello.log, never in the console");
}

// The player's profile: hello keeps a counter per profile, in its own folder for that profile.
static const tspe_profile_v1* profiles;
static const char* kind_text(int k) {
    return k == TSPE_PROFILE_STEAM_CLOUD ? "Steam Cloud" : k == TSPE_PROFILE_LOCAL ? "local" : "other";
}
// TSPE's paths are UTF-8. On Windows, fopen and a plain char path would read them in the
// ANSI code page and fail for a folder like C:\Users\João: build the path from char8_t.
static std::filesystem::path utf8_path(const char* s) {
    return std::filesystem::path(reinterpret_cast<const char8_t*>(s));
}
static int count_visit(const tspe_profile* p) {  // hello.txt in the profile folder: times set
    const std::filesystem::path path = utf8_path(p->data_dir) / "hello.txt";
    int n = 0;
    if (std::ifstream in{path}; !(in >> n)) n = 0;
    std::ofstream{path} << ++n << '\n';
    return n;
}
static void on_profile(const tspe_profile* p, void*) {
    int n = count_visit(p);
    char line[512];
    snprintf(line, sizeof(line), "profile '%s' (%s) set, %d time(s) so far with hello", p->name, kind_text(p->kind), n);
    logf(TSPE_LOG_INFO, "%s; data in %s", line, p->data_dir);
    if (console) console->print(self, TSPE_LOG_INFO, line);
}
static void cmd_profile(const tspe_command_event*, void*) {
    tspe_profile p = {sizeof(tspe_profile)};
    char line[512];
    if (!profiles || !profiles->current(self, &p)) {
        console->print(self, TSPE_LOG_INFO, "no profile set yet");
        return;
    }
    snprintf(line, sizeof(line), "'%s' (%s), profile: %s", p.name, kind_text(p.kind),
             *p.game_dir ? p.game_dir : "(unknown)");
    console->print(self, TSPE_LOG_INFO, line);
    if (strcmp(p.game_dir, p.game_local_dir) != 0) {
        snprintf(line, sizeof(line), "this computer's part: %s", *p.game_local_dir ? p.game_local_dir : "(unknown)");
        console->print(self, TSPE_LOG_INFO, line);
    }
}
// "hello setting <name>": any of the game's settings, read through TSPE. Without a name it reads
// g_lang (the language); try also g_clock_24, g_mph or g_currency, or any name the console knows.
static void cmd_setting(const tspe_command_event* e, void*) {
    const char* name = *e->args ? e->args : "g_lang";
    char value[300], line[400];
    uint32_t needed = (uint32_t)console->get_variable(self, name, value, sizeof(value));
    if (!needed)
        snprintf(line, sizeof(line), "the game has no setting '%s' (or it can't be read on this version)", name);
    else
        snprintf(line, sizeof(line), "%s = \"%s\"%s", name, value, needed > sizeof(value) ? " (cut)" : "");
    console->print(self, TSPE_LOG_INFO, line);
    if (!*e->args) console->print(self, TSPE_LOG_INFO, "any setting works: try hello setting g_clock_24");
}

// "hello run <line>": runs a console line through TSPE and prints what execute() answered.
static void cmd_run(const tspe_command_event* e, void*) {
    if (!*e->args) {
        console->print(self, TSPE_LOG_INFO, "run what? try: hello run tspe list");
        return;
    }
    int r = console->execute(self, e->args);
    char line[256];
    snprintf(line, sizeof(line), "'%s': %s", e->args,
             r == TSPE_CONSOLE_ACCEPTED  ? "ran"
             : r == TSPE_CONSOLE_UNKNOWN ? "no such command"
                                         : "failed");
    console->print(self, r == TSPE_CONSOLE_ACCEPTED ? TSPE_LOG_INFO : TSPE_LOG_WARNING, line);
}

static const tspe_plugin_info info = {
    sizeof(tspe_plugin_info), "hello", "Hello (TSPE example)", TSPE_MAKE_VERSION(1, HELLO_MINOR, 0), TSPE_VERSION, 0,
};

TSPE_PLUGIN_EXPORT const tspe_plugin_info* tspe_plugin_query(void) { return &info; }

TSPE_PLUGIN_EXPORT int tspe_plugin_load(const tspe_host* host) {
    core = (const tspe_core_v1*)host->get_interface(TSPE_CORE_INTERFACE, TSPE_CORE_INTERFACE_V1);
    if (!core) return 1;
    self = host->self;
    frames = 0;
    core->on_render(self, on_render, nullptr);
    core->on_before_resize(self, before_resize, nullptr);
    core->on_after_resize(self, after_resize, nullptr);
    // The console is optional: without it (or on a game version where it was not found) the
    // plugin still draws.
    console = (const tspe_console_v1*)host->get_interface(TSPE_CONSOLE_INTERFACE, TSPE_CONSOLE_INTERFACE_V1);
    if (console) {
        int added = (console->add_command(self, "say", "<text>  print the text back", cmd_say, nullptr) != 0) +
                    (console->add_command(self, "levels", "one line at each message level", cmd_levels, nullptr) != 0) +
                    (console->add_command(self, "profile", "the player's profile, as TSPE sees it", cmd_profile, nullptr) != 0) +
                    (console->add_command(self, "setting", "[name]  any of the game's settings, e.g. g_clock_24 (default g_lang, the language)",
                                          cmd_setting, nullptr) != 0) +
                    (console->add_command(self, "run", "<line>  run a console line and say what TSPE answered", cmd_run,
                                          nullptr) != 0);
        logf(TSPE_LOG_INFO, "%d console commands added", added);
    }
    profiles = (const tspe_profile_v1*)host->get_interface(TSPE_PROFILE_INTERFACE, TSPE_PROFILE_INTERFACE_V1);
    if (profiles) {
        profiles->on_profile(self, on_profile, nullptr);
        logf(TSPE_LOG_INFO, "profile service %s", profiles->available() ? "available" : "not available on this game");
    }
    logf(TSPE_LOG_INFO, "hello 1.%d loaded in %s %s", HELLO_MINOR, core->game(), core->game_version());
    return 0;
}

TSPE_PLUGIN_EXPORT void tspe_plugin_unload(void) {
    release_rtv();  // the only thing TSPE cannot clean for us: our own GPU objects
    logf(TSPE_LOG_INFO, "hello 1.%d unloading after %llu frames", HELLO_MINOR, frames);
}
