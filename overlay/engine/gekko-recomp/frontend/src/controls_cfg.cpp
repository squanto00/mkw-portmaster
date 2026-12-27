#include "controls_cfg.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace gcrt {
namespace {

using starlet::host::bit;
using starlet::host::Input;

std::string trim(std::string s) {
    const auto is_ws = [](unsigned char c) { return std::isspace(c) != 0; };
    while (!s.empty() && is_ws(static_cast<unsigned char>(s.front()))) s.erase(s.begin());
    while (!s.empty() && is_ws(static_cast<unsigned char>(s.back()))) s.pop_back();
    return s;
}

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

bool parse_input(const std::string& raw, Input& out, bool& is_none) {
    const std::string t = lower(trim(raw));
    is_none = false;
    if (t.empty() || t == "none" || t == "unbound" || t == "off") {
        is_none = true;
        return true;
    }
    if (t == "south" || t == "btn_b" || t == "b_south") { out = Input::south; return true; }
    if (t == "east" || t == "btn_a" || t == "a_east") { out = Input::east; return true; }
    if (t == "west" || t == "btn_y" || t == "y_west") { out = Input::west; return true; }
    if (t == "north" || t == "btn_x" || t == "x_north") { out = Input::north; return true; }
    if (t == "select" || t == "back") { out = Input::back; return true; }
    if (t == "guide" || t == "menu" || t == "mode") { out = Input::guide; return true; }
    if (t == "start") { out = Input::start; return true; }
    if (t == "l3" || t == "ls" || t == "leftstick" || t == "left_stick") { out = Input::left_stick; return true; }
    if (t == "r3" || t == "rs" || t == "rightstick" || t == "right_stick") { out = Input::right_stick; return true; }
    if (t == "l1" || t == "lb" || t == "leftshoulder" || t == "left_shoulder") { out = Input::left_shoulder; return true; }
    if (t == "r1" || t == "rb" || t == "rightshoulder" || t == "right_shoulder") { out = Input::right_shoulder; return true; }
    if (t == "dpup" || t == "up" || t == "dpad_up") { out = Input::dpad_up; return true; }
    if (t == "dpdown" || t == "down" || t == "dpad_down") { out = Input::dpad_down; return true; }
    if (t == "dpleft" || t == "left" || t == "dpad_left") { out = Input::dpad_left; return true; }
    if (t == "dpright" || t == "right" || t == "dpad_right") { out = Input::dpad_right; return true; }
    if (t == "l2" || t == "lt" || t == "lefttrigger" || t == "left_trigger") { out = Input::left_trigger; return true; }
    if (t == "r2" || t == "rt" || t == "righttrigger" || t == "right_trigger") { out = Input::right_trigger; return true; }
    return false;
}

std::uint32_t parse_input_list(const std::string& key, const std::string& val, std::string& warning) {
    std::uint32_t mask = 0;
    std::size_t start = 0;
    while (start <= val.size()) {
        std::size_t comma = val.find(',', start);
        if (comma == std::string::npos) comma = val.size();
        const std::string tok = trim(val.substr(start, comma - start));
        if (!tok.empty()) {
            Input in{};
            bool is_none = false;
            if (!parse_input(tok, in, is_none)) {
                if (!warning.empty()) warning += "; ";
                warning += "unknown input '" + tok + "' for " + key;
            } else if (!is_none) {
                mask |= bit(in);
            }
        }
        if (comma == val.size()) break;
        start = comma + 1;
    }
    return mask;
}

const char* dpad_stick_str(DpadStickMode mode) {
    switch (mode) {
    case DpadStickMode::on: return "on";
    case DpadStickMode::off: return "off";
    default: return "auto";
    }
}

const char* analog_mode_str(AnalogMode mode) {
    switch (mode) {
    case AnalogMode::full: return "full";
    case AnalogMode::axis: return "axis";
    default: return "auto";
    }
}

} // namespace

