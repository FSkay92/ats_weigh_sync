// Example TSPE plugin with a UI.
//   - Ctrl+Shift+H opens and closes a window. The key is hidden from the game. The player can
//     change it in the window with TSPE's ready-made key field (tspe.ui hotkey_field), or with
//     a widget drawn by the plugin itself on TSPE's picker (tspe.ui hotkey_picker).
//   - While the window is open, the plugin captures mouse and keyboard: the game sees none of it,
//     and the game's own cursor (the menu arrow) drives the window, as with the game's console.
//   - While the window is open, a small status box shows too: two windows of one plugin (and, with
//     other UI plugins, windows of several plugins) living in one ImGui context.
//   - "drag me far": a drag field that keeps going when the cursor reaches the screen edge.
//   - Fonts: the window uses Segoe UI (Windows' own font) at 18 px, and its bold at 22 px for a
//     heading, asked for at load. Without them (another game version) it uses the game's font.
#include <windows.h>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include "tspe/tspe_ui.h"

static const tspe_core_v1* core;
static const tspe_input_v1* input;
static const tspe_ui_v1* ui;
static tspe_plugin* self;

static bool open;
static tspe_handle capture;
static float value = 0.5f;
static float far_value = 0.0f;
static bool checked = true;
static char text[64] = "type here";
static int clicks;
static int font_body = -1, font_heading = -1;  // ids from ui->add_font
static void on_hotkey(const tspe_hotkey_event*, void*);
// The window's hotkey. A real plugin saves vk and modifiers and passes them back at the next load.
static tspe_ui_hotkey hotkey = {sizeof(tspe_ui_hotkey), 'H', TSPE_KEY_CTRL | TSPE_KEY_SHIFT, on_hotkey, nullptr};
static bool has_hotkey_field() {
    return ui->struct_size >= offsetof(tspe_ui_v1, hotkey_field) + sizeof(ui->hotkey_field);
}

static int add_font(const char* file, float size) {
    if (ui->struct_size < offsetof(tspe_ui_v1, font) + sizeof(ui->font)) return -1;  // an older TSPE
    tspe_ui_font_desc d = {sizeof(tspe_ui_font_desc), file, size, TSPE_UI_GLYPHS_LATIN};
    return ui->add_font(self, &d);
}
static ImFont* font(int id) { return id >= 0 ? ui->font(id) : nullptr; }

static void set_open(bool v) {
    if (v == open) return;
    open = v;
    if (open) {
        capture = input->capture(self, TSPE_CAPTURE_MOUSE | TSPE_CAPTURE_KEYBOARD);
    } else if (capture) {
        core->unregister(self, capture);
        capture = 0;
    }
    core->log(self, TSPE_LOG_INFO, open ? "window opened, input captured" : "window closed, input released");
}

static void on_hotkey(const tspe_hotkey_event*, void*) { set_open(!open); }

// The same hotkey with a look of our own (tspe.ui hotkey_picker): TSPE does everything a key
// field does, we only draw. Here: a pill that pulses while it waits, the message to its right.
static void draw_own_hotkey_widget() {
    if (ui->struct_size < offsetof(tspe_ui_v1, hotkey_picker) + sizeof(ui->hotkey_picker)) return;
    tspe_ui_hotkey_state s = {sizeof(tspe_ui_hotkey_state)};
    ui->hotkey_picker(self, "own look", &hotkey, TSPE_UI_HOTKEY_KEEP, nullptr, &s);

    const char* text = s.waiting ? s.waiting_text : s.key_text;
    float pulse = s.waiting ? 0.55f + 0.45f * (float)sin(ImGui::GetTime() * 6.0) : 1.0f;
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 12.0f);
    ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.15f, 0.45f, 0.25f, pulse));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.20f, 0.55f, 0.30f, 1.0f));
    char shown[160];
    snprintf(shown, sizeof(shown), "> %s##own", text);
    bool clicked = ImGui::Button(shown);
    bool hovered = ImGui::IsItemHovered();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar();
    if (s.message[0]) {
        ImGui::SameLine();
        ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.2f, 1.0f), "%s", s.message);
    }
    if (clicked && !s.waiting)
        ui->hotkey_picker(self, "own look", &hotkey, TSPE_UI_HOTKEY_START, nullptr, &s);
    else if (s.waiting && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !hovered)
        ui->hotkey_picker(self, "own look", &hotkey, TSPE_UI_HOTKEY_CANCEL, nullptr, &s);
    else if (s.result == TSPE_UI_HOTKEY_CHANGED)
        core->log(self, TSPE_LOG_INFO, "new hotkey chosen with our own widget");
}

