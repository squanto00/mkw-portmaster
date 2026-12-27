#include "remap_ui.hpp"

#include <GLES3/gl31.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace gcrt {
namespace {

using starlet::host::bit;
using starlet::host::Gamepad;
using starlet::host::Input;

constexpr int kButtonRows = 12;
constexpr int kRowDpadStick = 12;
constexpr int kRowSave = 13;
constexpr int kRowReset = 14;
constexpr int kRowCancel = 15;
constexpr int kRowExitLauncher = 16;
constexpr int kTotalRows = 17;

constexpr std::uint64_t kComboHoldNs = 800000000ull;   // 0.8s
constexpr std::uint64_t kBindTimeoutNs = 3000000000ull; // 3.0s
constexpr std::uint64_t kRepeatDelayNs = 350000000ull;
constexpr std::uint64_t kRepeatRateNs = 110000000ull;

const char* kRowNames[kButtonRows] = {
    "A (GAS)",    "B (BRAKE)", "X",         "Y",
    "L (ITEM)",   "R (DRIFT)", "Z",         "START",
    "D-UP(TRK)",  "D-DOWN",    "D-LEFT",    "D-RIGHT",
};

const char* dpad_mode_label(DpadStickMode mode) {
    switch (mode) {
    case DpadStickMode::on: return "ON (SELECT=DPAD)";
    case DpadStickMode::off: return "OFF";
    default: return "AUTO";
    }
}

std::uint32_t raw_mask(const Gamepad& pad, std::int16_t threshold) {
    if (!pad.connected) return 0;
    std::uint32_t m = 0;
    for (unsigned i = 0; i <= unsigned(Input::right_trigger); ++i)
        if (starlet::host::pressed(pad, Input(i), threshold)) m |= (1u << i);
    return m;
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

std::string make_hint(const MenuNav& nav) {
    std::string h = short_bind_label(nav.confirm) + ":BIND "
                  + short_bind_label(nav.clear) + ":CLR "
                  + short_bind_label(nav.save) + ":SAVE "
                  + short_bind_label(nav.back) + ":BACK";
    if (h.size() > 40) h.resize(40);
    return h;
}

// Compact 5x7 uppercase ASCII bitmap font (bit 4 = left column, bit 0 = right column).
std::array<std::uint8_t, 7> glyph(char c) {
    if (c >= 'a' && c <= 'z') c = char(c - 'a' + 'A');
    switch (c) {
    case 'A': return {0x0E, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
    case 'B': return {0x1E, 0x11, 0x11, 0x1E, 0x11, 0x11, 0x1E};
    case 'C': return {0x0E, 0x11, 0x10, 0x10, 0x10, 0x11, 0x0E};
    case 'D': return {0x1C, 0x12, 0x11, 0x11, 0x11, 0x12, 0x1C};
    case 'E': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x1F};
    case 'F': return {0x1F, 0x10, 0x10, 0x1E, 0x10, 0x10, 0x10};
    case 'G': return {0x0E, 0x11, 0x10, 0x17, 0x11, 0x11, 0x0F};
    case 'H': return {0x11, 0x11, 0x11, 0x1F, 0x11, 0x11, 0x11};
    case 'I': return {0x0E, 0x04, 0x04, 0x04, 0x04, 0x04, 0x0E};
    case 'J': return {0x07, 0x02, 0x02, 0x02, 0x12, 0x12, 0x0C};
    case 'K': return {0x11, 0x12, 0x14, 0x18, 0x14, 0x12, 0x11};
    case 'L': return {0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x1F};
    case 'M': return {0x11, 0x1B, 0x15, 0x15, 0x11, 0x11, 0x11};
    case 'N': return {0x11, 0x19, 0x15, 0x13, 0x11, 0x11, 0x11};
    case 'O': return {0x0E, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
    case 'P': return {0x1E, 0x11, 0x11, 0x1E, 0x10, 0x10, 0x10};
    case 'Q': return {0x0E, 0x11, 0x11, 0x11, 0x15, 0x12, 0x0D};
    case 'R': return {0x1E, 0x11, 0x11, 0x1E, 0x14, 0x12, 0x11};
    case 'S': return {0x0F, 0x10, 0x10, 0x0E, 0x01, 0x01, 0x1E};
    case 'T': return {0x1F, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04};
    case 'U': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x0E};
    case 'V': return {0x11, 0x11, 0x11, 0x11, 0x11, 0x0A, 0x04};
    case 'W': return {0x11, 0x11, 0x11, 0x15, 0x15, 0x1B, 0x11};
    case 'X': return {0x11, 0x11, 0x0A, 0x04, 0x0A, 0x11, 0x11};
    case 'Y': return {0x11, 0x11, 0x0A, 0x04, 0x04, 0x04, 0x04};
    case 'Z': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F};
    case '0': return {0x0E, 0x11, 0x13, 0x15, 0x19, 0x11, 0x0E};
    case '1': return {0x04, 0x0C, 0x04, 0x04, 0x04, 0x04, 0x0E};
    case '2': return {0x0E, 0x11, 0x01, 0x02, 0x04, 0x08, 0x1F};
    case '3': return {0x1E, 0x01, 0x01, 0x0E, 0x01, 0x01, 0x1E};
    case '4': return {0x02, 0x06, 0x0A, 0x12, 0x1F, 0x02, 0x02};
    case '5': return {0x1F, 0x10, 0x1E, 0x01, 0x01, 0x11, 0x0E};
    case '6': return {0x06, 0x08, 0x10, 0x1E, 0x11, 0x11, 0x0E};
    case '7': return {0x1F, 0x01, 0x02, 0x04, 0x08, 0x08, 0x08};
    case '8': return {0x0E, 0x11, 0x11, 0x0E, 0x11, 0x11, 0x0E};
    case '9': return {0x0E, 0x11, 0x11, 0x0F, 0x01, 0x02, 0x0C};
    case '-': return {0x00, 0x00, 0x00, 0x1F, 0x00, 0x00, 0x00};
    case '+': return {0x00, 0x04, 0x04, 0x1F, 0x04, 0x04, 0x00};
    case '=': return {0x00, 0x00, 0x1F, 0x00, 0x1F, 0x00, 0x00};
    case ':': return {0x00, 0x04, 0x04, 0x00, 0x04, 0x04, 0x00};
    case '.': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x0C, 0x0C};
    case ',': return {0x00, 0x00, 0x00, 0x00, 0x04, 0x04, 0x08};
    case '/': return {0x01, 0x01, 0x02, 0x04, 0x08, 0x10, 0x10};
    case '(': return {0x02, 0x04, 0x08, 0x08, 0x08, 0x04, 0x02};
    case ')': return {0x08, 0x04, 0x02, 0x02, 0x02, 0x04, 0x08};
    case '>': return {0x10, 0x08, 0x04, 0x02, 0x04, 0x08, 0x10};
    case '<': return {0x02, 0x04, 0x08, 0x10, 0x08, 0x04, 0x02};
    case '&': return {0x0C, 0x12, 0x14, 0x08, 0x15, 0x12, 0x0D};
    case '!': return {0x04, 0x04, 0x04, 0x04, 0x04, 0x00, 0x04};
    case '_': return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x1F};
    default:  return {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    }
}

