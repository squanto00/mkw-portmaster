#include "launcher_ui.hpp"
#include "rksys_edit.hpp"
#include "ui_draw.hpp"

#include <starlet/host/pad.hpp>
#include <starlet/host/quit.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace gcrt {
namespace {

using starlet::host::bit;
using starlet::host::Gamepad;
using starlet::host::Input;
using ui::Color;
using ui::push_border;
using ui::push_quad;
using ui::push_text;
using ui::Vertex;

enum class Screen {
    home,
    regions,
    controls,
    licenses,
    rename_license,
    import_mii,
    settings,
    input_test,
    updating,
};

enum class UpdatePhase {
    checking,
    crashed,
    pitstop_clear,
};

// Home rows.
constexpr int kHomePlay = 0;
constexpr int kHomeRegions = 1;
constexpr int kHomeRetro = 2;
constexpr int kHomeControls = 3;
constexpr int kHomeLicenses = 4;
constexpr int kHomePrebuild = 5;
constexpr int kHomeSettings = 6;
constexpr int kHomeUpdate = 7;
constexpr int kHomeTest = 8;
constexpr int kHomeQuit = 9;
constexpr int kHomeCount = 10;

// Regions / Discs rows (0..3 correspond to kKnownRegions).
constexpr int kRegSlots = 4;
constexpr int kRegDumpAll = 4;
constexpr int kRegDumpSelected = 5;
constexpr int kRegRescan = 6;
constexpr int kRegBack = 7;
constexpr int kRegCount = 8;

// Controls rows.
constexpr int kCtrlButtons = 12;
constexpr int kCtrlDpadStick = 12;
constexpr int kCtrlDeadzone = 13;
constexpr int kCtrlLAnalog = 14;
constexpr int kCtrlRAnalog = 15;
constexpr int kCtrlPresetDefault = 16;
constexpr int kCtrlPresetComfort = 17;
constexpr int kCtrlSave = 18;
constexpr int kCtrlCancel = 19;
constexpr int kCtrlCount = 20;

// Settings rows.
constexpr int kSetDrawRate = 0;
constexpr int kSetRenderQuality = 1;
constexpr int kSetEfbHeight = 2;
constexpr int kSetQueue = 3;
constexpr int kSetShowFps = 4;
constexpr int kSetShaderSync = 5;
constexpr int kSetCopySync = 6;
constexpr int kSetCopyDiag = 7;
constexpr int kSetIosTrace = 8;
constexpr int kSetShowLauncher = 9;
constexpr int kSetSave = 10;
constexpr int kSetReset = 11;
constexpr int kSetCancel = 12;
constexpr int kSetCount = 13;

constexpr int kOskRows = 6; // 5 character rows + 1 action row
constexpr int kOskCols = 9;
constexpr int kOskActionCount = 5;
constexpr const char* kOskGrid[5][kOskCols] = {
    {"A", "B", "C", "D", "E", "F", "G", "H", "I"},
    {"J", "K", "L", "M", "N", "O", "P", "Q", "R"},
    {"S", "T", "U", "V", "W", "X", "Y", "Z", "0"},
    {"1", "2", "3", "4", "5", "6", "7", "8", "9"},
    {"-", "_", ".", "!", "?", "&", "+", ",", "SPC"},
};
constexpr const char* kOskActions[kOskActionCount] = {"abc", "DEL", "CLR", "SAVE", "CANCEL"};

const int kRenderScales[4] = {50, 100, 150, 200};

int scale_index_of(int pct) {
    for (int i = 0; i < 4; ++i)
        if (kRenderScales[i] == pct) return i;
    return 1;
}

std::string render_quality_label(int pct, int efb_h) {
    int num = 1, den = 1;
    const char* tag = "1X";
    switch (pct) {
    case 50:  num = 1; den = 2; tag = "0.5X"; break;
    case 150: num = 3; den = 2; tag = "1.5X"; break;
    case 200: num = 2; den = 1; tag = "2X"; break;
    default:  num = 1; den = 1; tag = "1X"; break;
    }
    char buf[40];
    std::snprintf(buf, sizeof buf, "%s (%dx%d)", tag, 640 * num / den, efb_h * num / den);
    return buf;
}

const char* kCtrlNames[kCtrlButtons] = {
    "A (GAS)",   "B (BRAKE)", "X",        "Y",
    "L (ITEM)",  "R (DRIFT)", "Z",        "START",
    "D-UP(TRK)", "D-DOWN",    "D-LEFT",   "D-RIGHT",
};

constexpr std::uint64_t kBindTimeoutNs = 3000000000ull;
constexpr std::uint64_t kRepeatDelayNs = 340000000ull;
constexpr std::uint64_t kRepeatRateNs = 110000000ull;
constexpr std::uint64_t kTestExitHoldNs = 600000000ull;

std::uint64_t steady_ns() {
    using namespace std::chrono;
    return duration_cast<nanoseconds>(steady_clock::now().time_since_epoch()).count();
}

std::string basename_of(const std::string& p) {
    const std::size_t slash = p.find_last_of("/\\");
    return slash == std::string::npos ? p : p.substr(slash + 1);
}

std::string trunc_str(std::string s, std::size_t max_len) {
    if (s.size() > max_len) {
        if (max_len > 3) s = s.substr(0, max_len - 3) + "...";
        else s.resize(max_len);
    }
    return s;
}

std::string upper_trunc(std::string s, std::size_t max_len) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return (c >= 'a' && c <= 'z') ? char(c - 'a' + 'A') : char(c);
    });
    return trunc_str(std::move(s), max_len);
}

std::string consume_launcher_status(const std::string& game_dir = {}) {
    const std::string path = game_dir.empty() ? ".launcher_status.txt" : (game_dir + "/.launcher_status.txt");
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return {};
    char buf[160] = {};
    const std::size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
    std::fclose(f);
    std::remove(path.c_str());
    std::string s(buf, n);
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
    return s;
}

void push_checkered_bar(std::vector<Vertex>& verts, float x, float y, float w, float h, float sq,
                        const Color& a, const Color& b) {
    if (sq <= 1.0f || w <= 0.0f || h <= 0.0f) return;
    const int cols = std::max(1, int(std::ceil(w / sq)));
    const int rows = std::max(1, int(std::ceil(h / sq)));
    for (int r = 0; r < rows; ++r) {
        const float ry = y + float(r) * sq;
        const float rh = std::min(sq, y + h - ry);
        for (int c = 0; c < cols; ++c) {
            const float rx = x + float(c) * sq;
            const float rw = std::min(sq, x + w - rx);
            push_quad(verts, rx, ry, rw, rh, ((r + c) & 1) ? b : a);
        }
    }
}

int run_updater_subprocess(const std::string& game_dir, std::string& output_out) {
    output_out.clear();
    const std::string dir = game_dir.empty() ? "." : game_dir;
    const std::string script = dir + "/helpers/updater.py";
    if (::access(script.c_str(), R_OK) != 0) {
        output_out = "updater: missing " + script + "\n";
        return 127;
    }
    int fds[2] = {-1, -1};
    if (::pipe(fds) != 0) {
        output_out = "updater: pipe failed\n";
        return -1;
    }
    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(fds[0]);
        ::close(fds[1]);
        output_out = "updater: fork failed\n";
        return -1;
    }
    if (pid == 0) {
        ::close(fds[0]);
        ::dup2(fds[1], STDOUT_FILENO);
        ::dup2(fds[1], STDERR_FILENO);
        ::close(fds[1]);
        char* const argv[] = {
            const_cast<char*>("python3"),
            const_cast<char*>(script.c_str()),
            const_cast<char*>("--gamedir"),
            const_cast<char*>(dir.c_str()),
            const_cast<char*>("--update"),
            nullptr,
        };
        ::execvp("python3", argv);
        ::_exit(127);
    }
    ::close(fds[1]);
    char buf[512];
    for (;;) {
        const ssize_t n = ::read(fds[0], buf, sizeof buf);
        if (n <= 0) break;
        output_out.append(buf, static_cast<std::size_t>(n));
    }
    ::close(fds[0]);
    int st = 0;
    if (::waitpid(pid, &st, 0) < 0) return -1;
    return WIFEXITED(st) ? WEXITSTATUS(st) : -1;
}

const char* dpad_mode_str(DpadStickMode m) {
    switch (m) {
    case DpadStickMode::on: return "ON (SEL=DPAD)";
    case DpadStickMode::off: return "OFF";
    default: return "AUTO";
    }
}

const char* analog_mode_str(AnalogMode m) {
    switch (m) {
    case AnalogMode::full: return "FULL (255)";
    case AnalogMode::axis: return "AXIS ONLY";
    default: return "AUTO";
    }
}

std::string format_labels(std::uint32_t mask) {
    std::string out;
    for (unsigned i = 0; i <= unsigned(Input::right_trigger); ++i) {
        if ((mask & (1u << i)) == 0) continue;
        if (!out.empty()) out += "+";
        out += input_label(Input(i));
    }
    return out.empty() ? "NONE" : out;
}

std::uint32_t raw_mask(const Gamepad& pad, std::int16_t threshold) {
    if (!pad.connected) return 0;
    std::uint32_t m = 0;
    for (unsigned i = 0; i <= unsigned(Input::right_trigger); ++i)
        if (starlet::host::pressed(pad, Input(i), threshold)) m |= (1u << i);
    return m;
}

struct KbNav {
    bool up = false, down = false, left = false, right = false;
    bool confirm = false, back = false, clear = false;
    bool any() const { return up || down || left || right || confirm || back || clear; }
};

KbNav read_kb_nav() {
    const Uint8* k = SDL_GetKeyboardState(nullptr);
    KbNav kb;
    kb.up = k[SDL_SCANCODE_UP] || k[SDL_SCANCODE_W];
    kb.down = k[SDL_SCANCODE_DOWN] || k[SDL_SCANCODE_S];
    kb.left = k[SDL_SCANCODE_LEFT] || k[SDL_SCANCODE_A];
    kb.right = k[SDL_SCANCODE_RIGHT] || k[SDL_SCANCODE_D];
    kb.confirm = k[SDL_SCANCODE_RETURN] || k[SDL_SCANCODE_Z];
    kb.back = k[SDL_SCANCODE_ESCAPE] || k[SDL_SCANCODE_X];
    kb.clear = k[SDL_SCANCODE_BACKSPACE] || k[SDL_SCANCODE_C];
    return kb;
}

void apply_comfort_preset(ControlsConfig& cfg, bool by_label) {
    const std::string path = cfg.path;
    cfg = default_controls_config(by_label);
    cfg.path = path;
    cfg.mapping.l = bit(Input::left_shoulder);
    cfg.mapping.r = bit(Input::right_shoulder);
    cfg.mapping.z = bit(Input::right_trigger);
    cfg.mapping.up = bit(Input::dpad_up) | bit(Input::west);
    apply_controls_derived(cfg);
}

} // namespace