static void draw(const tspe_frame* f, void*) {
    // Nothing on screen until the player opens the window: a plugin should not draw all the time
    // unless that is its job.
    if (!open) return;
    // The game's ImGui units, not back-buffer pixels: the game scales its ImGui to the screen.
    ImGui::SetNextWindowPos(ImVec2(ImGui::GetIO().DisplaySize.x - 260, 20), ImGuiCond_Always);
    ImGui::SetNextWindowBgAlpha(0.6f);
    ImGui::Begin("hello_ui status", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoInputs |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
    ImGui::Text("TSPE hello_ui - its hotkey closes it");
    ImGui::Text("frame %llu", (unsigned long long)f->index);
    ImGui::End();

    ImGui::SetNextWindowSize(ImVec2(420, 0), ImGuiCond_FirstUseEver);
    bool keep = true;
    ImFont* body = font(font_body);
    if (body) ImGui::PushFont(body);
    if (ImGui::Begin("Hello from TSPE", &keep)) {
        if (ImFont* heading = font(font_heading)) {
            ImGui::PushFont(heading);
            ImGui::TextUnformatted("Olá, caminhoneiro!");
            ImGui::PopFont();
        }
        ImGui::TextWrapped("This window belongs to the hello_ui plugin. The game does not see your mouse or keyboard "
                           "while it is open.");
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextWrapped(body ? "Font: Segoe UI (Windows), from TSPE's font service. Ação, coração, Größe, Łódź."
                                : "Font: the game's (Segoe UI not available).");
        ImGui::PopStyleColor();
        ImGui::SliderFloat("value", &value, 0.0f, 1.0f);
        // A drag field that keeps going past the screen edge (tspe.ui hold_cursor).
        ImGui::DragFloat("drag me far", &far_value, 1.0f);
        if (ImGui::IsItemActive() && ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
            ui->struct_size >= offsetof(tspe_ui_v1, hold_cursor) + sizeof(ui->hold_cursor))
            ui->hold_cursor(self);
        ImGui::Checkbox("a checkbox", &checked);
        ImGui::InputText("text", text, sizeof(text));
        // The hotkey that opens and closes this window, chosen by the player. TSPE does the rest:
        // the other hotkeys pause while it waits, a key in use or one that types text is refused
        // (red border, the reason under it), the old key stays.
        // Options: a line always kept for the message, so nothing moves when one appears.
        tspe_ui_hotkey_options opt = {sizeof(tspe_ui_hotkey_options)};
        opt.flags = TSPE_UI_HOTKEY_KEEP_MESSAGE_LINE;
        if (has_hotkey_field() && ui->hotkey_field(self, "open / close", &hotkey, &opt) == TSPE_UI_HOTKEY_CHANGED)
            core->log(self, TSPE_LOG_INFO, "new hotkey chosen (a real plugin saves it here)");
        draw_own_hotkey_widget();
        if (ImGui::Button("Click me")) {
            ++clicks;
            char line[64];
            snprintf(line, sizeof(line), "button clicked (%d)", clicks);
            core->log(self, TSPE_LOG_INFO, line);
        }
        ImGui::SameLine();
        ImGui::Text("clicks: %d", clicks);
        if (ImGui::Button("Close")) keep = false;
    }
    ImGui::End();
    if (body) ImGui::PopFont();
    if (!keep) set_open(false);
}

static const tspe_plugin_info info = {
    sizeof(tspe_plugin_info), "hello_ui", "Hello UI (TSPE example)", TSPE_MAKE_VERSION(1, 0, 0), TSPE_VERSION, 0,
};

TSPE_PLUGIN_EXPORT const tspe_plugin_info* tspe_plugin_query(void) { return &info; }

TSPE_PLUGIN_EXPORT int tspe_plugin_load(const tspe_host* host) {
    self = host->self;
    core = (const tspe_core_v1*)host->get_interface(TSPE_CORE_INTERFACE, TSPE_CORE_INTERFACE_V1);
    input = (const tspe_input_v1*)host->get_interface(TSPE_INPUT_INTERFACE, TSPE_INPUT_INTERFACE_V1);
    ui = (const tspe_ui_v1*)host->get_interface(TSPE_UI_INTERFACE, TSPE_UI_INTERFACE_V1);
    if (!core || !input || !ui) return 1;
    if (ui->imgui_version_num != TSPE_UI_IMGUI_VERSION_NUM) {
        core->log(self, TSPE_LOG_ERROR, "built against another Dear ImGui version than TSPE's UI module");
        return 2;
    }
    open = false;
    capture = 0;
    hotkey.handle = 0;  // a reload starts fresh: TSPE removed the old registration
    bool ok = has_hotkey_field() ? ui->hotkey_set(self, &hotkey) != 0
                                 : input->add_hotkey(self, 'H', TSPE_KEY_CTRL | TSPE_KEY_SHIFT, on_hotkey, nullptr) != 0;
    if (!ok) core->log(self, TSPE_LOG_WARNING, "its hotkey was refused: the player can choose another in the window");
    ui->on_draw(self, draw, nullptr);
    font_body = add_font("segoeui.ttf", 18);
    font_heading = add_font("segoeuib.ttf", 22);
    core->log(self, TSPE_LOG_INFO, "hello_ui loaded");
    return 0;
}

TSPE_PLUGIN_EXPORT void tspe_plugin_unload(void) {
    // The capture and the hotkey are removed by TSPE; nothing of ours to free.
    core->log(self, TSPE_LOG_INFO, core->game_exiting() ? "unloading: game exit" : "unloading");
}
