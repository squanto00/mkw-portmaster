// Persistent launcher settings (launcher.cfg) for Mario Kart Wii PortMaster build.
#pragma once

#include <string>

namespace gcrt {

struct LauncherConfig {
    bool show_launcher = true;   // Show launcher menu on boot (hold L1 at boot to force open)
    int render_scale = 100;      // Internal EFB scale percent: 50 (0.5x), 100 (1x), 150 (1.5x), 200 (2x)
    int draw_rate = 0;           // 0 = auto (60 FPS), 30 = cap rendered frames to 30 FPS
    int efb_height = 480;        // 480 or 456
    int queued_tasks = 0;        // 0 = auto/default, 1..4
    bool show_fps = false;       // Show in-game FPS counter (toggle: Select+D-Down / F3)
    bool shader_sync = false;    // Compile uncached shaders synchronously (no skipped draws/thumbnails)
    bool copy_sync = false;      // Diagnostic: GCRT_COPY_SYNC=1 (CPU texture copies; forces EFB=528)
    bool copy_diag = false;      // Diagnostic: GCRT_COPY_DIAG=1 (dump key EFB/copy PPMs to saves/diag)
    bool ios_trace = false;      // GCRT_IOS_TRACE=1
    std::string region = "auto"; // Active disc region: auto, RMCE01, RMCP01, RMCJ01, RMCK01
    std::string target = "mkw";  // Reserved for "mkw" vs future "retro_rewind"
    std::string path = "launcher.cfg";
};

LauncherConfig default_launcher_config();

// Load launcher.cfg into out (starting from defaults). Returns true if the file existed.
bool load_launcher_config(const std::string& path, LauncherConfig& out, std::string& warning);

// Atomically save launcher.cfg (writes path + ".tmp" then renames).
bool save_launcher_config(const std::string& path, const LauncherConfig& cfg, std::string& error);

} // namespace gcrt