LauncherResult run_launcher(SDL_Window* window, starlet::host::Controllers& controllers,
                            const LauncherOptions& opts, LauncherConfig& launcher_cfg,
                            ControlsConfig& controls_cfg) {
    auto say = [&](const std::string& s) {
        if (opts.logger) opts.logger(s.c_str());
    };

    // Multi-region disc & save state (backward-compatible with single-disc callers).
    const std::string saves_root = opts.saves_root.empty() ? opts.saves_dir : opts.saves_root;
    const std::string baserom_dir = opts.baserom_dir.empty()
                                        ? resolve_baserom_dir(opts.game_dir, opts.disc_path)
                                        : opts.baserom_dir;
    BaseromScan scan = opts.baserom_scan;
    if (scan.baserom_dir.empty()) scan.baserom_dir = baserom_dir;
    if (scan.discs.empty() && (!opts.disc_path.empty() || !baserom_dir.empty())) {
        scan = scan_baserom_discs(baserom_dir, opts.cache_dir, opts.disc_path);
    }

    std::string active_disc = opts.disc_path;
    std::string active_id;
    std::string active_label = opts.disc_label;
    std::string active_saves_dir = opts.saves_dir;
    bool active_cached = false;

    auto write_outputs = [&] {
        if (opts.out_disc_path) *opts.out_disc_path = active_disc;
        if (opts.out_disc_id) *opts.out_disc_id = active_id;
        if (opts.out_saves_dir) *opts.out_saves_dir = active_saves_dir;
    };
    auto sync_active = [&] {
        if (const DiscEntry* sel = select_active_disc(scan, launcher_cfg.region, active_disc)) {
            active_disc = sel->path;
            active_id = sel->id;
            active_label = format_disc_badge(sel->id);
            active_cached = sel->cached;
        }
        if (!saves_root.empty() && !active_id.empty()) {
            active_saves_dir = resolve_region_saves_dir(saves_root, active_id, false);
        }
        write_outputs();
    };
    auto count_found_regions = [&] {
        int found = 0;
        for (const auto& r : kKnownRegions) {
            for (const auto& d : scan.discs) {
                if (d.id == r.id) {
                    ++found;
                    break;
                }
            }
        }
        return found;
    };
    auto count_uncached_discs = [&] {
        int n = 0;
        for (const auto& d : scan.discs) {
            if (!d.cached) ++n;
        }
        return n;
    };
    auto first_disc_for_region = [&](int r) -> const DiscEntry* {
        if (r < 0 || r >= int(kKnownRegions.size())) return nullptr;
        const char* want = kKnownRegions[std::size_t(r)].id;
        // Prefer currently active disc if it belongs to this region.
        for (const auto& d : scan.discs) {
            if (d.id == want && d.path == active_disc) return &d;
        }
        for (const auto& d : scan.discs) {
            if (d.id == want) return &d;
        }
        return nullptr;
    };
    sync_active();

    // Allow skipping the launcher unless --launcher or L1 is held at boot.
    controllers.update();
    Gamepad boot_pad = controllers.state(0);
    const std::uint32_t boot_mask = raw_mask(boot_pad, controls_cfg.trigger_threshold);
    if (!opts.force_open && !launcher_cfg.show_launcher && (boot_mask & bit(Input::left_shoulder)) == 0) {
        say("Launcher: skipped (show_launcher = off; hold L1 at boot to open)\n");
        return LauncherResult::play;
    }

    say("Launcher: opened\n");

    ui::Canvas canvas;
    canvas.ensure(opts.logger);

    Screen screen = Screen::home;
    int home_sel = 0;
    int reg_sel = 0;
    int ctrl_sel = 0;
    int ctrl_scroll = 0;
    int set_sel = 0;

    ControlsConfig ctrl_draft = controls_cfg;
    LauncherConfig set_draft = launcher_cfg;

    RksysFile rksys;
    RksysStatus rksys_status = RksysStatus::not_found;
    std::string rksys_err;
    int lic_sel = 0;
    int edit_slot = -1;
    std::string name_buf;
    int osk_row = 0;
    int osk_col = 0;
    bool osk_lower = false;
    std::vector<MiiImportEntry> mii_entries;
    int mii_sel = 0;
    int mii_scroll = 0;
    int mii_link_slot = -1; // -1 = RFL_DB.dat only, 0..3 = also link to License 1..4
    std::string mii_dir;

    bool binding = false;
    bool bind_wait_release = false;
    std::uint64_t bind_deadline_ns = 0;

    std::string status = consume_launcher_status(opts.game_dir);
    std::uint64_t status_until_ns = status.empty() ? 0 : (steady_ns() + 6000000000ull);
    auto set_status = [&](const std::string& msg, std::uint64_t now, std::uint64_t dur_ns = 2000000000ull) {
        status = msg;
        status_until_ns = now + dur_ns;
    };

    bool test_hold_active = false;
    std::uint64_t test_hold_start = 0;

    UpdatePhase update_phase = UpdatePhase::checking;
    std::string update_detail;
    std::uint64_t update_start_ns = 0;
    std::uint64_t update_phase_until_ns = 0;
    std::thread updater_thread;
    std::atomic<bool> updater_running{false};
    std::atomic<bool> updater_done{false};
    int updater_rc = 0;
    std::string updater_output;

    std::uint32_t prev_pad_bits = boot_mask;
    KbNav prev_kb{};
    bool wait_initial_release = (boot_mask != 0);
    int repeat_dir = 0;
    std::uint64_t repeat_next_ns = 0;

    bool running = true;
    LauncherResult result = LauncherResult::quit;

    auto wait_all_released = [&](std::uint64_t max_ms) {
        const std::uint64_t end = steady_ns() + max_ms * 1000000ull;
        while (steady_ns() < end) {
            SDL_Event ev;
            while (SDL_PollEvent(&ev)) {
                if (ev.type == SDL_QUIT) return;
            }
            controllers.update();
            const std::uint32_t m = raw_mask(controllers.state(0), controls_cfg.trigger_threshold);
            if (m == 0 && !read_kb_nav().any()) return;
            SDL_Delay(16);
        }
    };

    while (running) {
        const std::uint64_t now = steady_ns();
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT && !updater_running.load(std::memory_order_acquire)) {
                result = LauncherResult::quit;
                running = false;
            }
        }
        if (starlet::host::quit_requested() && !updater_running.load(std::memory_order_acquire)) {
            result = LauncherResult::quit;
            running = false;
        }
        if (!running) break;

        controllers.update();
        const Gamepad raw_pad = controllers.state(0);
        const std::uint32_t pad_bits = raw_mask(raw_pad, controls_cfg.trigger_threshold);
        const KbNav kb = read_kb_nav();
        const bool kb_enabled = !(screen == Screen::controls && binding) && screen != Screen::input_test;

        if (wait_initial_release) {
            if (pad_bits == 0 && (!kb_enabled || !kb.any())) wait_initial_release = false;
            prev_pad_bits = pad_bits;
            prev_kb = kb;
        }
        const std::uint32_t pad_pressed = wait_initial_release ? 0u : (pad_bits & ~prev_pad_bits);
        prev_pad_bits = pad_bits;

        const MenuNav nav = menu_nav_from_config(controls_cfg);
        const bool held_up = ((pad_bits & nav.up) != 0) || (kb_enabled && kb.up);
        const bool held_down = ((pad_bits & nav.down) != 0) || (kb_enabled && kb.down);
        const bool press_confirm = !wait_initial_release &&
            (((pad_pressed & nav.confirm) != 0) || (kb_enabled && kb.confirm && !prev_kb.confirm));
        const bool press_back = !wait_initial_release &&
            (((pad_pressed & nav.back) != 0) || (kb_enabled && kb.back && !prev_kb.back));
        const bool press_clear = !wait_initial_release &&
            (((pad_pressed & nav.clear) != 0) || (kb_enabled && kb.clear && !prev_kb.clear));
        const bool press_save = !wait_initial_release && ((pad_pressed & nav.save) != 0);
        const bool press_left = !wait_initial_release &&
            (((pad_pressed & nav.left) != 0) || (kb_enabled && kb.left && !prev_kb.left));
        const bool press_right = !wait_initial_release &&
            (((pad_pressed & nav.right) != 0) || (kb_enabled && kb.right && !prev_kb.right));
        prev_kb = kb;

        if (status_until_ns && now >= status_until_ns) {
            status.clear();
            status_until_ns = 0;
        }

        // Update input & menu logic.
        auto select_disc_and_save = [&](const DiscEntry& chosen) {
            launcher_cfg.region = chosen.region_key;
            active_disc = chosen.path;
            active_id = chosen.id;
            active_label = format_disc_badge(chosen.id);
            active_cached = chosen.cached;
            if (!saves_root.empty() && !active_id.empty()) {
                active_saves_dir = resolve_region_saves_dir(saves_root, active_id, false);
            }
            write_outputs();
            std::string err;
            if (!save_launcher_config(launcher_cfg.path, launcher_cfg, err)) {
                say("Launcher: region save failed: " + err + "\n");
                set_status("REGION SWITCHED (CFG SAVE FAILED)", now, 2200000000ull);
            } else {
                say("Launcher: active region set to " + active_label + " (" + chosen.rel_path + ")\n");
                set_status("SWITCHED TO " + active_label, now, 2000000000ull);
            }
        };

        if (screen == Screen::home) {
            const int dir = (held_down ? 1 : 0) - (held_up ? 1 : 0);
            if (dir != 0 && !wait_initial_release) {
                if (dir != repeat_dir) {
                    repeat_dir = dir;
                    repeat_next_ns = now + kRepeatDelayNs;
                    home_sel = (home_sel + dir + kHomeCount) % kHomeCount;
                } else if (now >= repeat_next_ns) {
                    repeat_next_ns = now + kRepeatRateNs;
                    home_sel = (home_sel + dir + kHomeCount) % kHomeCount;
                }
            } else {
                repeat_dir = 0;
            }
            const int lr = (press_right ? 1 : 0) - (press_left ? 1 : 0);
            if (lr != 0 && (home_sel == kHomePlay || home_sel == kHomeRegions) && scan.discs.size() > 1) {
                int cur = 0;
                for (std::size_t i = 0; i < scan.discs.size(); ++i) {
                    if (scan.discs[i].path == active_disc) {
                        cur = static_cast<int>(i);
                        break;
                    }
                }
                const int n = static_cast<int>(scan.discs.size());
                const int nxt = (cur + lr + n) % n;
                select_disc_and_save(scan.discs[std::size_t(nxt)]);
            } else if (press_confirm) {
                if (home_sel == kHomePlay) {
                    write_outputs();
                    result = LauncherResult::play;
                    running = false;
                } else if (home_sel == kHomeRegions) {
                    reg_sel = 0;
                    for (int r = 0; r < kRegSlots; ++r) {
                        if (active_id == kKnownRegions[std::size_t(r)].id) {
                            reg_sel = r;
                            break;
                        }
                    }
                    screen = Screen::regions;
                    wait_initial_release = true;
                    status.clear();
                } else if (home_sel == kHomeRetro) {
                    set_status("RETRO REWIND SUPPORT COMING SOON", now, 2500000000ull);
                } else if (home_sel == kHomeControls) {
                    ctrl_draft = controls_cfg;
                    ctrl_sel = 0;
                    ctrl_scroll = 0;
                    binding = false;
                    bind_wait_release = false;
                    screen = Screen::controls;
                    wait_initial_release = true;
                    status.clear();
                } else if (home_sel == kHomeLicenses) {
                    const std::string path = find_rksys_path(active_saves_dir);
                    rksys_status = load_rksys(path, rksys, rksys_err);
                    if (rksys_status != RksysStatus::ok) {
                        say("Licenses: " + rksys_err + " (" + path + ")\n");
                    }
                    lic_sel = 0;
                    screen = Screen::licenses;
                    wait_initial_release = true;
                    status.clear();
                } else if (home_sel == kHomePrebuild) {
                    write_outputs();
                    result = LauncherResult::prebuild;
                    running = false;
                } else if (home_sel == kHomeSettings) {
                    set_draft = launcher_cfg;
                    set_sel = 0;
                    screen = Screen::settings;
                    wait_initial_release = true;
                    status.clear();
                } else if (home_sel == kHomeUpdate) {
                    if (updater_thread.joinable()) updater_thread.join();
                    update_phase = UpdatePhase::checking;
                    update_detail.clear();
                    update_start_ns = now;
                    update_phase_until_ns = 0;
                    updater_rc = 0;
                    updater_output.clear();
                    updater_done.store(false, std::memory_order_release);
                    updater_running.store(true, std::memory_order_release);
                    const std::string gdir = opts.game_dir.empty() ? "." : opts.game_dir;
                    say("Launcher: checking GitHub for updates (in-process pitstop UI)\n");
                    updater_thread = std::thread([gdir, &updater_rc, &updater_output, &updater_running, &updater_done] {
                        updater_rc = run_updater_subprocess(gdir, updater_output);
                        updater_running.store(false, std::memory_order_release);
                        updater_done.store(true, std::memory_order_release);
                    });
                    screen = Screen::updating;
                    wait_initial_release = true;
                    status.clear();
                } else if (home_sel == kHomeTest) {
                    screen = Screen::input_test;
                    test_hold_active = false;
                    wait_initial_release = true;
                    status.clear();
                } else if (home_sel == kHomeQuit) {
                    result = LauncherResult::quit;
                    running = false;
                }
            } else if (press_save) {
                write_outputs();
                result = LauncherResult::play;
                running = false;
            }
        } else if (screen == Screen::regions) {
            const int dir = (held_down ? 1 : 0) - (held_up ? 1 : 0);
            if (dir != 0 && !wait_initial_release) {
                if (dir != repeat_dir) {
                    repeat_dir = dir;
                    repeat_next_ns = now + kRepeatDelayNs;
                    reg_sel = (reg_sel + dir + kRegCount) % kRegCount;
                } else if (now >= repeat_next_ns) {
                    repeat_next_ns = now + kRepeatRateNs;
                    reg_sel = (reg_sel + dir + kRegCount) % kRegCount;
                }
            } else {
                repeat_dir = 0;
            }
            const int lr = (press_right ? 1 : 0) - (press_left ? 1 : 0);
            if (lr != 0 && reg_sel < kRegSlots) {
                const char* want = kKnownRegions[std::size_t(reg_sel)].id;
                std::vector<const DiscEntry*> matches;
                int cur = 0;
                for (const auto& d : scan.discs) {
                    if (d.id == want) {
                        if (d.path == active_disc) cur = static_cast<int>(matches.size());
                        matches.push_back(&d);
                    }
                }
                if (matches.size() > 1) {
                    const int nxt = (cur + lr + static_cast<int>(matches.size())) % static_cast<int>(matches.size());
                    select_disc_and_save(*matches[std::size_t(nxt)]);
                }
            }
            if (press_back) {
                screen = Screen::home;
                wait_initial_release = true;
                status.clear();
            } else if (press_clear && reg_sel < kRegSlots) {
                if (const DiscEntry* d = first_disc_for_region(reg_sel)) {
                    if (d->cached) {
                        set_status(std::string(d->short_label) + " ALREADY DUMPED TO CACHE", now, 2200000000ull);
                    } else {
                        select_disc_and_save(*d);
                        if (opts.out_dump_path) *opts.out_dump_path = d->path;
                        result = LauncherResult::dump_region;
                        running = false;
                    }
                } else {
                    set_status("DROP .RVZ IN BASEROM/" + upper_trunc(kKnownRegions[std::size_t(reg_sel)].subdir, 8) + "/",
                               now, 2400000000ull);
                }
            } else if (press_confirm) {
                if (reg_sel < kRegSlots) {
                    if (const DiscEntry* d = first_disc_for_region(reg_sel)) {
                        select_disc_and_save(*d);
                    } else {
                        set_status("MISSING: DROP .RVZ IN BASEROM/" + upper_trunc(kKnownRegions[std::size_t(reg_sel)].subdir, 8) + "/",
                                   now, 2600000000ull);
                    }
                } else if (reg_sel == kRegDumpAll) {
                    if (scan.discs.empty()) {
                        set_status("NO .RVZ/.WIA DISCS FOUND IN BASEROM/", now, 2400000000ull);
                    } else if (count_uncached_discs() == 0) {
                        set_status("ALL FOUND REGIONS ALREADY CACHED", now, 2400000000ull);
                    } else {
                        write_outputs();
                        result = LauncherResult::dump_all_regions;
                        running = false;
                    }
                } else if (reg_sel == kRegDumpSelected) {
                    if (active_disc.empty()) {
                        set_status("NO ACTIVE DISC TO PRE-CACHE", now, 2200000000ull);
                    } else {
                        write_outputs();
                        if (opts.out_dump_path) *opts.out_dump_path = active_disc;
                        result = LauncherResult::prebuild;
                        running = false;
                    }
                } else if (reg_sel == kRegRescan) {
                    scan = scan_baserom_discs(baserom_dir, opts.cache_dir, opts.disc_path);
                    sync_active();
                    const int found = count_found_regions();
                    const int uncached = count_uncached_discs();
                    set_status("FOUND " + std::to_string(found) + "/4 REGIONS (" +
                                   std::to_string(uncached) + " TO DUMP)",
                               now, 2600000000ull);
                } else if (reg_sel == kRegBack) {
                    screen = Screen::home;
                    wait_initial_release = true;
                    status.clear();
                }
            }
        } else if (screen == Screen::controls) {
            if (binding) {
                if (bind_wait_release) {
                    if (pad_bits == 0) {
                        bind_wait_release = false;
                        bind_deadline_ns = now + kBindTimeoutNs;
                        set_status("PRESS ANY BUTTON (3S TIMEOUT)", now, kBindTimeoutNs);
                    }
                } else if (now >= bind_deadline_ns) {
                    binding = false;
                    set_status("BIND CANCELLED", now, 1500000000ull);
                } else if (pad_pressed != 0) {
                    for (unsigned i = 0; i <= unsigned(Input::right_trigger); ++i) {
                        if ((pad_pressed & (1u << i)) == 0) continue;
                        button_slot(ctrl_draft.mapping, ctrl_sel) = (1u << i);
                        binding = false;
                        set_status(std::string("BOUND ") + input_label(Input(i)), now, 1500000000ull);
                        break;
                    }
                }
            } else {
                const int dir = (held_down ? 1 : 0) - (held_up ? 1 : 0);
                if (dir != 0 && !wait_initial_release) {
                    if (dir != repeat_dir) {
                        repeat_dir = dir;
                        repeat_next_ns = now + kRepeatDelayNs;
                        ctrl_sel = (ctrl_sel + dir + kCtrlCount) % kCtrlCount;
                    } else if (now >= repeat_next_ns) {
                        repeat_next_ns = now + kRepeatRateNs;
                        ctrl_sel = (ctrl_sel + dir + kCtrlCount) % kCtrlCount;
                    }
                } else {
                    repeat_dir = 0;
                }

                auto save_ctrl = [&] {
                    apply_controls_derived(ctrl_draft);
                    std::string err;
                    if (!save_controls_config(ctrl_draft.path, ctrl_draft, err)) {
                        set_status("SAVE FAILED", now, 2000000000ull);
                        say("Controls: save failed: " + err + "\n");
                        return;
                    }
                    ctrl_draft.loaded_from_file = true;
                    controls_cfg = ctrl_draft;
                    say("Controls: saved " + controls_cfg.path + ": " + controls_summary(controls_cfg) + "\n");
                    screen = Screen::home;
                    wait_initial_release = true;
                    set_status("CONTROLS SAVED (GAME & MENUS)", now, 2000000000ull);
                };

                const int lr = (press_right ? 1 : 0) - (press_left ? 1 : 0);
                if (press_back) {
                    screen = Screen::home;
                    wait_initial_release = true;
                    status.clear();
                } else if (press_save) {
                    save_ctrl();
                } else if (ctrl_sel < kCtrlButtons && press_clear) {
                    button_slot(ctrl_draft.mapping, ctrl_sel) = 0;
                    set_status(std::string(kCtrlNames[ctrl_sel]) + " CLEARED", now, 1200000000ull);
                } else if (lr != 0) {
                    if (ctrl_sel == kCtrlDpadStick) {
                        int v = (int(ctrl_draft.dpad_as_stick) + lr + 3) % 3;
                        ctrl_draft.dpad_as_stick = DpadStickMode(v);
                    } else if (ctrl_sel == kCtrlDeadzone) {
                        ctrl_draft.stick_deadzone = std::clamp(ctrl_draft.stick_deadzone + lr * 0.02f, 0.0f, 0.34f);
                    } else if (ctrl_sel == kCtrlLAnalog) {
                        int v = (int(ctrl_draft.l_analog) + lr + 3) % 3;
                        ctrl_draft.l_analog = AnalogMode(v);
                    } else if (ctrl_sel == kCtrlRAnalog) {
                        int v = (int(ctrl_draft.r_analog) + lr + 3) % 3;
                        ctrl_draft.r_analog = AnalogMode(v);
                    }
                } else if (press_confirm) {
                    if (ctrl_sel < kCtrlButtons) {
                        binding = true;
                        bind_wait_release = true;
                        bind_deadline_ns = now + kBindTimeoutNs;
                        set_status("RELEASE BUTTON...", now, kBindTimeoutNs);
                    } else if (ctrl_sel == kCtrlDpadStick) {
                        ctrl_draft.dpad_as_stick = DpadStickMode((int(ctrl_draft.dpad_as_stick) + 1) % 3);
                    } else if (ctrl_sel == kCtrlDeadzone) {
                        float next = ctrl_draft.stick_deadzone + 0.02f;
                        if (next > 0.34f) next = 0.0f;
                        ctrl_draft.stick_deadzone = next;
                    } else if (ctrl_sel == kCtrlLAnalog) {
                        ctrl_draft.l_analog = AnalogMode((int(ctrl_draft.l_analog) + 1) % 3);
                    } else if (ctrl_sel == kCtrlRAnalog) {
                        ctrl_draft.r_analog = AnalogMode((int(ctrl_draft.r_analog) + 1) % 3);
                    } else if (ctrl_sel == kCtrlPresetDefault) {
                        const std::string p = ctrl_draft.path;
                        ctrl_draft = default_controls_config(opts.by_label);
                        ctrl_draft.path = p;
                        set_status("LOADED DEFAULT PRESET", now, 1800000000ull);
                    } else if (ctrl_sel == kCtrlPresetComfort) {
                        apply_comfort_preset(ctrl_draft, opts.by_label);
                        set_status("LOADED COMFORT PRESET (R1=DRIFT)", now, 1800000000ull);
                    } else if (ctrl_sel == kCtrlSave) {
                        save_ctrl();
                    } else if (ctrl_sel == kCtrlCancel) {
                        screen = Screen::home;
                        wait_initial_release = true;
                        status.clear();
                    }
                }
            }
        } else if (screen == Screen::licenses) {
            const int dir = (held_down ? 1 : 0) - (held_up ? 1 : 0);
            const bool has_save = (rksys_status == RksysStatus::ok);
            const int import_row = has_save ? 4 : 0;
            const int back_row = has_save ? 5 : 1;
            const int rows = back_row + 1;
            if (dir != 0 && !wait_initial_release) {
                if (dir != repeat_dir) {
                    repeat_dir = dir;
                    repeat_next_ns = now + kRepeatDelayNs;
                    lic_sel = (lic_sel + dir + rows) % rows;
                } else if (now >= repeat_next_ns) {
                    repeat_next_ns = now + kRepeatRateNs;
                    lic_sel = (lic_sel + dir + rows) % rows;
                }
            } else {
                repeat_dir = 0;
            }
            if (press_back) {
                screen = Screen::home;
                wait_initial_release = true;
                status.clear();
            } else if (press_confirm) {
                if (lic_sel == back_row) {
                    screen = Screen::home;
                    wait_initial_release = true;
                    status.clear();
                } else if (lic_sel == import_row) {
                    mii_dir = get_mii_import_dir(saves_root);
                    mii_entries = scan_mii_imports(saves_root);
                    mii_sel = 0;
                    mii_scroll = 0;
                    mii_link_slot = -1;
                    screen = Screen::import_mii;
                    wait_initial_release = true;
                    status.clear();
                } else if (has_save && rksys.slots[std::size_t(lic_sel)].occupied) {
                    edit_slot = lic_sel;
                    name_buf = rksys.slots[std::size_t(lic_sel)].name;
                    osk_row = 0;
                    osk_col = 0;
                    osk_lower = false;
                    screen = Screen::rename_license;
                    wait_initial_release = true;
                    status.clear();
                } else {
                    set_status("EMPTY SLOT - CREATE IN GAME FIRST", now, 2000000000ull);
                }
            }
        } else if (screen == Screen::rename_license) {
            const int vdir = (held_down ? 1 : 0) - (held_up ? 1 : 0);
            if (vdir != 0 && !wait_initial_release) {
                if (vdir != repeat_dir) {
                    repeat_dir = vdir;
                    repeat_next_ns = now + kRepeatDelayNs;
                    osk_row = (osk_row + vdir + kOskRows) % kOskRows;
                    if (osk_row == 5 && osk_col >= kOskActionCount) osk_col = std::min(kOskActionCount - 1, osk_col / 2);
                } else if (now >= repeat_next_ns) {
                    repeat_next_ns = now + kRepeatRateNs;
                    osk_row = (osk_row + vdir + kOskRows) % kOskRows;
                    if (osk_row == 5 && osk_col >= kOskActionCount) osk_col = std::min(kOskActionCount - 1, osk_col / 2);
                }
            } else {
                repeat_dir = 0;
            }
            const int col_count = (osk_row == 5) ? kOskActionCount : kOskCols;
            const int lr = (press_right ? 1 : 0) - (press_left ? 1 : 0);
            if (lr != 0) osk_col = (osk_col + lr + col_count) % col_count;

            auto save_name = [&] {
                std::string rfl_note;
                std::string err;
                if (!rename_rksys_license(rksys, edit_slot, name_buf, active_saves_dir, rfl_note, err)) {
                    set_status(upper_trunc(err, 40), now, 2500000000ull);
                    say("Licenses: rename failed: " + err + "\n");
                    return;
                }
                say("Licenses: renamed slot " + std::to_string(edit_slot + 1) + " to '" +
                    rksys.slots[std::size_t(edit_slot)].name + "'" +
                    (rfl_note.empty() ? "" : " (" + rfl_note + ")") + "\n");
                screen = Screen::licenses;
                wait_initial_release = true;
                set_status(rfl_note.empty() ? "RENAMED & SAVED (.BAK)" : ("SAVED: " + rfl_note), now, 3200000000ull);
            };

            if (press_back) {
                screen = Screen::licenses;
                wait_initial_release = true;
                status.clear();
            } else if (press_clear) {
                if (!name_buf.empty()) name_buf.pop_back();
            } else if (press_save) {
                save_name();
            } else if (press_confirm) {
                if (osk_row < 5) {
                    if (name_buf.size() < 10) {
                        const char* cell = kOskGrid[osk_row][osk_col];
                        char ch = (cell[0] == 'S' && cell[1] == 'P') ? ' ' : cell[0];
                        if (osk_lower && ch >= 'A' && ch <= 'Z') ch = char(ch - 'A' + 'a');
                        name_buf.push_back(ch);
                    } else {
                        set_status("MAX 10 CHARACTERS", now, 1200000000ull);
                    }
                } else {
                    if (osk_col == 0) {
                        osk_lower = !osk_lower;
                        set_status(osk_lower ? "LOWERCASE INPUT" : "UPPERCASE INPUT", now, 1000000000ull);
                    } else if (osk_col == 1) {
                        if (!name_buf.empty()) name_buf.pop_back();
                    } else if (osk_col == 2) {
                        name_buf.clear();
                    } else if (osk_col == 3) {
                        save_name();
                    } else {
                        screen = Screen::licenses;
                        wait_initial_release = true;
                        status.clear();
                    }
                }
            }
        } else if (screen == Screen::import_mii) {
            const int rows = int(mii_entries.size()) + 1;
            const int dir = (held_down ? 1 : 0) - (held_up ? 1 : 0);
            if (dir != 0 && !wait_initial_release) {
                if (dir != repeat_dir) {
                    repeat_dir = dir;
                    repeat_next_ns = now + kRepeatDelayNs;
                    mii_sel = (mii_sel + dir + rows) % rows;
                } else if (now >= repeat_next_ns) {
                    repeat_next_ns = now + kRepeatRateNs;
                    mii_sel = (mii_sel + dir + rows) % rows;
                }
            } else {
                repeat_dir = 0;
            }
            const int lr = (press_right ? 1 : 0) - (press_left ? 1 : 0);
            if (lr != 0) {
                // Cycle -1 (RFL_DB ONLY) -> 0..3 (LINK SLOT 1..4) -> -1
                int idx = mii_link_slot + 1;
                idx = (idx + lr + 5) % 5;
                mii_link_slot = idx - 1;
                status.clear();
            }
            if (press_back) {
                screen = Screen::licenses;
                wait_initial_release = true;
                status.clear();
            } else if (press_clear) {
                mii_entries = scan_mii_imports(saves_root);
                mii_sel = 0;
                mii_scroll = 0;
                set_status("SCANNED " + std::to_string(mii_entries.size()) + " FILE(S)", now, 1800000000ull);
            } else if (press_confirm) {
                if (mii_sel >= int(mii_entries.size())) {
                    screen = Screen::licenses;
                    wait_initial_release = true;
                    status.clear();
                } else {
                    const MiiImportEntry& chosen = mii_entries[std::size_t(mii_sel)];
                    if (!chosen.valid) {
                        set_status(upper_trunc(chosen.detail, 40), now, 2500000000ull);
                    } else {
                        std::string summary, err;
                        RksysFile* rptr = (rksys_status == RksysStatus::ok) ? &rksys : nullptr;
                        if (import_mii_entry(chosen, active_saves_dir, mii_link_slot, rptr, summary, err)) {
                            say("Mii import: " + chosen.filename + " -> " + summary + "\n");
                            set_status(upper_trunc(summary, 42), now, 3500000000ull);
                        } else {
                            say("Mii import failed (" + chosen.filename + "): " + err + "\n");
                            set_status(upper_trunc("ERR: " + err, 42), now, 3500000000ull);
                        }
                    }
                }
            }
        } else if (screen == Screen::settings) {
            const int dir = (held_down ? 1 : 0) - (held_up ? 1 : 0);
            if (dir != 0 && !wait_initial_release) {
                if (dir != repeat_dir) {
                    repeat_dir = dir;
                    repeat_next_ns = now + kRepeatDelayNs;
                    set_sel = (set_sel + dir + kSetCount) % kSetCount;
                } else if (now >= repeat_next_ns) {
                    repeat_next_ns = now + kRepeatRateNs;
                    set_sel = (set_sel + dir + kSetCount) % kSetCount;
                }
            } else {
                repeat_dir = 0;
            }
            const int lr = (press_right ? 1 : 0) - (press_left ? 1 : 0);
            auto cycle_setting = [&](int row, int step) {
                if (row == kSetDrawRate) set_draft.draw_rate = (set_draft.draw_rate == 30) ? 0 : 30;
                else if (row == kSetRenderQuality) {
                    const int idx = (scale_index_of(set_draft.render_scale) + step + 4) % 4;
                    set_draft.render_scale = kRenderScales[idx];
                    if (set_draft.render_scale >= 150)
                        set_status("1.5X/2X EXPERIMENTAL; USE GPU FAST", now, 2400000000ull);
                } else if (row == kSetEfbHeight) set_draft.efb_height = (set_draft.efb_height == 456) ? 480 : 456;
                else if (row == kSetQueue) set_draft.queued_tasks = (set_draft.queued_tasks + step + 5) % 5;
                else if (row == kSetShowFps) set_draft.show_fps = !set_draft.show_fps;
                else if (row == kSetShaderSync) {
                    set_draft.shader_sync = !set_draft.shader_sync;
                    if (set_draft.shader_sync)
                        set_status("WAIT ON NEW SHADERS (NO POP-IN; SAME IF CACHED)", now, 2800000000ull);
                    else
                        set_status("BG COMPILE: SKIPS NEW SHADERS (SAME IF CACHED)", now, 2800000000ull);
                } else if (row == kSetCopySync) {
                    set_draft.copy_sync = !set_draft.copy_sync;
                    if (set_draft.copy_sync)
                        set_status("CPU SYNC: SLOWER, FORCES EFB=528", now, 2400000000ull);
                } else if (row == kSetCopyDiag) {
                    set_draft.copy_diag = !set_draft.copy_diag;
                    if (set_draft.copy_diag)
                        set_status("DUMPS COPY PNGS TO SAVES/DIAG", now, 2400000000ull);
                } else if (row == kSetIosTrace) set_draft.ios_trace = !set_draft.ios_trace;
                else if (row == kSetShowLauncher) set_draft.show_launcher = !set_draft.show_launcher;
            };
            auto save_settings = [&] {
                std::string err;
                if (!save_launcher_config(set_draft.path, set_draft, err)) {
                    set_status("SAVE FAILED", now, 2000000000ull);
                    say("Launcher: save failed: " + err + "\n");
                    return;
                }
                launcher_cfg = set_draft;
                say("Launcher: saved " + launcher_cfg.path + "\n");
                screen = Screen::home;
                wait_initial_release = true;
                set_status("SETTINGS SAVED", now, 1800000000ull);
            };
            if (press_back) {
                screen = Screen::home;
                wait_initial_release = true;
                status.clear();
            } else if (press_save) {
                save_settings();
            } else if (lr != 0 && set_sel < kSetSave) {
                cycle_setting(set_sel, lr);
            } else if (press_confirm) {
                if (set_sel < kSetSave) cycle_setting(set_sel, 1);
                else if (set_sel == kSetSave) save_settings();
                else if (set_sel == kSetReset) {
                    const std::string p = set_draft.path;
                    set_draft = default_launcher_config();
                    set_draft.path = p;
                    set_status("SETTINGS RESET (NOT SAVED)", now, 1800000000ull);
                } else if (set_sel == kSetCancel) {
                    screen = Screen::home;
                    wait_initial_release = true;
                    status.clear();
                }
            }
        } else if (screen == Screen::input_test) {
            const Uint8* kb_raw = SDL_GetKeyboardState(nullptr);
            if (kb_raw[SDL_SCANCODE_ESCAPE]) {
                screen = Screen::home;
                wait_initial_release = true;
            }
            const bool hold_exit = !wait_initial_release &&
                                   ((pad_bits & (nav.back | nav.save)) != 0);
            if (hold_exit) {
                if (!test_hold_active) {
                    test_hold_active = true;
                    test_hold_start = now;
                } else if (now - test_hold_start >= kTestExitHoldNs) {
                    screen = Screen::home;
                    wait_initial_release = true;
                    test_hold_active = false;
                }
            } else {
                test_hold_active = false;
            }
        } else if (screen == Screen::updating) {
            if (update_phase == UpdatePhase::checking) {
                if (updater_done.load(std::memory_order_acquire)) {
                    if (updater_thread.joinable()) updater_thread.join();
                    if (!updater_output.empty()) say(updater_output);
                    updater_done.store(false, std::memory_order_release);
                    const std::string st = consume_launcher_status(opts.game_dir);
                    const bool is_updated = (updater_rc == 0 && st.rfind("UPDATED TO ", 0) == 0);
                    const bool is_uptodate = (updater_rc == 0 && st.rfind("UP TO DATE", 0) == 0);
                    if (is_updated) {
                        update_phase = UpdatePhase::pitstop_clear;
                        update_detail = st;
                        update_phase_until_ns = now + 2600000000ull;
                        wait_initial_release = true;
                    } else if (is_uptodate) {
                        screen = Screen::home;
                        wait_initial_release = true;
                        set_status(st, now, 3500000000ull);
                    } else {
                        update_phase = UpdatePhase::crashed;
                        update_detail = st.empty() ? "UPDATE FAILED (OFFLINE/DOWNLOAD)" : st;
                        update_phase_until_ns = now + 3500000000ull;
                        wait_initial_release = true;
                    }
                }
            } else if (update_phase == UpdatePhase::crashed) {
                if (press_confirm || press_back || press_save || now >= update_phase_until_ns) {
                    screen = Screen::home;
                    wait_initial_release = true;
                    set_status(update_detail, now, 4500000000ull);
                }
            } else if (update_phase == UpdatePhase::pitstop_clear) {
                if (press_confirm || press_back || press_save || now >= update_phase_until_ns) {
                    result = LauncherResult::relaunch;
                    running = false;
                }
            }
        }

        // Render frame.
        int w = 0, h = 0;
        SDL_GL_GetDrawableSize(window, &w, &h);
        if (w > 0 && h > 0) {
            const int scale = std::max(1, std::min(w / 280, h / 210));
            const float cw = 6.0f * scale;
            const float ch = 8.0f * scale;
            const float pad_x = float(scale) * 8.0f;
            const float header_h = ch + float(scale) * 10.0f;
            const float footer_h = ch + float(scale) * 8.0f;

            std::vector<Vertex> verts;
            verts.reserve(24576);

            // Header bar.
            push_quad(verts, 0.0f, 0.0f, float(w), header_h, {0.09f, 0.14f, 0.22f, 1.0f});
            push_quad(verts, 0.0f, header_h - scale, float(w), float(scale), {0.26f, 0.62f, 0.98f, 1.0f});
            std::string title_txt = "MARIO KART WII  //  ";
            if (screen == Screen::home) title_txt += "LAUNCHER";
            else if (screen == Screen::regions) title_txt += "REGIONS & DISCS";
            else if (screen == Screen::controls) title_txt += "CONTROLS & REMAP";
            else if (screen == Screen::licenses) title_txt += "LICENSES";
            else if (screen == Screen::rename_license) title_txt += "RENAME LICENSE";
            else if (screen == Screen::import_mii) title_txt += "IMPORT MII";
            else if (screen == Screen::settings) title_txt += "SETTINGS";
            else if (screen == Screen::updating) title_txt += "PITSTOP UPDATE";
            else title_txt += "INPUT TEST";
            push_text(verts, pad_x, float(scale) * 5.0f, scale, title_txt, {0.92f, 0.96f, 1.0f, 1.0f});
            if (!opts.version.empty()) {
                const std::string ver_txt = trunc_str(opts.version, 18);
                const float vx = float(w) - pad_x - float(ver_txt.size()) * cw;
                push_text(verts, vx, float(scale) * 5.0f, scale, ver_txt, {0.56f, 0.78f, 0.98f, 1.0f});
            }

            // Footer bar (labels follow active remapped MenuNav bindings).
            const float fy = float(h) - footer_h;
            push_quad(verts, 0.0f, fy, float(w), footer_h, {0.08f, 0.11f, 0.17f, 1.0f});
            push_quad(verts, 0.0f, fy, float(w), float(scale), {0.20f, 0.28f, 0.40f, 1.0f});
            const std::string c_lbl = short_bind_label(nav.confirm);
            const std::string b_lbl = short_bind_label(nav.back);
            const std::string y_lbl = short_bind_label(nav.clear);
            const std::string s_lbl = short_bind_label(nav.save);
            std::string legend;
            if (screen == Screen::updating) {
                if (update_phase == UpdatePhase::checking) legend = "PLEASE WAIT - DO NOT POWER OFF";
                else if (update_phase == UpdatePhase::crashed) legend = c_lbl + "/" + b_lbl + ": BACK TO LAUNCHER";
                else legend = c_lbl + "/" + b_lbl + ": RELAUNCH NOW";
            } else if (!status.empty()) {
                legend = status;
            } else if (screen == Screen::home) {
                legend = c_lbl + ":OPEN L/R:REGION SEL+ST:QUIT REMAP:SEL+L1+R1";
            } else if (screen == Screen::regions) {
                legend = c_lbl + ":SELECT " + y_lbl + ":DUMP L/R:ALT " + b_lbl + ":BACK";
            } else if (screen == Screen::controls) {
                legend = c_lbl + ":EDIT " + y_lbl + ":CLR L/R:ADJ " + s_lbl + ":SAVE " + b_lbl + ":BACK";
            } else if (screen == Screen::licenses) {
                legend = c_lbl + ":SELECT  " + b_lbl + ":BACK";
            } else if (screen == Screen::rename_license) {
                legend = c_lbl + ":ADD " + y_lbl + ":DEL " + s_lbl + ":SAVE " + b_lbl + ":BACK";
            } else if (screen == Screen::import_mii) {
                legend = c_lbl + ":IMPORT L/R:TARGET " + y_lbl + ":RESCAN " + b_lbl + ":BACK";
            } else if (screen == Screen::settings) {
                legend = c_lbl + "/L/R:CHG  " + s_lbl + ":SAVE  " + b_lbl + ":BACK";
            } else {
                legend = "HOLD " + b_lbl + " OR " + s_lbl + " (0.6S) TO GO BACK";
            }
            const std::size_t max_chars = std::max<std::size_t>(20, std::size_t((float(w) - 2.0f * pad_x) / cw));
            legend = status.empty() ? upper_trunc(legend, max_chars) : trunc_str(legend, max_chars);
            const Color lc = !status.empty() ? Color{1.0f, 0.88f, 0.35f, 1.0f} : Color{0.68f, 0.76f, 0.88f, 1.0f};
            push_text(verts, pad_x, fy + float(scale) * 4.0f, scale, legend, lc);

            const float body_top = header_h + float(scale) * 6.0f;
            const float body_h = fy - body_top - float(scale) * 4.0f;
            const float card_x = pad_x;
            const float card_w = float(w) - 2.0f * pad_x;

            if (screen == Screen::home) {
                // Disc badge & code-cache status.
                const std::string disc_str = "DISC: " + upper_trunc(basename_of(active_disc), 28);
                push_text(verts, card_x, body_top, scale, disc_str, {0.62f, 0.74f, 0.88f, 1.0f});
                const std::string cstat = active_cached ? "CODE CACHED" : "NOT DUMPED";
                const Color ccol = active_cached ? Color{0.48f, 0.94f, 0.60f, 1.0f} : Color{0.96f, 0.82f, 0.40f, 1.0f};
                push_text(verts, card_x + card_w - float(cstat.size()) * cw, body_top, scale, cstat, ccol);

                const float list_top = body_top + ch + float(scale) * 5.0f;
                const float row_gap = float(scale) * 2.2f;
                const float row_h = std::min(ch + float(scale) * 7.5f, (body_h - ch - float(scale) * 7.0f) / kHomeCount - row_gap);
                const int found_regions = count_found_regions();
                std::string reg_badge = std::to_string(found_regions) + "/4 FOUND";
                const int uncached_n = count_uncached_discs();
                if (uncached_n > 0) reg_badge += " (" + std::to_string(uncached_n) + " NEW)";
                std::string shader_badge = active_cached
                    ? (opts.listed_shaders ? (std::to_string(opts.listed_shaders) + " + CODE") : "CODE ONLY")
                    : (opts.listed_shaders ? ("DUMP + " + std::to_string(opts.listed_shaders)) : "NOT CACHED");
                std::string update_badge = opts.version.empty() ? "GITHUB" : opts.version;
                const char* labels[kHomeCount] = {
                    "PLAY MARIO KART WII",
                    "REGIONS / DISCS",
                    "RETRO REWIND",
                    "CONTROLS & REMAP",
                    "LICENSES",
                    "PRE-CACHE REGION",
                    "SETTINGS",
                    "CHECK UPDATES",
                    "INPUT TEST",
                    "QUIT",
                };
                std::string play_badge = active_label.empty() ? "USA/PAL/JPN/KOR" : upper_trunc(active_label, 18);
                const char* badges[kHomeCount] = {
                    play_badge.c_str(),
                    reg_badge.c_str(),
                    "COMING SOON",
                    "REMAP BUTTONS",
                    "RENAME + MIIS",
                    shader_badge.c_str(),
                    "RES / FPS / SHADER",
                    update_badge.c_str(),
                    "LIVE CHECK",
                    "BACK TO DARKOS",
                };
                for (int i = 0; i < kHomeCount; ++i) {
                    const float ry = list_top + float(i) * (row_h + row_gap);
                    const bool sel = (i == home_sel);
                    const bool dim = (i == kHomeRetro);
                    const Color bg = sel
                        ? (dim ? Color{0.20f, 0.22f, 0.28f, 1.0f} : Color{0.15f, 0.34f, 0.58f, 1.0f})
                        : Color{0.09f, 0.12f, 0.18f, 1.0f};
                    push_quad(verts, card_x, ry, card_w, row_h, bg);
                    push_border(verts, card_x, ry, card_w, row_h, float(scale),
                                sel ? Color{0.42f, 0.76f, 1.0f, 1.0f} : Color{0.18f, 0.24f, 0.34f, 1.0f});
                    const float ty = ry + (row_h - ch) * 0.5f;
                    const Color tc = dim ? Color{0.62f, 0.66f, 0.72f, 1.0f}
                                   : sel ? Color{1.0f, 1.0f, 1.0f, 1.0f}
                                         : Color{0.84f, 0.88f, 0.94f, 1.0f};
                    const Color bc = (i == kHomePlay)     ? Color{0.48f, 0.94f, 0.60f, 1.0f}
                                   : (i == kHomeRegions)  ? (uncached_n > 0 ? Color{0.96f, 0.82f, 0.40f, 1.0f} : Color{0.58f, 0.90f, 0.98f, 1.0f})
                                   : (i == kHomePrebuild) ? Color{0.58f, 0.90f, 0.98f, 1.0f}
                                   : (i == kHomeUpdate)   ? Color{0.72f, 0.92f, 0.58f, 1.0f}
                                   : dim                  ? Color{0.92f, 0.72f, 0.36f, 1.0f}
                                                          : Color{0.64f, 0.78f, 0.94f, 1.0f};
                    push_text(verts, card_x + float(scale) * 6.0f, ty, scale, std::string(sel ? "> " : "  ") + labels[i], tc);
                    const std::string b = badges[i];
                    const float bx = card_x + card_w - float(b.size()) * cw - float(scale) * 6.0f;
                    push_text(verts, bx, ty, scale, b, bc);
                }
            } else if (screen == Screen::regions) {
                const std::size_t line_max = std::max<std::size_t>(22, std::size_t((card_w - 12.0f * scale) / cw));
                const std::string br_hdr = "BASEROM: " + upper_trunc(baserom_dir, line_max > 9 ? line_max - 9 : 12);
                push_text(verts, card_x, body_top, scale, br_hdr, {0.62f, 0.74f, 0.88f, 1.0f});

                const float list_top = body_top + ch + float(scale) * 5.0f;
                const float info_h = ch * 2.0f + float(scale) * 14.0f;
                const float avail_h = std::max(float(kRegCount) * (ch + 6.0f), body_h - (list_top - body_top) - info_h - float(scale) * 4.0f);
                const float row_gap = float(scale) * 2.2f;
                const float row_h = std::min(ch + float(scale) * 8.0f, avail_h / float(kRegCount) - row_gap);
                const int uncached_n = count_uncached_discs();

                for (int i = 0; i < kRegCount; ++i) {
                    const float ry = list_top + float(i) * (row_h + row_gap);
                    const bool sel = (i == reg_sel);
                    bool is_active_slot = false;
                    std::string left, right;
                    Color bc{0.64f, 0.78f, 0.94f, 1.0f};
                    Color tc = sel ? Color{1.0f, 1.0f, 1.0f, 1.0f} : Color{0.84f, 0.88f, 0.94f, 1.0f};

                    if (i < kRegSlots) {
                        const RegionSpec& spec = kKnownRegions[std::size_t(i)];
                        const DiscEntry* d = first_disc_for_region(i);
                        int dup_count = 0;
                        for (const auto& e : scan.discs) {
                            if (e.id == spec.id) ++dup_count;
                        }
                        is_active_slot = (d != nullptr && d->path == active_disc);
                        left = std::string(is_active_slot ? "* " : "  ") + spec.label + " (" + spec.id + ")";
                        if (dup_count > 1) left += " +" + std::to_string(dup_count - 1);
                        if (!d) {
                            right = "MISSING";
                            tc = sel ? Color{0.86f, 0.88f, 0.92f, 1.0f} : Color{0.52f, 0.56f, 0.64f, 1.0f};
                            bc = {0.56f, 0.60f, 0.68f, 1.0f};
                        } else if (d->cached) {
                            right = "CACHED " + upper_trunc(format_bytes_short(d->cache_bytes), 9);
                            bc = {0.48f, 0.94f, 0.60f, 1.0f};
                        } else {
                            right = "NOT DUMPED";
                            bc = {0.96f, 0.82f, 0.40f, 1.0f};
                        }
                    } else if (i == kRegDumpAll) {
                        left = "DUMP ALL FOUND TO CACHE";
                        right = uncached_n > 0 ? (std::to_string(uncached_n) + " TO DUMP") : "UP TO DATE";
                        bc = uncached_n > 0 ? Color{0.96f, 0.82f, 0.40f, 1.0f} : Color{0.48f, 0.94f, 0.60f, 1.0f};
                    } else if (i == kRegDumpSelected) {
                        left = "PRE-CACHE ACTIVE";
                        right = active_cached ? "CHECK + SHD" : (active_id.empty() ? "NONE" : active_id + " + SHD");
                        bc = active_cached ? Color{0.48f, 0.94f, 0.60f, 1.0f} : Color{0.58f, 0.90f, 0.98f, 1.0f};
                    } else if (i == kRegRescan) {
                        left = "RESCAN BASEROM";
                        right = std::to_string(scan.discs.size()) + " DISC(S)";
                        bc = {0.58f, 0.90f, 0.98f, 1.0f};
                    } else {
                        left = "BACK";
                        right = "LAUNCHER";
                    }

                    const Color bg = sel
                        ? (is_active_slot ? Color{0.14f, 0.40f, 0.42f, 1.0f} : Color{0.15f, 0.34f, 0.58f, 1.0f})
                        : (is_active_slot ? Color{0.10f, 0.22f, 0.24f, 1.0f} : Color{0.09f, 0.12f, 0.18f, 1.0f});
                    push_quad(verts, card_x, ry, card_w, row_h, bg);
                    push_border(verts, card_x, ry, card_w, row_h, float(scale),
                                sel ? Color{0.42f, 0.76f, 1.0f, 1.0f}
                                    : (is_active_slot ? Color{0.34f, 0.78f, 0.64f, 1.0f}
                                                      : Color{0.18f, 0.24f, 0.34f, 1.0f}));
                    const float ty = ry + (row_h - ch) * 0.5f;
                    push_text(verts, card_x + float(scale) * 6.0f, ty, scale,
                              std::string(sel ? "> " : "  ") + trunc_str(left, 26), tc);
                    const float bx = card_x + card_w - float(right.size()) * cw - float(scale) * 6.0f;
                    push_text(verts, bx, ty, scale, right, bc);
                }

                // Detail box at bottom showing highlighted region file/save paths or unsupported format warnings.
                const float iy = fy - info_h - float(scale) * 4.0f;
                push_quad(verts, card_x, iy, card_w, info_h, {0.07f, 0.10f, 0.15f, 1.0f});
                push_border(verts, card_x, iy, card_w, info_h, float(scale), {0.20f, 0.32f, 0.48f, 1.0f});
                std::string info1, info2;
                Color ic1{0.78f, 0.86f, 0.96f, 1.0f};
                Color ic2{0.58f, 0.72f, 0.88f, 1.0f};
                if (reg_sel < kRegSlots) {
                    const RegionSpec& spec = kKnownRegions[std::size_t(reg_sel)];
                    if (const DiscEntry* d = first_disc_for_region(reg_sel)) {
                        const std::string sdir = saves_root.empty() ? std::string("SAVES/")
                            : display_saves_rel(saves_root, resolve_region_saves_dir(saves_root, d->id, false));
                        info1 = "FILE: " + upper_trunc(d->rel_path, line_max > 18 ? line_max - 18 : 16) +
                                " (" + upper_trunc(format_bytes_short(d->size_bytes), 8) + ")";
                        info2 = "SAVE: " + upper_trunc(sdir, 22) + "  REV " + std::to_string(d->revision) +
                                "  CACHE: " + d->id + ".GCBE";
                    } else {
                        info1 = "DROP .RVZ/.WIA IN BASEROM/" + upper_trunc(spec.subdir, 8) + "/ (OR FLAT)";
                        info2 = "SHARED MIIS: SAVES/MIIS/  RAW ISO -> RVZ IN DOLPHIN";
                    }
                } else {
                    info1 = "TRANSLATES MAIN.DOL + STATICR.REL -> CACHE/<ID>.GCBE";
                    info2 = "SAVES ISOLATED PER REGION; SAVES/MIIS/ SHARED";
                }
                if (!scan.unsupported.empty()) {
                    info2 = "UNSUPPORTED: " + upper_trunc(scan.unsupported.front(), 18) + " -> CONVERT TO RVZ";
                    ic2 = {1.0f, 0.68f, 0.34f, 1.0f};
                } else if (!scan.invalid.empty() && reg_sel >= kRegSlots) {
                    info2 = "SKIPPED: " + upper_trunc(scan.invalid.front(), 30);
                    ic2 = {1.0f, 0.56f, 0.45f, 1.0f};
                }
                push_text(verts, card_x + float(scale) * 6.0f, iy + float(scale) * 4.0f, scale,
                          trunc_str(info1, line_max), ic1);
                push_text(verts, card_x + float(scale) * 6.0f, iy + ch + float(scale) * 8.0f, scale,
                          trunc_str(info2, line_max), ic2);
            } else if (screen == Screen::controls) {
                const float row_h = ch + float(scale) * 4.5f;
                const int visible = std::max(6, int(body_h / row_h) - 1);
                if (ctrl_sel < ctrl_scroll) ctrl_scroll = ctrl_sel;
                if (ctrl_sel >= ctrl_scroll + visible) ctrl_scroll = ctrl_sel - visible + 1;
                ctrl_scroll = std::clamp(ctrl_scroll, 0, std::max(0, kCtrlCount - visible));

                // Panel box.
                push_quad(verts, card_x, body_top, card_w, body_h, {0.07f, 0.10f, 0.15f, 1.0f});
                push_border(verts, card_x, body_top, card_w, body_h, float(scale), {0.20f, 0.32f, 0.48f, 1.0f});

                if (ctrl_scroll > 0) {
                    push_text(verts, card_x + card_w - cw * 4.0f, body_top + scale, scale, "^", {0.55f, 0.80f, 1.0f, 1.0f});
                }
                if (ctrl_scroll + visible < kCtrlCount) {
                    push_text(verts, card_x + card_w - cw * 4.0f, body_top + body_h - ch - scale, scale, "v", {0.55f, 0.80f, 1.0f, 1.0f});
                }

                for (int v = 0; v < visible && ctrl_scroll + v < kCtrlCount; ++v) {
                    const int i = ctrl_scroll + v;
                    const float ry = body_top + float(scale) * 3.0f + float(v) * row_h;
                    const bool sel = (i == ctrl_sel);
                    if (sel) {
                        const Color hi = binding ? Color{0.48f, 0.34f, 0.06f, 1.0f} : Color{0.15f, 0.34f, 0.56f, 1.0f};
                        push_quad(verts, card_x + float(scale) * 2.0f, ry - float(scale),
                                  card_w - float(scale) * 4.0f, row_h, hi);
                    }
                    std::string left, right;
                    if (i < kCtrlButtons) {
                        left = kCtrlNames[i];
                        right = (sel && binding) ? (bind_wait_release ? "RELEASE..." : "PRESS KEY...")
                                                 : format_labels(button_slot(ctrl_draft.mapping, i));
                    } else if (i == kCtrlDpadStick) {
                        left = "DPAD AS STICK";
                        right = dpad_mode_str(ctrl_draft.dpad_as_stick);
                    } else if (i == kCtrlDeadzone) {
                        left = "STICK DEADZONE";
                        char dzbuf[16];
                        std::snprintf(dzbuf, sizeof dzbuf, "%d%%", int(std::lround(ctrl_draft.stick_deadzone * 100.0f)));
                        right = dzbuf;
                    } else if (i == kCtrlLAnalog) {
                        left = "L ANALOG MODE";
                        right = analog_mode_str(ctrl_draft.l_analog);
                    } else if (i == kCtrlRAnalog) {
                        left = "R ANALOG MODE";
                        right = analog_mode_str(ctrl_draft.r_analog);
                    } else if (i == kCtrlPresetDefault) {
                        left = "PRESET: DEFAULT";
                        right = "NINTENDO LABEL";
                    } else if (i == kCtrlPresetComfort) {
                        left = "PRESET: COMFORT";
                        right = "R1=DRIFT Y=TRK";
                    } else if (i == kCtrlSave) {
                        left = "SAVE & BACK";
                        right = "CONTROLS.CFG";
                    } else {
                        left = "CANCEL";
                        right = "DISCARD EDITS";
                    }
                    const float ty = ry + (row_h - ch) * 0.5f - float(scale);
                    const Color tc = sel ? Color{1.0f, 1.0f, 1.0f, 1.0f} : Color{0.84f, 0.88f, 0.94f, 1.0f};
                    const Color vc = (sel && binding) ? Color{1.0f, 0.90f, 0.30f, 1.0f}
                                   : (i == kCtrlSave) ? Color{0.48f, 0.94f, 0.60f, 1.0f}
                                   : (i >= kCtrlPresetDefault) ? Color{0.58f, 0.84f, 1.0f, 1.0f}
                                                               : Color{0.96f, 0.82f, 0.40f, 1.0f};
                    push_text(verts, card_x + float(scale) * 5.0f, ty, scale, (sel ? "> " : "  ") + left, tc);
                    const std::string rdisp = upper_trunc(right, 18);
                    const float rx = card_x + card_w - float(rdisp.size()) * cw - float(scale) * 8.0f;
                    push_text(verts, rx, ty, scale, rdisp, vc);
                }
            } else if (screen == Screen::licenses) {
                push_quad(verts, card_x, body_top, card_w, body_h, {0.07f, 0.10f, 0.15f, 1.0f});
                push_border(verts, card_x, body_top, card_w, body_h, float(scale), {0.20f, 0.32f, 0.48f, 1.0f});
                const std::string pstr = "SAVE: " + upper_trunc(rksys.path.empty() ? "RKSYS.DAT" : rksys.path,
                                                                std::max<std::size_t>(24, std::size_t((card_w - 16.0f * scale) / cw) - 6));
                push_text(verts, card_x + float(scale) * 6.0f, body_top + float(scale) * 5.0f, scale, pstr, {0.58f, 0.72f, 0.88f, 1.0f});

                if (rksys_status != RksysStatus::ok) {
                    push_text(verts, card_x + float(scale) * 6.0f, body_top + ch + float(scale) * 14.0f, scale,
                              upper_trunc(rksys_err, 46), {1.0f, 0.56f, 0.45f, 1.0f});
                    const float rh = ch + float(scale) * 10.0f;
                    const float row_gap = float(scale) * 4.0f;
                    const float y0 = body_top + 2.0f * ch + float(scale) * 24.0f;
                    for (int i = 0; i < 2; ++i) {
                        const float ry = y0 + float(i) * (rh + row_gap);
                        const bool sel = (i == lic_sel);
                        push_quad(verts, card_x + float(scale) * 6.0f, ry, card_w - float(scale) * 12.0f, rh,
                                  sel ? Color{0.15f, 0.34f, 0.56f, 1.0f} : Color{0.09f, 0.12f, 0.18f, 1.0f});
                        push_border(verts, card_x + float(scale) * 6.0f, ry, card_w - float(scale) * 12.0f, rh, float(scale),
                                    sel ? Color{0.42f, 0.76f, 1.0f, 1.0f} : Color{0.18f, 0.24f, 0.34f, 1.0f});
                        const std::string left = (i == 0) ? "IMPORT MII (.MII/.MAE/.DAT)" : "BACK";
                        const std::string right = (i == 0) ? "SAVES/MIIS/" : "HOME";
                        const Color vc = (i == 0) ? Color{0.48f, 0.94f, 0.60f, 1.0f} : Color{0.58f, 0.84f, 1.0f, 1.0f};
                        const float ty = ry + (rh - ch) * 0.5f;
                        push_text(verts, card_x + float(scale) * 12.0f, ty, scale, (sel ? "> " : "  ") + left,
                                  sel ? Color{1.0f, 1.0f, 1.0f, 1.0f} : Color{0.84f, 0.88f, 0.94f, 1.0f});
                        const float rx = card_x + card_w - float(right.size()) * cw - float(scale) * 12.0f;
                        push_text(verts, rx, ty, scale, right, vc);
                    }
                } else {
                    const float list_top = body_top + ch + float(scale) * 11.0f;
                    const float row_gap = float(scale) * 3.0f;
                    const float row_h = std::min(ch + float(scale) * 10.0f, (body_h - ch - float(scale) * 20.0f) / 6.0f - row_gap);
                    for (int i = 0; i < 6; ++i) {
                        const float ry = list_top + float(i) * (row_h + row_gap);
                        const bool sel = (i == lic_sel);
                        const bool occupied = (i < 4) && rksys.slots[std::size_t(i)].occupied;
                        push_quad(verts, card_x + float(scale) * 4.0f, ry, card_w - float(scale) * 8.0f, row_h,
                                  sel ? Color{0.15f, 0.34f, 0.56f, 1.0f} : Color{0.09f, 0.12f, 0.18f, 1.0f});
                        push_border(verts, card_x + float(scale) * 4.0f, ry, card_w - float(scale) * 8.0f, row_h, float(scale),
                                    sel ? Color{0.42f, 0.76f, 1.0f, 1.0f} : Color{0.18f, 0.24f, 0.34f, 1.0f});
                        std::string left, right;
                        Color vc{0.62f, 0.68f, 0.76f, 1.0f};
                        if (i < 4) {
                            left = "LICENSE " + std::to_string(i + 1);
                            if (occupied) {
                                right = rksys.slots[std::size_t(i)].name.empty() ? "(UNNAMED)" : rksys.slots[std::size_t(i)].name;
                                vc = Color{0.96f, 0.84f, 0.42f, 1.0f};
                            } else {
                                right = "EMPTY";
                            }
                        } else if (i == 4) {
                            left = "IMPORT MII (.MII/.MAE/.DAT)";
                            right = "SAVES/MIIS/";
                            vc = Color{0.48f, 0.94f, 0.60f, 1.0f};
                        } else {
                            left = "BACK";
                            right = "HOME";
                            vc = Color{0.58f, 0.84f, 1.0f, 1.0f};
                        }
                        const float ty = ry + (row_h - ch) * 0.5f;
                        push_text(verts, card_x + float(scale) * 9.0f, ty, scale, (sel ? "> " : "  ") + left,
                                  sel ? Color{1.0f, 1.0f, 1.0f, 1.0f} : Color{0.84f, 0.88f, 0.94f, 1.0f});
                        const float rx = card_x + card_w - float(right.size()) * cw - float(scale) * 10.0f;
                        push_text(verts, rx, ty, scale, right, vc);
                    }
                    push_text(verts, card_x + float(scale) * 6.0f, body_top + body_h - ch - float(scale) * 4.0f, scale,
                              "BACKS UP ORIGINAL SAVE TO RKSYS.DAT.BAK", {0.58f, 0.72f, 0.88f, 1.0f});
                }
            } else if (screen == Screen::rename_license) {
                push_quad(verts, card_x, body_top, card_w, body_h, {0.07f, 0.10f, 0.15f, 1.0f});
                push_border(verts, card_x, body_top, card_w, body_h, float(scale), {0.20f, 0.32f, 0.48f, 1.0f});

                // Live name box.
                const float box_x = card_x + float(scale) * 8.0f;
                const float box_y = body_top + float(scale) * 6.0f;
                const float box_w = card_w - float(scale) * 16.0f;
                const float box_h = ch + float(scale) * 10.0f;
                push_quad(verts, box_x, box_y, box_w, box_h, {0.04f, 0.06f, 0.10f, 1.0f});
                push_border(verts, box_x, box_y, box_w, box_h, float(scale), {0.42f, 0.76f, 1.0f, 1.0f});
                std::string shown = name_buf;
                if (shown.size() < 10) shown.push_back('_');
                char slot_lbl[24];
                std::snprintf(slot_lbl, sizeof slot_lbl, "SLOT %d:", edit_slot + 1);
                push_text(verts, box_x + float(scale) * 6.0f, box_y + (box_h - ch) * 0.5f, scale, slot_lbl, {0.60f, 0.78f, 0.96f, 1.0f});
                push_text(verts, box_x + float(scale) * 6.0f + 9.0f * cw, box_y + (box_h - ch) * 0.5f, scale, shown, {1.0f, 0.92f, 0.45f, 1.0f});
                char len_lbl[16];
                std::snprintf(len_lbl, sizeof len_lbl, "%zu/10", name_buf.size());
                push_text(verts, box_x + box_w - float(std::strlen(len_lbl)) * cw - float(scale) * 6.0f,
                          box_y + (box_h - ch) * 0.5f, scale, len_lbl, {0.62f, 0.74f, 0.88f, 1.0f});

                // On-screen keyboard grid (5x9 chars + 4 action buttons).
                const float grid_top = box_y + box_h + float(scale) * 6.0f;
                const float gap = float(scale) * 2.5f;
                const float cell_w = (box_w - gap * float(kOskCols - 1)) / float(kOskCols);
                const float avail_h = body_top + body_h - grid_top - float(scale) * 14.0f;
                const float cell_h = std::min(ch + float(scale) * 8.0f, (avail_h - gap * float(kOskRows - 1)) / float(kOskRows));

                for (int r = 0; r < 5; ++r) {
                    for (int c = 0; c < kOskCols; ++c) {
                        const float kx = box_x + float(c) * (cell_w + gap);
                        const float ky = grid_top + float(r) * (cell_h + gap);
                        const bool sel = (r == osk_row && c == osk_col);
                        push_quad(verts, kx, ky, cell_w, cell_h,
                                  sel ? Color{0.18f, 0.46f, 0.74f, 1.0f} : Color{0.10f, 0.14f, 0.21f, 1.0f});
                        push_border(verts, kx, ky, cell_w, cell_h, float(scale) * 0.8f,
                                    sel ? Color{0.58f, 0.88f, 1.0f, 1.0f} : Color{0.20f, 0.28f, 0.40f, 1.0f});
                        std::string lbl = kOskGrid[r][c];
                        if (osk_lower && lbl.size() == 1 && lbl[0] >= 'A' && lbl[0] <= 'Z')
                            lbl[0] = char(lbl[0] - 'A' + 'a');
                        const float tx = kx + (cell_w - float(lbl.size()) * cw) * 0.5f;
                        const float ty = ky + (cell_h - ch) * 0.5f;
                        push_text(verts, tx, ty, scale, lbl, sel ? Color{1.0f, 1.0f, 1.0f, 1.0f} : Color{0.84f, 0.90f, 0.96f, 1.0f});
                    }
                }
                const float act_w = (box_w - gap * float(kOskActionCount - 1)) / float(kOskActionCount);
                const float act_y = grid_top + 5.0f * (cell_h + gap);
                for (int a = 0; a < kOskActionCount; ++a) {
                    const float ax = box_x + float(a) * (act_w + gap);
                    const bool sel = (osk_row == 5 && osk_col == a);
                    const bool is_save = (a == 3);
                    const bool is_case = (a == 0);
                    const Color base = is_save ? Color{0.12f, 0.34f, 0.22f, 1.0f}
                                     : (is_case && osk_lower) ? Color{0.20f, 0.28f, 0.42f, 1.0f}
                                                              : Color{0.12f, 0.15f, 0.22f, 1.0f};
                    const Color hi = is_save ? Color{0.20f, 0.58f, 0.34f, 1.0f} : Color{0.18f, 0.42f, 0.68f, 1.0f};
                    push_quad(verts, ax, act_y, act_w, cell_h, sel ? hi : base);
                    push_border(verts, ax, act_y, act_w, cell_h, float(scale),
                                sel ? Color{0.70f, 0.94f, 1.0f, 1.0f} : Color{0.24f, 0.34f, 0.48f, 1.0f});
                    const std::string lbl = (a == 0) ? (osk_lower ? "ABC" : "abc") : kOskActions[a];
                    const float tx = ax + (act_w - float(lbl.size()) * cw) * 0.5f;
                    const float ty = act_y + (cell_h - ch) * 0.5f;
                    push_text(verts, tx, ty, scale, lbl,
                              sel ? Color{1.0f, 1.0f, 1.0f, 1.0f}
                                  : (is_save ? Color{0.52f, 0.94f, 0.64f, 1.0f}
                                             : (is_case ? Color{0.64f, 0.86f, 1.0f, 1.0f} : Color{0.84f, 0.90f, 0.96f, 1.0f})));
                }
                if (edit_slot >= 0 && rksys.slots[std::size_t(edit_slot)].has_non_ascii) {
                    push_text(verts, box_x, body_top + body_h - ch - float(scale) * 3.0f, scale,
                              "NOTE: NON-ASCII CHARS SHOWN AS ?", {0.96f, 0.72f, 0.36f, 1.0f});
                }
            } else if (screen == Screen::import_mii) {
                push_quad(verts, card_x, body_top, card_w, body_h, {0.07f, 0.10f, 0.15f, 1.0f});
                push_border(verts, card_x, body_top, card_w, body_h, float(scale), {0.20f, 0.32f, 0.48f, 1.0f});

                const std::string target_lbl = (mii_link_slot < 0)
                    ? "TARGET: RFL_DB ONLY"
                    : ("TARGET: LINK SLOT " + std::to_string(mii_link_slot + 1));
                const Color target_c = (mii_link_slot < 0)
                    ? Color{0.58f, 0.84f, 1.0f, 1.0f}
                    : Color{0.98f, 0.86f, 0.38f, 1.0f};
                const float hdr_y = body_top + float(scale) * 5.0f;
                const std::size_t dir_max = std::max<std::size_t>(16, std::size_t((card_w - float(target_lbl.size() + 4) * cw) / cw));
                push_text(verts, card_x + float(scale) * 6.0f, hdr_y, scale,
                          upper_trunc("DIR: " + (mii_dir.empty() ? "SAVES/MIIS" : mii_dir), dir_max),
                          {0.58f, 0.72f, 0.88f, 1.0f});
                push_text(verts, card_x + card_w - float(target_lbl.size()) * cw - float(scale) * 6.0f,
                          hdr_y, scale, target_lbl, target_c);

                const float list_top = body_top + ch + float(scale) * 12.0f;
                const float list_h = body_h - 2.0f * ch - float(scale) * 20.0f;
                const float row_gap = float(scale) * 2.5f;
                const float row_h = ch + float(scale) * 7.0f;

                if (mii_entries.empty()) {
                    const std::string empty1 = "NO MII FILES FOUND IN SAVES/MIIS/";
                    const std::string empty2 = "COPY .MII .MAE .MIIGX .RSD OR RFL_DB.DAT";
                    const std::string empty3 = "THEN PRESS " + y_lbl + " TO RESCAN";
                    push_text(verts, card_x + float(scale) * 8.0f, list_top + float(scale) * 4.0f, scale,
                              empty1, {0.96f, 0.76f, 0.38f, 1.0f});
                    push_text(verts, card_x + float(scale) * 8.0f, list_top + ch + float(scale) * 10.0f, scale,
                              empty2, {0.74f, 0.82f, 0.92f, 1.0f});
                    push_text(verts, card_x + float(scale) * 8.0f, list_top + 2.0f * ch + float(scale) * 16.0f, scale,
                              empty3, {0.58f, 0.80f, 0.98f, 1.0f});

                    const float by = list_top + 3.0f * ch + float(scale) * 26.0f;
                    push_quad(verts, card_x + float(scale) * 4.0f, by, card_w - float(scale) * 8.0f, row_h,
                              {0.15f, 0.34f, 0.56f, 1.0f});
                    push_border(verts, card_x + float(scale) * 4.0f, by, card_w - float(scale) * 8.0f, row_h,
                                float(scale), {0.42f, 0.76f, 1.0f, 1.0f});
                    push_text(verts, card_x + float(scale) * 10.0f, by + (row_h - ch) * 0.5f, scale,
                              "> BACK", {1.0f, 1.0f, 1.0f, 1.0f});
                } else {
                    const int total_rows = int(mii_entries.size()) + 1;
                    const int visible = std::max(3, int(list_h / (row_h + row_gap)));
                    if (mii_sel < mii_scroll) mii_scroll = mii_sel;
                    if (mii_sel >= mii_scroll + visible) mii_scroll = mii_sel - visible + 1;
                    mii_scroll = std::clamp(mii_scroll, 0, std::max(0, total_rows - visible));

                    if (mii_scroll > 0)
                        push_text(verts, card_x + card_w - cw * 3.0f, list_top - ch * 0.2f, scale, "^", {0.55f, 0.80f, 1.0f, 1.0f});
                    if (mii_scroll + visible < total_rows)
                        push_text(verts, card_x + card_w - cw * 3.0f, list_top + list_h - ch, scale, "v", {0.55f, 0.80f, 1.0f, 1.0f});

                    for (int v = 0; v < visible && mii_scroll + v < total_rows; ++v) {
                        const int i = mii_scroll + v;
                        const float ry = list_top + float(v) * (row_h + row_gap);
                        const bool sel = (i == mii_sel);
                        push_quad(verts, card_x + float(scale) * 4.0f, ry, card_w - float(scale) * 8.0f, row_h,
                                  sel ? Color{0.15f, 0.34f, 0.56f, 1.0f} : Color{0.09f, 0.12f, 0.18f, 1.0f});
                        push_border(verts, card_x + float(scale) * 4.0f, ry, card_w - float(scale) * 8.0f, row_h, float(scale),
                                    sel ? Color{0.42f, 0.76f, 1.0f, 1.0f} : Color{0.18f, 0.24f, 0.34f, 1.0f});
                        std::string left, right;
                        Color vc{0.48f, 0.94f, 0.60f, 1.0f};
                        if (i < int(mii_entries.size())) {
                            const MiiImportEntry& e = mii_entries[std::size_t(i)];
                            if (e.valid && !e.mii_name.empty()) left = e.mii_name + " (" + e.filename + ")";
                            else left = e.filename;
                            right = upper_trunc(e.detail, 20);
                            if (!e.valid) vc = {1.0f, 0.52f, 0.42f, 1.0f};
                            else if (e.kind == MiiImportKind::rfl_db) vc = {0.98f, 0.84f, 0.40f, 1.0f};
                        } else {
                            left = "BACK";
                            right = "LICENSES";
                            vc = {0.58f, 0.84f, 1.0f, 1.0f};
                        }
                        const std::size_t left_max = std::max<std::size_t>(12, std::size_t((card_w - float(right.size() + 6) * cw) / cw));
                        const float ty = ry + (row_h - ch) * 0.5f;
                        push_text(verts, card_x + float(scale) * 9.0f, ty, scale,
                                  (sel ? "> " : "  ") + upper_trunc(left, left_max),
                                  sel ? Color{1.0f, 1.0f, 1.0f, 1.0f} : Color{0.84f, 0.88f, 0.94f, 1.0f});
                        const float rx = card_x + card_w - float(right.size()) * cw - float(scale) * 10.0f;
                        push_text(verts, rx, ty, scale, right, vc);
                    }
                }
                push_text(verts, card_x + float(scale) * 6.0f, body_top + body_h - ch - float(scale) * 4.0f, scale,
                          "BACKS UP RFL_DB.DAT (.BAK) - L/R CYCLES SLOT LINK", {0.58f, 0.72f, 0.88f, 1.0f});
            } else if (screen == Screen::settings) {
                const float row_gap = float(scale) * 2.0f;
                const float row_h = std::min(ch + float(scale) * 7.0f, (body_h - float(scale) * 4.0f) / kSetCount - row_gap);
                const char* names[kSetCount] = {
                    "FRAME RATE CAP",
                    "RENDER QUALITY",
                    "INTERNAL EFB HEIGHT",
                    "GL TASK QUEUE",
                    "SHOW FPS (SEL+DN)",
                    "SHADER MODE",
                    "COPY MODE",
                    "COPY DIAG DUMP",
                    "IOS TRACE LOG",
                    "LAUNCHER ON BOOT",
                    "SAVE & BACK",
                    "RESET DEFAULTS",
                    "CANCEL",
                };
                std::string vals[kSetCount];
                vals[kSetDrawRate] = (set_draft.draw_rate == 30) ? "30 FPS CAP" : "AUTO (60 FPS)";
                const int eff_efb_h = set_draft.copy_sync ? 528 : set_draft.efb_height;
                vals[kSetRenderQuality] = render_quality_label(set_draft.render_scale, eff_efb_h);
                vals[kSetEfbHeight] = set_draft.copy_sync ? "528 (SYNC)" : std::to_string(set_draft.efb_height);
                vals[kSetQueue] = set_draft.queued_tasks ? std::to_string(set_draft.queued_tasks) : "AUTO";
                vals[kSetShowFps] = set_draft.show_fps ? "ON" : "OFF";
                vals[kSetShaderSync] = set_draft.shader_sync ? "SYNC (WAIT NEW)" : "BG (SKIP NEW)";
                vals[kSetCopySync] = set_draft.copy_sync ? "CPU SYNC (DIAG)" : "GPU FAST";
                vals[kSetCopyDiag] = set_draft.copy_diag ? "ON (SAVES/DIAG)" : "OFF";
                vals[kSetIosTrace] = set_draft.ios_trace ? "ON (DEBUG)" : "OFF";
                vals[kSetShowLauncher] = set_draft.show_launcher ? "ON" : "OFF (HOLD L1)";
                vals[kSetSave] = "LAUNCHER.CFG";
                vals[kSetReset] = "RESTORE";
                vals[kSetCancel] = "DISCARD EDITS";
                for (int i = 0; i < kSetCount; ++i) {
                    const float ry = body_top + float(i) * (row_h + row_gap);
                    const bool sel = (i == set_sel);
                    push_quad(verts, card_x, ry, card_w, row_h,
                              sel ? Color{0.15f, 0.34f, 0.56f, 1.0f} : Color{0.09f, 0.12f, 0.18f, 1.0f});
                    push_border(verts, card_x, ry, card_w, row_h, float(scale),
                                sel ? Color{0.42f, 0.76f, 1.0f, 1.0f} : Color{0.18f, 0.24f, 0.34f, 1.0f});
                    const float ty = ry + (row_h - ch) * 0.5f;
                    const Color vc = (i == kSetSave) ? Color{0.48f, 0.94f, 0.60f, 1.0f} : Color{0.96f, 0.82f, 0.40f, 1.0f};
                    push_text(verts, card_x + float(scale) * 6.0f, ty, scale, std::string(sel ? "> " : "  ") + names[i],
                              sel ? Color{1.0f, 1.0f, 1.0f, 1.0f} : Color{0.84f, 0.88f, 0.94f, 1.0f});
                    const float rx = card_x + card_w - float(vals[i].size()) * cw - float(scale) * 6.0f;
                    push_text(verts, rx, ty, scale, vals[i], vc);
                }
            } else if (screen == Screen::input_test) {
                push_quad(verts, card_x, body_top, card_w, body_h, {0.07f, 0.10f, 0.15f, 1.0f});
                push_border(verts, card_x, body_top, card_w, body_h, float(scale), {0.20f, 0.32f, 0.48f, 1.0f});

                if (!raw_pad.connected) {
                    push_text(verts, card_x + float(scale) * 6.0f, body_top + float(scale) * 10.0f, scale,
                              "NO SDL GAMECONTROLLER DETECTED", {1.0f, 0.45f, 0.40f, 1.0f});
                } else {
                    const struct {
                        Input in;
                        const char* lbl;
                    } pills[] = {
                        {Input::east, "EAST(A)"},      {Input::south, "SOUTH(B)"},   {Input::north, "NORTH(X)"},
                        {Input::west, "WEST(Y)"},      {Input::left_shoulder, "L1"}, {Input::right_shoulder, "R1"},
                        {Input::left_trigger, "L2"},   {Input::right_trigger, "R2"}, {Input::back, "SELECT"},
                        {Input::start, "START"},       {Input::guide, "MENU"},       {Input::left_stick, "L3"},
                        {Input::right_stick, "R3"},    {Input::dpad_up, "UP"},       {Input::dpad_down, "DOWN"},
                        {Input::dpad_left, "LEFT"},    {Input::dpad_right, "RIGHT"},
                    };
                    const int pcols = 4;
                    const float gap = float(scale) * 3.0f;
                    const float pw = (card_w - float(scale) * 12.0f - gap * float(pcols - 1)) / float(pcols);
                    const float ph = ch + float(scale) * 6.0f;
                    for (int i = 0; i < 17; ++i) {
                        const int col = i % pcols;
                        const int row = i / pcols;
                        const float px = card_x + float(scale) * 6.0f + float(col) * (pw + gap);
                        const float py = body_top + float(scale) * 6.0f + float(row) * (ph + gap);
                        const bool held = (pad_bits & bit(pills[i].in)) != 0;
                        push_quad(verts, px, py, pw, ph,
                                  held ? Color{0.16f, 0.62f, 0.30f, 1.0f} : Color{0.11f, 0.15f, 0.22f, 1.0f});
                        push_border(verts, px, py, pw, ph, float(scale) * 0.8f,
                                    held ? Color{0.52f, 1.0f, 0.68f, 1.0f} : Color{0.24f, 0.32f, 0.44f, 1.0f});
                        push_text(verts, px + float(scale) * 3.0f, py + (ph - ch) * 0.5f, scale, pills[i].lbl,
                                  held ? Color{1.0f, 1.0f, 1.0f, 1.0f} : Color{0.72f, 0.78f, 0.88f, 1.0f});
                    }

                    // Stick crosshair & axes readout.
                    const float sy = body_top + float(scale) * 6.0f + 5.0f * (ph + gap) + float(scale) * 4.0f;
                    const float box = std::min(float(scale) * 34.0f, body_h - (sy - body_top) - float(scale) * 16.0f);
                    if (box > float(scale) * 12.0f) {
                        const float bx = card_x + float(scale) * 6.0f;
                        push_quad(verts, bx, sy, box, box, {0.05f, 0.08f, 0.12f, 1.0f});
                        push_border(verts, bx, sy, box, box, float(scale), {0.30f, 0.44f, 0.62f, 1.0f});
                        push_quad(verts, bx + box * 0.5f - 1.0f, sy, 2.0f, box, {0.18f, 0.26f, 0.38f, 1.0f});
                        push_quad(verts, bx, sy + box * 0.5f - 1.0f, box, 2.0f, {0.18f, 0.26f, 0.38f, 1.0f});
                        const float dot_x = bx + box * (0.5f + 0.45f * (float(raw_pad.left_x) / 32768.0f));
                        const float dot_y = sy + box * (0.5f + 0.45f * (float(raw_pad.left_y) / 32768.0f));
                        const float ds = float(scale) * 3.0f;
                        push_quad(verts, dot_x - ds * 0.5f, dot_y - ds * 0.5f, ds, ds, {0.42f, 0.96f, 0.58f, 1.0f});

                        char buf[64];
                        const float tx = bx + box + float(scale) * 8.0f;
                        std::snprintf(buf, sizeof buf, "L-STK: %6d, %6d", int(raw_pad.left_x), int(raw_pad.left_y));
                        push_text(verts, tx, sy + float(scale) * 2.0f, scale, buf, {0.86f, 0.92f, 1.0f, 1.0f});
                        std::snprintf(buf, sizeof buf, "R-STK: %6d, %6d", int(raw_pad.right_x), int(raw_pad.right_y));
                        push_text(verts, tx, sy + ch + float(scale) * 6.0f, scale, buf, {0.72f, 0.80f, 0.92f, 1.0f});
                        std::snprintf(buf, sizeof buf, "TRIG L2:%5d R2:%5d", int(raw_pad.left_trigger), int(raw_pad.right_trigger));
                        push_text(verts, tx, sy + 2.0f * ch + float(scale) * 10.0f, scale, buf, {0.96f, 0.84f, 0.46f, 1.0f});
                    }
                }

                // Exit hold progress bar.
                if (test_hold_active) {
                    const float frac = std::clamp(float(now - test_hold_start) / float(kTestExitHoldNs), 0.0f, 1.0f);
                    const float bw = card_w - float(scale) * 12.0f;
                    const float bh = float(scale) * 5.0f;
                    const float bx = card_x + float(scale) * 6.0f;
                    const float by = body_top + body_h - bh - float(scale) * 4.0f;
                    push_quad(verts, bx, by, bw, bh, {0.16f, 0.20f, 0.28f, 1.0f});
                    push_quad(verts, bx, by, bw * frac, bh, {1.0f, 0.82f, 0.25f, 1.0f});
                }
            } else if (screen == Screen::updating) {
                Color bg_c{0.07f, 0.11f, 0.18f, 1.0f};
                Color bd_c{0.34f, 0.72f, 1.0f, 1.0f};
                Color chk_a{0.92f, 0.96f, 1.0f, 1.0f};
                Color chk_b{0.10f, 0.15f, 0.24f, 1.0f};
                Color head_c{1.0f, 0.90f, 0.36f, 1.0f};
                std::string line1, line2, sub;

                if (update_phase == UpdatePhase::checking) {
                    const int phase_tick = int(((now - update_start_ns) / 350000000ull) % 4ull);
                    line1 = "READY, SET, GO!";
                    line2 = "CHECK GITHUB";
                    sub = std::string("CHECKING & DOWNLOADING") + std::string(std::size_t(phase_tick), '.');
                } else if (update_phase == UpdatePhase::crashed) {
                    bg_c = {0.18f, 0.07f, 0.08f, 1.0f};
                    bd_c = {1.0f, 0.34f, 0.30f, 1.0f};
                    chk_a = {1.0f, 0.36f, 0.30f, 1.0f};
                    chk_b = {0.20f, 0.08f, 0.09f, 1.0f};
                    head_c = {1.0f, 0.86f, 0.80f, 1.0f};
                    line1 = "OH NO!";
                    line2 = "THERE IS A CRASH!";
                    sub = update_detail;
                } else {
                    bg_c = {0.07f, 0.16f, 0.10f, 1.0f};
                    bd_c = {0.38f, 0.94f, 0.54f, 1.0f};
                    chk_a = {0.96f, 1.0f, 0.96f, 1.0f};
                    chk_b = {0.10f, 0.28f, 0.16f, 1.0f};
                    head_c = {0.58f, 1.0f, 0.68f, 1.0f};
                    line1 = "CLEAR TO LEAVE";
                    line2 = "THE PITSTOP!";
                    sub = update_detail;
                }

                push_quad(verts, card_x, body_top, card_w, body_h, bg_c);
                push_border(verts, card_x, body_top, card_w, body_h, float(scale) * 1.5f, bd_c);
                const float strip_h = float(scale) * 8.0f;
                const float sq = float(scale) * 4.0f;
                push_checkered_bar(verts, card_x + float(scale) * 2.0f, body_top + float(scale) * 2.0f,
                                   card_w - float(scale) * 4.0f, strip_h, sq, chk_a, chk_b);
                push_checkered_bar(verts, card_x + float(scale) * 2.0f, body_top + body_h - strip_h - float(scale) * 2.0f,
                                   card_w - float(scale) * 4.0f, strip_h, sq, chk_a, chk_b);

                const int big_scale = std::max(scale, std::min(scale * 2, int((card_w - 16.0f * float(scale)) / (18.0f * 6.0f))));
                const float big_cw = 6.0f * float(big_scale);
                const float big_ch = 8.0f * float(big_scale);
                const float mid_y = body_top + body_h * 0.5f;

                // Animated 3-light racing gantry above headline.
                const float light_sz = float(scale) * 8.0f;
                const float light_gap = float(scale) * 6.0f;
                const float total_lw = 3.0f * light_sz + 2.0f * light_gap;
                const float lx0 = card_x + (card_w - total_lw) * 0.5f;
                const float ly = mid_y - big_ch * 1.9f - light_sz;
                const int active_light = int(((now - update_start_ns) / 450000000ull) % 3ull);
                for (int i = 0; i < 3; ++i) {
                    Color lc_on = (i == 0) ? Color{1.0f, 0.25f, 0.22f, 1.0f}
                                : (i == 1) ? Color{1.0f, 0.80f, 0.20f, 1.0f}
                                           : Color{0.30f, 0.96f, 0.45f, 1.0f};
                    Color lc_off{0.18f, 0.20f, 0.24f, 1.0f};
                    bool lit = (update_phase == UpdatePhase::pitstop_clear) ? (i == 2)
                             : (update_phase == UpdatePhase::crashed)       ? (i == 0)
                                                                            : (i <= active_light);
                    const float lx = lx0 + float(i) * (light_sz + light_gap);
                    push_quad(verts, lx, ly, light_sz, light_sz, lit ? lc_on : lc_off);
                    push_border(verts, lx, ly, light_sz, light_sz, float(scale), {0.06f, 0.08f, 0.12f, 1.0f});
                }

                const float l1x = card_x + (card_w - float(line1.size()) * big_cw) * 0.5f;
                const float l2x = card_x + (card_w - float(line2.size()) * big_cw) * 0.5f;
                push_text(verts, l1x, mid_y - big_ch * 1.2f, big_scale, line1, head_c);
                push_text(verts, l2x, mid_y + float(scale) * 2.0f, big_scale, line2, {1.0f, 1.0f, 1.0f, 1.0f});

                if (!sub.empty()) {
                    const std::size_t sub_max = std::max<std::size_t>(18, std::size_t((card_w - 16.0f * float(scale)) / cw));
                    const std::string sub_disp = trunc_str(sub, sub_max);
                    const float sx = card_x + (card_w - float(sub_disp.size()) * cw) * 0.5f;
                    push_text(verts, sx, mid_y + big_ch + float(scale) * 10.0f, scale, sub_disp, {0.86f, 0.90f, 0.96f, 1.0f});
                }
            }

            canvas.flush(w, h, verts, true, {0.04f, 0.06f, 0.10f, 1.0f});
            SDL_GL_SwapWindow(window);
        } else {
            SDL_Delay(16);
        }
    }

    if (updater_thread.joinable()) updater_thread.join();

    if (result == LauncherResult::play) {
        wait_all_released(400);
        say("Launcher: starting Mario Kart Wii" + (active_label.empty() ? "" : (" (" + active_label + ")")) + "\n");
    } else if (result == LauncherResult::dump_region) {
        wait_all_released(250);
        say("Launcher: dumping selected region disc to cache\n");
    } else if (result == LauncherResult::dump_all_regions) {
        wait_all_released(250);
        say("Launcher: dumping all found region discs to cache\n");
    } else if (result == LauncherResult::prebuild) {
        wait_all_released(250);
        say("Launcher: prebuilding shaders\n");
    } else if (result == LauncherResult::relaunch) {
        wait_all_released(250);
        say("Launcher: update installed; relaunching\n");
    } else if (result == LauncherResult::update) {
        wait_all_released(250);
        say("Launcher: checking GitHub for updates\n");
    } else {
        say("Launcher: quit selected\n");
    }
    canvas.destroy();
    return result;
}

} // namespace gcrt
