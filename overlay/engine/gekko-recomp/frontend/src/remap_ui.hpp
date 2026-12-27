// Built-in on-screen button remapper overlay (OpenGL ES 3.1).
// Open in-game by holding Select + L1 + R1 for 0.8s, or launch with --remap.
#pragma once

#include "controls_cfg.hpp"

#include <cstdint>
#include <functional>

namespace gcrt {

class RemapUi {
public:
    using Logger = std::function<void(const char*)>;

    void init(const ControlsConfig& active, bool by_label, bool open_on_start, Logger logger);

    // Call once per retrace on the guest/input thread with port 0's raw Gamepad state.
    // Returns true while the overlay owns input (game should receive neutral input).
    // When saved_out is set true, active_cfg was updated and saved to controls.cfg.
    // When exit_to_launcher_out is set true, the caller should flush saves and relaunch with --launcher.
    bool update(const starlet::host::Gamepad& raw_pad, std::uint64_t now_ns, ControlsConfig& active_cfg,
                bool& saved_out, bool& exit_to_launcher_out);

    bool is_open() const;

    // Call on the GL thread right before SDL_GL_SwapWindow. No-op when closed.
    void draw(int width, int height);

private:
    struct Snapshot;
    struct GlState;
};

} // namespace gcrt