ControlsConfig default_controls_config(bool by_label) {
    ControlsConfig cfg;
    auto& m = cfg.mapping;
    m.a = bit(by_label ? Input::east : Input::south);
    m.b = bit(by_label ? Input::south : Input::west);
    m.x = bit(by_label ? Input::north : Input::east);
    m.y = bit(by_label ? Input::west : Input::north);
    m.start = bit(Input::start);
    m.z = bit(Input::right_shoulder);
    m.up = bit(Input::dpad_up);
    m.down = bit(Input::dpad_down);
    m.left = bit(Input::dpad_left);
    m.right = bit(Input::dpad_right);
    m.l = bit(Input::left_shoulder) | bit(Input::left_trigger);
    m.r = bit(Input::right_trigger);
    cfg.dpad_as_stick = DpadStickMode::auto_mode;
    cfg.l_analog = AnalogMode::auto_mode;
    cfg.r_analog = AnalogMode::auto_mode;
    cfg.stick_deadzone = 0.12f;
    cfg.trigger_threshold = 24000;
    apply_controls_derived(cfg);
    return cfg;
}

void apply_controls_derived(ControlsConfig& cfg) {
    cfg.stick_deadzone = std::clamp(cfg.stick_deadzone, 0.0f, 0.50f);
    cfg.trigger_threshold = std::clamp<std::int16_t>(cfg.trigger_threshold, 1000, 32000);
    auto& m = cfg.mapping;
    m.trigger_threshold = cfg.trigger_threshold;

    const int dz = static_cast<int>(std::lround(cfg.stick_deadzone * 32768.0f));
    m.main_stick = {starlet::host::StickResponse::Shape::axial, dz, false, 32768.f, false, 100};
    m.c_stick = m.main_stick;

    if (cfg.l_analog == AnalogMode::full) {
        m.trigger_left = {false, true};
    } else if (cfg.l_analog == AnalogMode::axis) {
        m.trigger_left = {true, false};
    } else {
        const bool axis_l = (m.l & bit(Input::left_trigger)) != 0;
        m.trigger_left = {axis_l, true};
    }

    if (cfg.r_analog == AnalogMode::full) {
        m.trigger_right = {false, true};
    } else if (cfg.r_analog == AnalogMode::axis) {
        m.trigger_right = {true, false};
    } else {
        // Default reads R2 axis only when R2 is bound to R, and pulls analog R to 255 for any non-R2 bind.
        const bool axis_r = (m.r & bit(Input::right_trigger)) != 0;
        const bool non_axis_r = (m.r & ~bit(Input::right_trigger)) != 0;
        m.trigger_right = {axis_r, non_axis_r};
    }
}

const char* input_token(Input input) {
    switch (input) {
    case Input::south: return "south";
    case Input::east: return "east";
    case Input::west: return "west";
    case Input::north: return "north";
    case Input::back: return "select";
    case Input::guide: return "guide";
    case Input::start: return "start";
    case Input::left_stick: return "l3";
    case Input::right_stick: return "r3";
    case Input::left_shoulder: return "l1";
    case Input::right_shoulder: return "r1";
    case Input::dpad_up: return "dpup";
    case Input::dpad_down: return "dpdown";
    case Input::dpad_left: return "dpleft";
    case Input::dpad_right: return "dpright";
    case Input::left_trigger: return "l2";
    case Input::right_trigger: return "r2";
    }
    return "unknown";
}

const char* input_label(Input input) {
    switch (input) {
    case Input::south: return "SOUTH(B)";
    case Input::east: return "EAST(A)";
    case Input::west: return "WEST(Y)";
    case Input::north: return "NORTH(X)";
    case Input::back: return "SELECT";
    case Input::guide: return "MENU";
    case Input::start: return "START";
    case Input::left_stick: return "L3";
    case Input::right_stick: return "R3";
    case Input::left_shoulder: return "L1";
    case Input::right_shoulder: return "R1";
    case Input::dpad_up: return "D-UP";
    case Input::dpad_down: return "D-DOWN";
    case Input::dpad_left: return "D-LEFT";
    case Input::dpad_right: return "D-RIGHT";
    case Input::left_trigger: return "L2";
    case Input::right_trigger: return "R2";
    }
    return "?";
}