struct Color {
    float r, g, b, a;
};

struct Vertex {
    float x, y, r, g, b, a;
};

struct DrawSnapshot {
    bool open = false;
    int selected = 0;
    bool binding = false;
    bool wait_release = false;
    std::string rows[kTotalRows];
    std::string status;
    std::string hint;
};

struct RuntimeState {
    std::mutex mu;
    DrawSnapshot snap;
    std::atomic<bool> open{false};

    ControlsConfig draft{};
    std::string hint = "A:BIND Y:CLR ST:SAVE B:CANCEL";
    bool by_label = true;
    RemapUi::Logger logger;

    bool combo_active = false;
    std::uint64_t combo_start_ns = 0;
    bool wait_open_release = false;
    bool drain_close_release = false;

    std::uint32_t prev_mask = 0;
    int repeat_dir = 0;
    std::uint64_t repeat_next_ns = 0;

    bool binding = false;
    bool bind_wait_release = false;
    std::uint64_t bind_deadline_ns = 0;
    std::string status;
    std::uint64_t status_until_ns = 0;

    // GL state owned exclusively by the GL submission thread.
    bool gl_ready = false;
    bool gl_failed = false;
    GLuint program = 0;
    GLuint vao = 0;
    GLuint vbo = 0;
    GLint loc_screen = -1;
};

