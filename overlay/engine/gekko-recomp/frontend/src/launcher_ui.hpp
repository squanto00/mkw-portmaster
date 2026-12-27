// Pre-boot fullscreen GLES 3.1 handheld launcher for Mario Kart Wii.
#pragma once

#include "controls_cfg.hpp"
#include "launcher_cfg.hpp"

#include <SDL.h>
#include <starlet/host/controllers.hpp>

#include <functional>
#include <string>

namespace gcrt {

enum class LauncherResult {
    play,
    prebuild,
    update,
    relaunch,
    quit,
};

struct LauncherOptions {
    std::string title;
    std::string game_dir;
    std::string disc_path;
    std::string disc_label;
    std::string saves_dir;
    std::string cache_dir;
    std::string version;
    std::size_t listed_shaders = 0;
    bool by_label = true;
    bool force_open = false;
    std::function<void(const char*)> logger;
};

// Runs the interactive launcher on the main/GL thread before booting the game.
// Updates launcher_cfg and controls_cfg in place (and saves any user edits to disk).
LauncherResult run_launcher(SDL_Window* window, starlet::host::Controllers& controllers,
                            const LauncherOptions& opts, LauncherConfig& launcher_cfg,
                            ControlsConfig& controls_cfg);

} // namespace gcrt