std::string format_inputs(std::uint32_t mask) {
    std::string out;
    for (unsigned i = 0; i <= unsigned(Input::right_trigger); ++i) {
        if ((mask & (1u << i)) == 0) continue;
        if (!out.empty()) out += ", ";
        out += input_token(Input(i));
    }
    return out.empty() ? "none" : out;
}

std::string controls_summary(const ControlsConfig& cfg) {
    const auto& m = cfg.mapping;
    std::ostringstream os;
    os << "A=[" << format_inputs(m.a) << "] B=[" << format_inputs(m.b) << "] "
       << "X=[" << format_inputs(m.x) << "] Y=[" << format_inputs(m.y) << "] "
       << "L=[" << format_inputs(m.l) << "] R=[" << format_inputs(m.r) << "] "
       << "Z=[" << format_inputs(m.z) << "] START=[" << format_inputs(m.start) << "] "
       << "UP=[" << format_inputs(m.up) << "] dpad_stick=" << dpad_stick_str(cfg.dpad_as_stick)
       << " dz=" << cfg.stick_deadzone;
    return os.str();
}

std::uint32_t& button_slot(starlet::host::GameCubeMapping& m, int index) {
    switch (index) {
    case 0: return m.a;
    case 1: return m.b;
    case 2: return m.x;
    case 3: return m.y;
    case 4: return m.l;
    case 5: return m.r;
    case 6: return m.z;
    case 7: return m.start;
    case 8: return m.up;
    case 9: return m.down;
    case 10: return m.left;
    case 11: return m.right;
    default: return m.a;
    }
}

std::uint32_t button_slot(const starlet::host::GameCubeMapping& m, int index) {
    return button_slot(const_cast<starlet::host::GameCubeMapping&>(m), index);
}

