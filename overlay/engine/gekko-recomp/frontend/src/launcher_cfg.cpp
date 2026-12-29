#include "launcher_cfg.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <fstream>

namespace gcrt {
namespace {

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

bool parse_bool(const std::string& v, bool& out) {
    const std::string t = lower(v);
    if (t == "1" || t == "on" || t == "true" || t == "yes") { out = true; return true; }
    if (t == "0" || t == "off" || t == "false" || t == "no") { out = false; return true; }
    return false;
}

} // namespace

LauncherConfig default_launcher_config() {
    return LauncherConfig{};
}

bool load_launcher_config(const std::string& path, LauncherConfig& out, std::string& warning) {
    out = default_launcher_config();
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

        if (key == "show_launcher") {
            bool b = true;
            if (parse_bool(val, b)) out.show_launcher = b;
            else {
                if (!warning.empty()) warning += "; ";
                warning += "invalid show_launcher '" + val + "'";
            }
        } else if (key == "draw_rate") {
            char* end = nullptr;
            const long v = std::strtol(val.c_str(), &end, 10);
            if (end != val.c_str()) {
                out.draw_rate = (v == 30) ? 30 : 0;
            }
        } else if (key == "render_scale") {
            const std::string t = lower(val);
            if (t == "50" || t == "0.5" || t == "0.5x" || t == "half" || t == "perf") out.render_scale = 50;
            else if (t == "100" || t == "1" || t == "1.0" || t == "1x" || t == "native") out.render_scale = 100;
            else if (t == "150" || t == "1.5" || t == "1.5x" || t == "hd") out.render_scale = 150;
            else if (t == "200" || t == "2" || t == "2.0" || t == "2x" || t == "high") out.render_scale = 200;
            else {
                if (!warning.empty()) warning += "; ";
                warning += "invalid render_scale '" + val + "'";
            }
        } else if (key == "half_resolution") {
            bool b = false;
            if (parse_bool(val, b)) out.render_scale = b ? 50 : 100;
            else {
                if (!warning.empty()) warning += "; ";
                warning += "invalid half_resolution '" + val + "'";
            }
        } else if (key == "efb_height") {
            char* end = nullptr;
            const long v = std::strtol(val.c_str(), &end, 10);
            if (end != val.c_str()) {
                out.efb_height = (v <= 456) ? 456 : 480;
            }
        } else if (key == "queued_tasks") {
            char* end = nullptr;
            const long v = std::strtol(val.c_str(), &end, 10);
            if (end != val.c_str()) {
                out.queued_tasks = static_cast<int>(std::clamp(v, 0L, 4L));
            }
        } else if (key == "show_fps") {
            bool b = false;
            if (parse_bool(val, b)) out.show_fps = b;
            else {
                if (!warning.empty()) warning += "; ";
                warning += "invalid show_fps '" + val + "'";
            }
        } else if (key == "shader_sync") {
            bool b = false;
            if (parse_bool(val, b)) out.shader_sync = b;
            else {
                if (!warning.empty()) warning += "; ";
                warning += "invalid shader_sync '" + val + "'";
            }
        } else if (key == "copy_sync") {
            bool b = false;
            if (parse_bool(val, b)) out.copy_sync = b;
            else {
                if (!warning.empty()) warning += "; ";
                warning += "invalid copy_sync '" + val + "'";
            }
        } else if (key == "copy_diag") {
            bool b = false;
            if (parse_bool(val, b)) out.copy_diag = b;
            else {
                if (!warning.empty()) warning += "; ";
                warning += "invalid copy_diag '" + val + "'";
            }
        } else if (key == "ios_trace") {
            bool b = false;
            if (parse_bool(val, b)) out.ios_trace = b;
            else {
                if (!warning.empty()) warning += "; ";
                warning += "invalid ios_trace '" + val + "'";
            }
        } else if (key == "region") {
            const std::string t = lower(val);
            if (t == "rmce01" || t == "usa" || t == "ntsc-u" || t == "ntscu" || t == "us" || t == "e") out.region = "RMCE01";
            else if (t == "rmcp01" || t == "pal" || t == "eur" || t == "eu" || t == "p") out.region = "RMCP01";
            else if (t == "rmcj01" || t == "jpn" || t == "ntsc-j" || t == "ntscj" || t == "jp" || t == "j") out.region = "RMCJ01";
            else if (t == "rmck01" || t == "kor" || t == "ntsc-k" || t == "ntsck" || t == "kr" || t == "k") out.region = "RMCK01";
            else out.region = "auto";
        } else if (key == "target") {
            const std::string t = lower(val);
            out.target = (t == "retro_rewind") ? "retro_rewind" : "mkw";
        } else {
            if (!warning.empty()) warning += "; ";
            warning += "unknown key '" + key + "'";
        }
    }
    return true;
}

bool save_launcher_config(const std::string& path, const LauncherConfig& cfg, std::string& error) {
    const std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) {
        error = "cannot open " + tmp + " for writing";
        return false;
    }
    const int scale = (cfg.render_scale == 50 || cfg.render_scale == 150 || cfg.render_scale == 200)
                          ? cfg.render_scale
                          : 100;
    std::fprintf(f,
                 "# Mario Kart Wii PortMaster launcher settings.\n"
                 "# Edit directly or change them in the on-device Launcher menu.\n"
                 "\n"
                 "show_launcher = %s\n"
                 "# 0 = auto (60 FPS), 30 = cap rendered frames to 30 FPS\n"
                 "draw_rate = %d\n"
                 "# Internal render scale: 50 (0.5x), 100 (1x native), 150 (1.5x / 960x720), 200 (2x)\n"
                 "render_scale = %d\n"
                 "# 480 or 456\n"
                 "efb_height = %d\n"
                 "# 0 = auto/default, 1..4\n"
                 "queued_tasks = %d\n"
                 "# On-screen FPS overlay (in-game toggle: Select+D-Down or F3)\n"
                 "show_fps = %s\n"
                 "# off = background compile (smoother), on = sync/no-skip (avoids blank first-time models)\n"
                 "shader_sync = %s\n"
                 "# Diagnostic CPU sync texture copies (slower; forces EFB=528 to debug glitches)\n"
                 "copy_sync = %s\n"
                 "# Diagnostic EFB/texture-copy PPM dumps into saves/diag/ (debugging only)\n"
                 "copy_diag = %s\n"
                 "# Log every Wii IOS call (slower; debugging only)\n"
                 "ios_trace = %s\n"
                 "# Active release when multiple discs are in baserom/: auto, RMCE01, RMCP01, RMCJ01, RMCK01\n"
                 "region = %s\n"
                 "# Reserved for future Retro Rewind support\n"
                 "target = %s\n",
                 cfg.show_launcher ? "on" : "off",
                 (cfg.draw_rate == 30) ? 30 : 0,
                 scale,
                 (cfg.efb_height <= 456) ? 456 : 480,
                 std::clamp(cfg.queued_tasks, 0, 4),
                 cfg.show_fps ? "on" : "off",
                 cfg.shader_sync ? "on" : "off",
                 cfg.copy_sync ? "on" : "off",
                 cfg.copy_diag ? "on" : "off",
                 cfg.ios_trace ? "on" : "off",
                 cfg.region.empty() ? "auto" : cfg.region.c_str(),
                 cfg.target.empty() ? "mkw" : cfg.target.c_str());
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

} // namespace gcrt
