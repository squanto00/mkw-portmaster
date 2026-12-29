// Pre-boot fullscreen GLES 3.1 handheld launcher for Mario Kart Wii.
#pragma once

#include "controls_cfg.hpp"
#include "disc_catalog.hpp"
#include "launcher_cfg.hpp"

#include <SDL.h>
#include <starlet/host/controllers.hpp>

#include <functional>
#include <string>

namespace gcrt {

enum class LauncherResult {
    play,
    prebuild,
    dump_region,
    dump_all_regions,
    update,
    relaunch,
    quit,
};

struct LauncherOptions {
    std::string title;
    std::string game_dir;
    std::string baserom_dir;
    std::string disc_path;
    std::string disc_label;
    std::string saves_dir;
    std::string saves_root;
    std::string cache_dir;
    std::string version;
    std::size_t listed_shaders = 0;
    bool by_label = true;
    bool force_open = false;
    BaseromScan baserom_scan;
    std::string* out_disc_path = nullptr;
    std::string* out_disc_id = nullptr;
    std::string* out_saves_dir = nullptr;
    std::string* out_dump_path = nullptr;
    std::function<void(const char*)> logger;
};

// Runs the interactive launcher on the main/GL thread before booting the game.
// Updates launcher_cfg and controls_cfg in place (and saves any user edits to disk).
LauncherResult run_launcher(SDL_Window* window, starlet::host::Controllers& controllers,
                            const LauncherOptions& opts, LauncherConfig& launcher_cfg,
                            ControlsConfig& controls_cfg);

} // namespace gcrt