bool load_controls_config(const std::string& path, bool by_label, ControlsConfig& out, std::string& warning) {
    out = default_controls_config(by_label);
    out.path = path;
    warning.clear();

    std::ifstream in(path);
    if (!in.is_open()) return false;

    std::string line;
    int lineno = 0;
    while (std::getline(in, line)) {
        ++lineno;
        const std::size_t hash = line.find('#');
        if (hash != std::string::npos) line.resize(hash);
        const std::size_t semi = line.find(';');
        if (semi != std::string::npos) line.resize(semi);
        line = trim(line);
        if (line.empty()) continue;

        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) {
            if (!warning.empty()) warning += "; ";
            warning += "line " + std::to_string(lineno) + " missing '='";
            continue;
        }
        const std::string key = lower(trim(line.substr(0, eq)));
        const std::string val = trim(line.substr(eq + 1));
        auto& m = out.mapping;

        if (key == "a") m.a = parse_input_list(key, val, warning);
        else if (key == "b") m.b = parse_input_list(key, val, warning);
        else if (key == "x") m.x = parse_input_list(key, val, warning);
        else if (key == "y") m.y = parse_input_list(key, val, warning);
        else if (key == "l") m.l = parse_input_list(key, val, warning);
        else if (key == "r") m.r = parse_input_list(key, val, warning);
        else if (key == "z") m.z = parse_input_list(key, val, warning);
        else if (key == "start") m.start = parse_input_list(key, val, warning);
        else if (key == "up" || key == "dup" || key == "d_up") m.up = parse_input_list(key, val, warning);
        else if (key == "down" || key == "ddown" || key == "d_down") m.down = parse_input_list(key, val, warning);
        else if (key == "left" || key == "dleft" || key == "d_left") m.left = parse_input_list(key, val, warning);
        else if (key == "right" || key == "dright" || key == "d_right") m.right = parse_input_list(key, val, warning);
        else if (key == "dpad_as_stick") {
            const std::string v = lower(val);
            if (v == "on" || v == "1" || v == "true" || v == "yes") out.dpad_as_stick = DpadStickMode::on;
            else if (v == "off" || v == "0" || v == "false" || v == "no") out.dpad_as_stick = DpadStickMode::off;
            else if (v == "auto") out.dpad_as_stick = DpadStickMode::auto_mode;
            else {
                if (!warning.empty()) warning += "; ";
                warning += "invalid dpad_as_stick '" + val + "'";
            }
        } else if (key == "l_analog" || key == "r_analog") {
            const std::string v = lower(val);
            AnalogMode mode = AnalogMode::auto_mode;
            if (v == "full" || v == "on" || v == "digital") mode = AnalogMode::full;
            else if (v == "axis") mode = AnalogMode::axis;
            else if (v == "auto") mode = AnalogMode::auto_mode;
            else {
                if (!warning.empty()) warning += "; ";
                warning += "invalid " + key + " '" + val + "'";
                continue;
            }
            if (key == "l_analog") out.l_analog = mode;
            else out.r_analog = mode;
        } else if (key == "stick_deadzone") {
            char* end = nullptr;
            const float f = std::strtof(val.c_str(), &end);
            if (end != val.c_str()) out.stick_deadzone = f;
        } else if (key == "trigger_threshold") {
            char* end = nullptr;
            const long v = std::strtol(val.c_str(), &end, 10);
            if (end != val.c_str()) out.trigger_threshold = static_cast<std::int16_t>(std::clamp(v, 1000L, 32000L));
        } else {
            if (!warning.empty()) warning += "; ";
            warning += "unknown key '" + key + "'";
        }
    }

    apply_controls_derived(out);
    out.loaded_from_file = true;
    return true;
}

bool save_controls_config(const std::string& path, const ControlsConfig& cfg, std::string& error) {
    const std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) {
        error = "cannot open " + tmp + " for writing";
        return false;
    }
    const auto& m = cfg.mapping;
    std::fprintf(f,
                 "# Mario Kart Wii (RMCE01) GameCube controller mapping.\n"
                 "# Edit directly, or hold Select + L1 + R1 in-game (0.8s) to remap on-screen.\n"
                 "# Note: Select + Start still exits the game via exit_combo.py.\n"
                 "#\n"
                 "# Valid handheld input tokens (comma-separated for multiple, or 'none'):\n"
                 "#   Face buttons (by physical position):\n"
                 "#     east   = right face button  (A on MiniLoong Pocket 1)\n"
                 "#     south  = bottom face button (B on MiniLoong Pocket 1)\n"
                 "#     north  = top face button    (X on MiniLoong Pocket 1)\n"
                 "#     west   = left face button   (Y on MiniLoong Pocket 1)\n"
                 "#   Shoulders / Triggers / Sticks / System:\n"
                 "#     l1, r1, l2, r2, l3, r3, select, start, guide\n"
                 "#   D-Pad:\n"
                 "#     dpup, dpdown, dpleft, dpright\n"
                 "\n"
                 "a = %s\n"
                 "b = %s\n"
                 "x = %s\n"
                 "y = %s\n"
                 "l = %s\n"
                 "r = %s\n"
                 "z = %s\n"
                 "start = %s\n"
                 "up = %s\n"
                 "down = %s\n"
                 "left = %s\n"
                 "right = %s\n"
                 "\n"
                 "# auto (follows ANALOG_STICKS=0), on (steer with D-pad; hold Select for D-pad), off\n"
                 "dpad_as_stick = %s\n"
                 "# Stick axial dead zone (0.00 - 0.50)\n"
                 "stick_deadzone = %.2f\n"
                 "# Analog trigger digital press threshold (1000 - 32000)\n"
                 "trigger_threshold = %d\n"
                 "# Analog L/R value: auto, full (255 when pressed), or axis\n"
                 "l_analog = %s\n"
                 "r_analog = %s\n",
                 format_inputs(m.a).c_str(), format_inputs(m.b).c_str(), format_inputs(m.x).c_str(),
                 format_inputs(m.y).c_str(), format_inputs(m.l).c_str(), format_inputs(m.r).c_str(),
                 format_inputs(m.z).c_str(), format_inputs(m.start).c_str(), format_inputs(m.up).c_str(),
                 format_inputs(m.down).c_str(), format_inputs(m.left).c_str(), format_inputs(m.right).c_str(),
                 dpad_stick_str(cfg.dpad_as_stick), cfg.stick_deadzone, int(cfg.trigger_threshold),
                 analog_mode_str(cfg.l_analog), analog_mode_str(cfg.r_analog));
    const bool ok = std::fflush(f) == 0 && std::fclose(f) == 0;
    if (!ok) {
        std::remove(tmp.c_str());
        error = "failed writing " + tmp;
        return false;
    }
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
        std::remove(tmp.c_str());
        error = "failed renaming " + tmp + " to " + path;
        return false;
    }
    return true;
}