RuntimeState g_state;

void emit_log(const std::string& msg) {
    if (g_state.logger) g_state.logger(msg.c_str());
}

void rebuild_snapshot_locked() {
    auto& s = g_state.snap;
    s.open = g_state.open.load(std::memory_order_relaxed);
    s.binding = g_state.binding;
    s.wait_release = g_state.bind_wait_release;
    s.status = g_state.status;
    s.hint = g_state.hint;
    for (int i = 0; i < kButtonRows; ++i) {
        s.rows[i] = format_labels(button_slot(g_state.draft.mapping, i));
    }
    s.rows[kRowDpadStick] = dpad_mode_label(g_state.draft.dpad_as_stick);
    s.rows[kRowSave] = "SAVE TO CONTROLS.CFG";
    s.rows[kRowReset] = "RESET TO DEFAULTS";
    s.rows[kRowExitLauncher] = "RELAUNCH MENU";
    s.rows[kRowCancel] = "EXIT WITHOUT SAVING";
}

void push_quad(std::vector<Vertex>& verts, float x, float y, float w, float h, const Color& c) {
    const float x2 = x + w, y2 = y + h;
    verts.push_back({x, y, c.r, c.g, c.b, c.a});
    verts.push_back({x2, y, c.r, c.g, c.b, c.a});
    verts.push_back({x2, y2, c.r, c.g, c.b, c.a});
    verts.push_back({x, y, c.r, c.g, c.b, c.a});
    verts.push_back({x2, y2, c.r, c.g, c.b, c.a});
    verts.push_back({x, y2, c.r, c.g, c.b, c.a});
}

void push_text(std::vector<Vertex>& verts, float x, float y, int scale, const std::string& text, const Color& c) {
    float cx = x;
    const float s = float(scale);
    for (char ch : text) {
        const auto rows = glyph(ch);
        for (int ry = 0; ry < 7; ++ry) {
            const std::uint8_t bits = rows[ry];
            if (!bits) continue;
            for (int rx = 0; rx < 5; ++rx) {
                if ((bits >> (4 - rx)) & 1) {
                    push_quad(verts, cx + rx * s, y + ry * s, s, s, c);
                }
            }
        }
        cx += 6.0f * s;
    }
}

GLuint compile_shader(GLenum type, const char* src) {
    GLuint sh = glCreateShader(type);
    glShaderSource(sh, 1, &src, nullptr);
    glCompileShader(sh);
    GLint ok = 0;
    glGetShaderiv(sh, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char logbuf[256] = {};
        glGetShaderInfoLog(sh, sizeof logbuf, nullptr, logbuf);
        emit_log(std::string("RemapUI shader compile error: ") + logbuf + "\n");
        glDeleteShader(sh);
        return 0;
    }
    return sh;
}

bool ensure_gl() {
    if (g_state.gl_ready) return true;
    if (g_state.gl_failed) return false;
    static const char* kVert =
        "#version 310 es\n"
        "layout(location = 0) in vec2 a_pos;\n"
        "layout(location = 1) in vec4 a_col;\n"
        "uniform vec2 u_screen;\n"
        "out vec4 v_col;\n"
        "void main() {\n"
        "    vec2 ndc = vec2(a_pos.x / u_screen.x * 2.0 - 1.0, 1.0 - a_pos.y / u_screen.y * 2.0);\n"
        "    gl_Position = vec4(ndc, 0.0, 1.0);\n"
        "    v_col = a_col;\n"
        "}\n";
    static const char* kFrag =
        "#version 310 es\n"
        "precision mediump float;\n"
        "in vec4 v_col;\n"
        "out vec4 out_col;\n"
        "void main() { out_col = v_col; }\n";
    GLuint vs = compile_shader(GL_VERTEX_SHADER, kVert);
    GLuint fs = compile_shader(GL_FRAGMENT_SHADER, kFrag);
    if (!vs || !fs) {
        if (vs) glDeleteShader(vs);
        if (fs) glDeleteShader(fs);
        g_state.gl_failed = true;
        return false;
    }
    GLuint prog = glCreateProgram();
    glAttachShader(prog, vs);
    glAttachShader(prog, fs);
    glLinkProgram(prog);
    glDeleteShader(vs);
    glDeleteShader(fs);
    GLint ok = 0;
    glGetProgramiv(prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        char logbuf[256] = {};
        glGetProgramInfoLog(prog, sizeof logbuf, nullptr, logbuf);
        emit_log(std::string("RemapUI shader link error: ") + logbuf + "\n");
        glDeleteProgram(prog);
        g_state.gl_failed = true;
        return false;
    }
    g_state.program = prog;
    g_state.loc_screen = glGetUniformLocation(prog, "u_screen");
    glGenVertexArrays(1, &g_state.vao);
    glGenBuffers(1, &g_state.vbo);
    glBindVertexArray(g_state.vao);
    glBindBuffer(GL_ARRAY_BUFFER, g_state.vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(0));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(Vertex), reinterpret_cast<void*>(2 * sizeof(float)));
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    g_state.gl_ready = true;
    return true;
}

} // namespace

