#include "tspe/tspe.h"
#include "tspe/tspe_ui.h"
#include "memory_scanner.h"

#include <atomic>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <thread>

namespace {

constexpr const char* kPluginId = "ats_weigh_sync";

struct TelemetrySnapshot {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    float heading_turns = 0.0f;
    float speed_mps = 0.0f;
    bool paused = true;
    bool has_placement = false;
    uint8_t raw_sign_state = 0; // 0 = fechado, 1 = aberto (ajustar apos x64dbg)
    bool has_sign_reading = false;
    int last_fine_amount = 0;
};

const tspe_core_v1* g_core = nullptr;
const tspe_input_v1* g_input = nullptr;
const tspe_ui_v1* g_ui = nullptr;
const tspe_telemetry_v1* g_telemetry = nullptr;
tspe_plugin* g_self = nullptr;

std::atomic<bool> g_running{false};
std::atomic<bool> g_visible{true};
std::atomic<uintptr_t> g_scale_base_ptr{0};
std::thread g_worker;

std::mutex g_state_mtx;
TelemetrySnapshot g_state;

tspe_handle g_draw_handle = 0;
tspe_handle g_pause_handle = 0;
tspe_handle g_placement_handle = 0;
tspe_handle g_speed_handle = 0;
tspe_handle g_fined_handle = 0;

void Logf(int level, const char* fmt, ...) {
    if (!g_core || !g_core->log || !g_self) return;
    char line[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(line, sizeof(line), fmt, args);
    va_end(args);
    g_core->log(g_self, level, line);
}

void OnPause(const tspe_pause_event* event, void*) {
    if (!event) return;
    std::lock_guard<std::mutex> lock(g_state_mtx);
    g_state.paused = (event->paused != 0);
}

void OnPlacement(const tspe_channel_event* event, void*) {
    if (!event || !event->value) return;
    const tspe_dplacement& p = event->value->value_dplacement;
    std::lock_guard<std::mutex> lock(g_state_mtx);
    g_state.x = p.position.x;
    g_state.y = p.position.y;
    g_state.z = p.position.z;
    g_state.heading_turns = p.orientation.heading;
    g_state.has_placement = true;
}

void OnSpeed(const tspe_channel_event* event, void*) {
    if (!event || !event->value) return;
    std::lock_guard<std::mutex> lock(g_state_mtx);
    g_state.speed_mps = event->value->value_float;
}

void OnFined(const tspe_gameplay_event* event, void*) {
    if (!event) return;
    int amount = 0;
    for (uint32_t i = 0; i < event->count; ++i) {
        const tspe_attribute& attr = event->attributes[i];
        if (strcmp(attr.name, "fine.amount") == 0 && attr.value.type == TSPE_VALUE_S32) {
            amount = attr.value.value_s32;
        }
    }
    std::lock_guard<std::mutex> lock(g_state_mtx);
    g_state.last_fine_amount = amount;
    Logf(TSPE_LOG_WARNING, "[weigh_sync] Multa detectada via gameplay event: %d", amount);
}

void MonitorLoop() {
    Logf(TSPE_LOG_INFO, "[weigh_sync] MonitorLoop iniciada.");

    while (g_running.load(std::memory_order_acquire)) {
        TelemetrySnapshot local;
        {
            std::lock_guard<std::mutex> lock(g_state_mtx);
            local = g_state;
        }

        uintptr_t base = g_scale_base_ptr.load(std::memory_order_acquire);
        if (!local.paused && local.has_placement && base != 0) {
            // Aqui voce filtra por distancia/heading ate a balanca oficial mais proxima
            // antes de ler a memoria do jogo.
            uintptr_t obj_addr = 0;
            uint8_t sign_state = 0;
            constexpr uintptr_t kOffsetSignState = 0x00; // substituir apos x64dbg

            if (Mem::SafeRead<uintptr_t>(base, obj_addr) && obj_addr != 0 &&
                Mem::SafeRead<uint8_t>(obj_addr + kOffsetSignState, sign_state)) {
                std::lock_guard<std::mutex> lock(g_state_mtx);
                g_state.raw_sign_state = sign_state;
                g_state.has_sign_reading = true;
            }
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(150));
    }

    Logf(TSPE_LOG_INFO, "[weigh_sync] MonitorLoop encerrada.");
}

void DrawOverlay(const tspe_frame* /*frame*/, void*) {
    if (!g_visible.load(std::memory_order_acquire)) return;

    TelemetrySnapshot snap;
    {
        std::lock_guard<std::mutex> lock(g_state_mtx);
        snap = g_state;
    }

    // Aplique theme::push() / theme::pop() e desenhe o aviso usando `snap`.
    (void)snap;
}

void CleanupWorker() {
    g_running.store(false, std::memory_order_release);
    if (g_worker.joinable()) {
        g_worker.join();
    }
}

void ResetState() {
    g_core = nullptr;
    g_input = nullptr;
    g_ui = nullptr;
    g_telemetry = nullptr;
    g_self = nullptr;
    g_draw_handle = 0;
    g_pause_handle = 0;
    g_placement_handle = 0;
    g_speed_handle = 0;
    g_fined_handle = 0;
}

tspe_plugin_info g_info{
    sizeof(tspe_plugin_info),
    kPluginId,
    "ATS Weigh Station Sync",
    TSPE_MAKE_VERSION(0, 1, 0),
    TSPE_MAKE_VERSION(1, 1, 0),
    0
};

} // namespace

TSPE_PLUGIN_EXPORT const tspe_plugin_info* tspe_plugin_query(void) {
    return &g_info;
}

TSPE_PLUGIN_EXPORT int tspe_plugin_load(const tspe_host* host) {
    if (!host || !host->get_interface || !host->self) return 1;

    g_self = host->self;
    g_core = static_cast<const tspe_core_v1*>(
        host->get_interface(TSPE_CORE_INTERFACE, TSPE_CORE_INTERFACE_V1));
    g_input = static_cast<const tspe_input_v1*>(
        host->get_interface(TSPE_INPUT_INTERFACE, TSPE_INPUT_INTERFACE_V1));
    g_ui = static_cast<const tspe_ui_v1*>(
        host->get_interface(TSPE_UI_INTERFACE, TSPE_UI_INTERFACE_V1));
    g_telemetry = static_cast<const tspe_telemetry_v1*>(
        host->get_interface(TSPE_TELEMETRY_INTERFACE, TSPE_TELEMETRY_INTERFACE_V1));

    if (!g_core || !g_ui) {
        ResetState();
        return 2;
    }

    if (g_ui->imgui_version_num != TSPE_UI_IMGUI_VERSION_NUM) {
        Logf(TSPE_LOG_ERROR, "[weigh_sync] Versao ImGui incompativel.");
        ResetState();
        return 3;
    }

    if (g_telemetry && g_telemetry->available && g_telemetry->available()) {
        const uint32_t no_idx = TSPE_CHANNEL_NO_INDEX;
        g_pause_handle = g_telemetry->on_pause(g_self, OnPause, nullptr);
        g_placement_handle = g_telemetry->on_channel(
            g_self, "truck.world.placement", no_idx, TSPE_VALUE_DPLACEMENT, 0, OnPlacement, nullptr);
        g_speed_handle = g_telemetry->on_channel(
            g_self, "truck.speed", no_idx, TSPE_VALUE_FLOAT, 0, OnSpeed, nullptr);
        g_fined_handle = g_telemetry->on_gameplay(g_self, "player.fined", OnFined, nullptr);
    } else {
        Logf(TSPE_LOG_WARNING, "[weigh_sync] Telemetria TSPE indisponivel nesta versao do jogo.");
    }

    g_running.store(true, std::memory_order_release);
    try {
        g_worker = std::thread(MonitorLoop);
    } catch (...) {
        g_running.store(false, std::memory_order_release);
        ResetState();
        return 4;
    }

    g_draw_handle = g_ui->on_draw(g_self, DrawOverlay, nullptr);
    if (g_draw_handle == 0) {
        CleanupWorker();
        ResetState();
        return 5;
    }

    Logf(TSPE_LOG_INFO, "[weigh_sync] Plugin carregado (%s %s).",
         g_core->game(), g_core->game_version());
    return 0;
}

TSPE_PLUGIN_EXPORT void tspe_plugin_unload(void) {
    CleanupWorker();
    ResetState();
}
