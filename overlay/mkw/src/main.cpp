// Mario Kart Wii (USA RMCE01 / PAL RMCP01 / NTSC-J RMCJ01) on gekko-recomp + Starlet.
// Built for Linux AArch64 handhelds (MiniLoong Pocket 1 / RK3566 / dArkOS PortMaster).
// Game metadata and offline IOS behavior cross-referenced with patchzyy/WiiCompiled.
#include "gcrt/frontend.hpp"

#include <cstdlib>

namespace {

int env_int(const char* name, int fallback, int min_val, int max_val) {
    const char* s = std::getenv(name);
    if (!s || !*s) return fallback;
    char* end = nullptr;
    const long v = std::strtol(s, &end, 10);
    if (end == s || v < min_val || v > max_val) return fallback;
    return static_cast<int>(v);
}

} // namespace

int main(int argc, char** argv) {
    gcrt::GameInfo game{};
    game.title = "Mario Kart Wii";
    // RMCE01/RMCP01/RMCJ01/RMCK01 use 480-row/456-row EFB modes; 480 covers both without clipping.
    game.efb_height = env_int("MKW_EFB_HEIGHT", 480, 240, 528);
    // Automatic discovery scans main.dol plus disc REL modules (StaticR.rel) and
    // translates StaticR.rel when OSLink runs via OSNotifyLink.
    game.symbols = nullptr;
    game.config = "mkw.cfg";
    game.disc_name = "Mario Kart Wii (USA / PAL / JPN / KOR)";
    // Match Nintendo-labeled face buttons (A east, B south, X north, Y west) with L/R triggers.
    game.controls = gcrt::Controls::gamecube_by_label;

    const int draw_rate = env_int("MKW_DRAW_RATE", env_int("TEST_DRAW_RATE", 0, 0, 120), 0, 120);
    game.draw_rate = static_cast<unsigned>(draw_rate);

    const int queued = env_int("MKW_QUEUED_TASKS", 0, 0, 16);
    game.queued_tasks = static_cast<unsigned>(queued);
    game.enable_launcher = true;

    return gcrt::run_frontend(game, argc, argv);
}