void RemapUi::init(const ControlsConfig& active, bool by_label, bool open_on_start, Logger logger) {
    std::lock_guard<std::mutex> lock(g_state.mu);
    g_state.draft = active;
    g_state.hint = make_hint(menu_nav_from_config(active));
    g_state.by_label = by_label;
    g_state.logger = std::move(logger);
    g_state.binding = false;
    g_state.bind_wait_release = false;
    g_state.combo_active = false;
    g_state.drain_close_release = false;
    g_state.prev_mask = 0;
    g_state.repeat_dir = 0;
    g_state.snap.selected = 0;
    g_state.status.clear();
    g_state.status_until_ns = 0;
    g_state.open.store(open_on_start, std::memory_order_relaxed);
    g_state.wait_open_release = open_on_start;
    if (open_on_start) {
        g_state.status = "SELECT A ROW TO REMAP";
        emit_log("Controls: opened on-screen remapper (--remap)\n");
    }
    rebuild_snapshot_locked();
}

bool RemapUi::is_open() const {
    return g_state.open.load(std::memory_order_relaxed);
}

bool RemapUi::update(const Gamepad& raw_pad, std::uint64_t now_ns, ControlsConfig& active_cfg,
                     bool& saved_out, bool& exit_to_launcher_out) {
    saved_out = false;
    exit_to_launcher_out = false;
    const std::uint32_t mask = raw_mask(raw_pad, active_cfg.trigger_threshold);
    const MenuNav nav = menu_nav_from_config(active_cfg);
    std::lock_guard<std::mutex> lock(g_state.mu);

    if (!g_state.open.load(std::memory_order_relaxed)) {
        if (g_state.drain_close_release) {
            if (mask == 0) g_state.drain_close_release = false;
            g_state.prev_mask = mask;
            return true;
        }
        // Trigger combo: Select + L1 + R1 held for 0.8 seconds (does not conflict with Select+Start exit).
        constexpr std::uint32_t kOpenCombo =
            bit(Input::back) | bit(Input::left_shoulder) | bit(Input::right_shoulder);
        if ((mask & kOpenCombo) == kOpenCombo) {
            if (!g_state.combo_active) {
                g_state.combo_active = true;
                g_state.combo_start_ns = now_ns;
            } else if (now_ns - g_state.combo_start_ns >= kComboHoldNs) {
                g_state.combo_active = false;
                g_state.draft = active_cfg;
                g_state.hint = make_hint(nav);
                g_state.binding = false;
                g_state.bind_wait_release = false;
                g_state.wait_open_release = true;
                g_state.snap.selected = 0;
                g_state.status = "RELEASE BUTTONS...";
                g_state.status_until_ns = 0;
                g_state.open.store(true, std::memory_order_relaxed);
                rebuild_snapshot_locked();
                emit_log("Controls: opened on-screen remapper\n");
                g_state.prev_mask = mask;
                return true;
            }
        } else {
            g_state.combo_active = false;
        }
        g_state.prev_mask = mask;
        return false;
    }

    if (g_state.wait_open_release) {
        if (mask == 0) {
            g_state.wait_open_release = false;
            g_state.status.clear();
            rebuild_snapshot_locked();
        }
        g_state.prev_mask = mask;
        return true;
    }

    const std::uint32_t pressed = mask & ~g_state.prev_mask;
    g_state.prev_mask = mask;

    if (g_state.status_until_ns && now_ns >= g_state.status_until_ns) {
        g_state.status.clear();
        g_state.status_until_ns = 0;
    }

    if (g_state.binding) {
        if (g_state.bind_wait_release) {
            if (mask == 0) {
                g_state.bind_wait_release = false;
                g_state.bind_deadline_ns = now_ns + kBindTimeoutNs;
                g_state.status = "PRESS ANY BUTTON (3S TIMEOUT)";
            }
            rebuild_snapshot_locked();
            return true;
        }
        if (now_ns >= g_state.bind_deadline_ns) {
            g_state.binding = false;
            g_state.status = "BIND CANCELLED";
            g_state.status_until_ns = now_ns + 1500000000ull;
            rebuild_snapshot_locked();
            return true;
        }
        if (pressed != 0) {
            for (unsigned i = 0; i <= unsigned(Input::right_trigger); ++i) {
                if ((pressed & (1u << i)) == 0) continue;
                button_slot(g_state.draft.mapping, g_state.snap.selected) = (1u << i);
                g_state.binding = false;
                g_state.status = std::string("BOUND ") + input_label(Input(i));
                g_state.status_until_ns = now_ns + 1500000000ull;
                break;
            }
        }
        rebuild_snapshot_locked();
        return true;
    }

    // Navigation repeat for mapped Up/Down buttons.
    const int dir = ((mask & nav.down) ? 1 : 0) - ((mask & nav.up) ? 1 : 0);
    if (dir != 0) {
        if (dir != g_state.repeat_dir) {
            g_state.repeat_dir = dir;
            g_state.repeat_next_ns = now_ns + kRepeatDelayNs;
            g_state.snap.selected = (g_state.snap.selected + dir + kTotalRows) % kTotalRows;
        } else if (now_ns >= g_state.repeat_next_ns) {
            g_state.repeat_next_ns = now_ns + kRepeatRateNs;
            g_state.snap.selected = (g_state.snap.selected + dir + kTotalRows) % kTotalRows;
        }
    } else {
        g_state.repeat_dir = 0;
    }

    auto cycle_dpad = [&](int step) {
        int cur = int(g_state.draft.dpad_as_stick);
        cur = (cur + step + 3) % 3;
        g_state.draft.dpad_as_stick = DpadStickMode(cur);
    };

    auto save_and_close = [&] {
        apply_controls_derived(g_state.draft);
        std::string err;
        if (!save_controls_config(g_state.draft.path, g_state.draft, err)) {
            g_state.status = "SAVE FAILED";
            g_state.status_until_ns = now_ns + 2000000000ull;
            emit_log("Controls: save failed: " + err + "\n");
            return;
        }
        g_state.draft.loaded_from_file = true;
        active_cfg = g_state.draft;
        g_state.hint = make_hint(menu_nav_from_config(active_cfg));
        saved_out = true;
        g_state.open.store(false, std::memory_order_relaxed);
        g_state.drain_close_release = true;
        emit_log("Controls: saved " + active_cfg.path + ": " + controls_summary(active_cfg) + "\n");
    };

    const int sel = g_state.snap.selected;
    if (pressed & nav.save) {
        save_and_close();
    } else if (pressed & nav.back) {
        g_state.open.store(false, std::memory_order_relaxed);
        g_state.drain_close_release = true;
        emit_log("Controls: cancelled remap without saving\n");
    } else if (sel == kRowDpadStick && (pressed & (nav.left | nav.right))) {
        cycle_dpad((pressed & nav.right) ? 1 : -1);
    } else if (sel < kButtonRows && (pressed & nav.clear)) {
        button_slot(g_state.draft.mapping, sel) = 0;
        g_state.status = std::string(kRowNames[sel]) + " CLEARED";
        g_state.status_until_ns = now_ns + 1200000000ull;
    } else if (pressed & nav.confirm) {
        if (sel < kButtonRows) {
            g_state.binding = true;
            g_state.bind_wait_release = true;
            g_state.bind_deadline_ns = now_ns + kBindTimeoutNs;
            g_state.status = "RELEASE BUTTON...";
            g_state.status_until_ns = 0;
        } else if (sel == kRowDpadStick) {
            cycle_dpad(1);
        } else if (sel == kRowSave) {
            save_and_close();
        } else if (sel == kRowReset) {
            const std::string path = g_state.draft.path;
            g_state.draft = default_controls_config(g_state.by_label);
            g_state.draft.path = path;
            g_state.status = "RESET TO DEFAULTS (NOT SAVED)";
            g_state.status_until_ns = now_ns + 1800000000ull;
        } else if (sel == kRowExitLauncher) {
            exit_to_launcher_out = true;
            g_state.open.store(false, std::memory_order_relaxed);
            g_state.drain_close_release = true;
            emit_log("Controls: exiting back to launcher\n");
        } else if (sel == kRowCancel) {
            g_state.open.store(false, std::memory_order_relaxed);
            g_state.drain_close_release = true;
            emit_log("Controls: cancelled remap without saving\n");
        }
    }

    rebuild_snapshot_locked();
    return true;
}