const char* short_input_label(Input input) {
    switch (input) {
    case Input::south: return "B";
    case Input::east: return "A";
    case Input::west: return "Y";
    case Input::north: return "X";
    case Input::back: return "SEL";
    case Input::guide: return "MENU";
    case Input::start: return "ST";
    case Input::left_stick: return "L3";
    case Input::right_stick: return "R3";
    case Input::left_shoulder: return "L1";
    case Input::right_shoulder: return "R1";
    case Input::dpad_up: return "UP";
    case Input::dpad_down: return "DN";
    case Input::dpad_left: return "LT";
    case Input::dpad_right: return "RT";
    case Input::left_trigger: return "L2";
    case Input::right_trigger: return "R2";
    }
    return "?";
}

std::string short_bind_label(std::uint32_t mask) {
    std::string out;
    for (unsigned i = 0; i <= unsigned(Input::right_trigger); ++i) {
        if ((mask & (1u << i)) == 0) continue;
        if (!out.empty()) out += "/";
        out += short_input_label(Input(i));
    }
    return out.empty() ? "-" : out;
}

MenuNav menu_nav_from_config(const ControlsConfig& cfg) {
    const auto& m = cfg.mapping;
    constexpr std::uint32_t kAllDpad =
        bit(Input::dpad_up) | bit(Input::dpad_down) | bit(Input::dpad_left) | bit(Input::dpad_right);
    auto pick_dir = [&](std::uint32_t mapped, Input fallback) -> std::uint32_t {
        if (!mapped) return bit(fallback);
        // If a direction has both D-pad and an extra trick/action button (e.g., Comfort up=dpup,west),
        // keep only the D-pad bit for menu navigation so the extra button stays usable for Clear/etc.
        const std::uint32_t dpad_only = mapped & kAllDpad;
        return dpad_only ? dpad_only : mapped;
    };

    MenuNav nav;
    nav.confirm = m.a ? m.a : bit(Input::east);
    nav.back = m.b ? m.b : bit(Input::south);
    nav.save = m.start ? m.start : bit(Input::start);
    nav.up = pick_dir(m.up, Input::dpad_up);
    nav.down = pick_dir(m.down, Input::dpad_down);
    nav.left = pick_dir(m.left, Input::dpad_left);
    nav.right = pick_dir(m.right, Input::dpad_right);
    const std::uint32_t reserved = nav.confirm | nav.back | nav.save | nav.up | nav.down | nav.left | nav.right;
    if (m.y && (m.y & ~reserved)) {
        nav.clear = m.y & ~reserved;
    } else if (!m.y) {
        nav.clear = bit(Input::west) & ~reserved;
    }
    return nav;
}

} // namespace gcrt