void RemapUi::draw(int width, int height) {
    if (!g_state.open.load(std::memory_order_relaxed) || width <= 0 || height <= 0) return;

    DrawSnapshot snap;
    {
        std::lock_guard<std::mutex> lock(g_state.mu);
        snap = g_state.snap;
    }
    if (!snap.open) return;

    // Save GL state touched by the overlay so Starlet's renderer stays unaffected.
    GLint prev_prog = 0, prev_vao = 0, prev_vbo = 0, prev_fbo = 0;
    GLint prev_viewport[4] = {};
    GLboolean prev_mask[4] = {};
    GLint prev_src_rgb = 0, prev_dst_rgb = 0, prev_src_a = 0, prev_dst_a = 0;
    GLint prev_eq_rgb = 0, prev_eq_a = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &prev_prog);
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &prev_vao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prev_vbo);
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev_fbo);
    glGetIntegerv(GL_VIEWPORT, prev_viewport);
    glGetBooleanv(GL_COLOR_WRITEMASK, prev_mask);
    glGetIntegerv(GL_BLEND_SRC_RGB, &prev_src_rgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &prev_dst_rgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &prev_src_a);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &prev_dst_a);
    glGetIntegerv(GL_BLEND_EQUATION_RGB, &prev_eq_rgb);
    glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &prev_eq_a);
    const GLboolean prev_blend = glIsEnabled(GL_BLEND);
    const GLboolean prev_depth = glIsEnabled(GL_DEPTH_TEST);
    const GLboolean prev_cull = glIsEnabled(GL_CULL_FACE);
    const GLboolean prev_scissor = glIsEnabled(GL_SCISSOR_TEST);

    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    if (ensure_gl()) {
        const int scale = std::max(1, std::min(width / 260, height / 220));
        const float cw = 6.0f * scale;
        const float ch = 8.0f * scale;
        const float row_h = ch + float(scale) * 1.5f;
        const int cols = 40;
        const float panel_w = float(cols) * cw + float(scale) * 10.0f;
        const float panel_h = float(kTotalRows + 4) * row_h + float(scale) * 8.0f;
        const float px = (float(width) - panel_w) * 0.5f;
        const float py = (float(height) - panel_h) * 0.5f;
        const float tx = px + float(scale) * 5.0f;
        const float ty = py + float(scale) * 4.0f;

        std::vector<Vertex> verts;
        verts.reserve(16384);

        // Backdrop dim + panel + border.
        push_quad(verts, 0.0f, 0.0f, float(width), float(height), {0.0f, 0.0f, 0.0f, 0.58f});
        push_quad(verts, px - scale * 2.0f, py - scale * 2.0f, panel_w + scale * 4.0f, panel_h + scale * 4.0f,
                  {0.28f, 0.62f, 0.96f, 0.95f});
        push_quad(verts, px, py, panel_w, panel_h, {0.07f, 0.09f, 0.13f, 0.94f});

        // Header.
        push_text(verts, tx, ty, scale, "MKW BUTTON REMAP (CONTROLS.CFG)", {0.45f, 0.80f, 1.0f, 1.0f});
        push_text(verts, tx, ty + row_h, scale, snap.hint, {0.72f, 0.78f, 0.86f, 1.0f});

        // Rows.
        for (int i = 0; i < kTotalRows; ++i) {
            const float ry = ty + float(i + 2) * row_h;
            const bool sel = (i == snap.selected);
            if (sel) {
                const Color hi = snap.binding ? Color{0.48f, 0.36f, 0.06f, 0.92f} : Color{0.16f, 0.34f, 0.56f, 0.92f};
                push_quad(verts, px + float(scale) * 2.0f, ry - float(scale) * 0.5f,
                          panel_w - float(scale) * 4.0f, row_h, hi);
            }
            const Color label_c = sel ? Color{1.0f, 1.0f, 1.0f, 1.0f} : Color{0.82f, 0.85f, 0.90f, 1.0f};
            const Color val_c = (sel && snap.binding)   ? Color{1.0f, 0.90f, 0.30f, 1.0f}
                              : (i == kRowExitLauncher) ? Color{1.0f, 0.58f, 0.42f, 1.0f}
                              : (i >= kRowSave)         ? Color{0.55f, 0.92f, 0.62f, 1.0f}
                                                        : Color{0.96f, 0.82f, 0.40f, 1.0f};
            std::string left;
            if (i < kButtonRows) left = kRowNames[i];
            else if (i == kRowDpadStick) left = "DPAD AS STICK";
            else if (i == kRowSave) left = "SAVE & CLOSE";
            else if (i == kRowReset) left = "RESET DEFAULTS";
            else if (i == kRowExitLauncher) left = "EXIT TO LAUNCHER";
            else left = "CANCEL";

            const std::string right = (sel && snap.binding)
                ? (snap.wait_release ? "RELEASE..." : "PRESS KEY...")
                : snap.rows[i];

            push_text(verts, tx, ry, scale, (sel ? "> " : "  ") + left, label_c);
            push_text(verts, tx + 18.0f * cw, ry, scale, right, val_c);
        }

        // Status / footer line.
        const float sy = ty + float(kTotalRows + 2) * row_h + float(scale) * 1.5f;
        const std::string footer = snap.status.empty() ? "OPEN: HOLD SELECT+L1+R1   EXIT: SEL+ST" : snap.status;
        const Color fc = snap.status.empty() ? Color{0.62f, 0.68f, 0.76f, 1.0f} : Color{1.0f, 0.88f, 0.35f, 1.0f};
        push_text(verts, tx, sy, scale, footer, fc);

        glViewport(0, 0, width, height);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glDisable(GL_SCISSOR_TEST);
        glEnable(GL_BLEND);
        glBlendEquationSeparate(GL_FUNC_ADD, GL_FUNC_ADD);
        glBlendFuncSeparate(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);

        glUseProgram(g_state.program);
        glUniform2f(g_state.loc_screen, float(width), float(height));
        glBindVertexArray(g_state.vao);
        glBindBuffer(GL_ARRAY_BUFFER, g_state.vbo);
        glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(verts.size() * sizeof(Vertex)), verts.data(), GL_STREAM_DRAW);
        glDrawArrays(GL_TRIANGLES, 0, GLsizei(verts.size()));
    }

    // Restore GL state.
    glUseProgram(prev_prog);
    glBindVertexArray(prev_vao);
    glBindBuffer(GL_ARRAY_BUFFER, prev_vbo);
    glBindFramebuffer(GL_FRAMEBUFFER, prev_fbo);
    glViewport(prev_viewport[0], prev_viewport[1], prev_viewport[2], prev_viewport[3]);
    glColorMask(prev_mask[0], prev_mask[1], prev_mask[2], prev_mask[3]);
    glBlendEquationSeparate(prev_eq_rgb, prev_eq_a);
    glBlendFuncSeparate(prev_src_rgb, prev_dst_rgb, prev_src_a, prev_dst_a);
    if (prev_blend) glEnable(GL_BLEND); else glDisable(GL_BLEND);
    if (prev_depth) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
    if (prev_cull) glEnable(GL_CULL_FACE); else glDisable(GL_CULL_FACE);
    if (prev_scissor) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
}

} // namespace gcrt
