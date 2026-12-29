// Multi-region Mario Kart Wii disc discovery, code-cache status, and per-region save isolation.
// Supports NTSC-U (RMCE01), PAL (RMCP01), NTSC-J (RMCJ01), and NTSC-K (RMCK01) user-provided
// .rvz/.wia disc images placed flat in baserom/ or inside baserom/{ntsc-u,pal,ntsc-j,ntsc-k}/.
#pragma once

#include <starlet/disc/image.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <set>
#include <string>
#include <sys/stat.h>
#include <vector>

namespace gcrt {

struct RegionSpec {
    const char* id;          // "RMCE01"
    const char* label;       // "NTSC-U"
    const char* short_label; // "USA"
    const char* subdir;      // "ntsc-u"
    const char* title_lo;    // "524d4345"
};

constexpr std::array<RegionSpec, 4> kKnownRegions = {{
    {"RMCE01", "NTSC-U", "USA", "ntsc-u", "524d4345"},
    {"RMCP01", "PAL",    "PAL", "pal",    "524d4350"},
    {"RMCJ01", "NTSC-J", "JPN", "ntsc-j", "524d434a"},
    {"RMCK01", "NTSC-K", "KOR", "ntsc-k", "524d434b"},
}};

struct DiscEntry {
    std::string id;          // 6-char disc ID from header, e.g. RMCE01
    std::string region_key;  // Normalized region ID (RMCE01/RMCP01/RMCJ01/RMCK01 or id)
    std::string region_label;// NTSC-U / PAL / NTSC-J / NTSC-K
    std::string short_label; // USA / PAL / JPN / KOR
    std::string path;        // Full host path to .rvz/.wia
    std::string rel_path;    // Relative path under baserom/ (or basename)
    std::string filename;    // Basename
    std::uint64_t size_bytes = 0;
    int revision = 0;
    bool cached = false;     // cache/<ID>.gcbe exists and non-empty
    std::uint64_t cache_bytes = 0;
};

struct BaseromScan {
    std::string baserom_dir;
    std::vector<DiscEntry> discs;
    std::vector<std::string> unsupported; // .iso/.wbfs/.gcz/.ciso/.nkit.iso etc.
    std::vector<std::string> invalid;     // unreadable or non-MKW .rvz/.wia
};

namespace disc_detail {

inline std::string to_lower_copy(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}

inline bool ends_with_ci(const std::string& s, const char* suffix) {
    const std::size_t n = std::strlen(suffix);
    if (s.size() < n) return false;
    return to_lower_copy(s.substr(s.size() - n)) == suffix;
}

inline std::string base_name(const std::string& p) {
    const std::size_t slash = p.find_last_of("/\\");
    return slash == std::string::npos ? p : p.substr(slash + 1);
}

inline std::string parent_dir(const std::string& p) {
    const std::size_t slash = p.find_last_of('/');
    if (slash == std::string::npos) return ".";
    if (slash == 0) return "/";
    return p.substr(0, slash);
}

inline bool is_dir(const std::string& p) {
    struct stat st {};
    return !p.empty() && ::stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

inline bool is_file(const std::string& p, std::uint64_t* size_out = nullptr) {
    struct stat st {};
    if (p.empty() || ::stat(p.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) return false;
    if (size_out) *size_out = static_cast<std::uint64_t>(st.st_size);
    return true;
}

inline bool mkdir_p(const std::string& dir) {
    if (dir.empty()) return false;
    for (std::size_t at = 1; at <= dir.size(); ++at) {
        if (at == dir.size() || dir[at] == '/') {
            const std::string part = dir.substr(0, at);
            if (part.empty()) continue;
            if (::mkdir(part.c_str(), 0755) != 0 && errno != EEXIST) return false;
        }
    }
    return is_dir(dir);
}

inline std::string canonical_or_raw(const std::string& p) {
    char buf[4096];
    if (::realpath(p.c_str(), buf)) return buf;
    return p;
}

inline int region_rank(const std::string& id) {
    for (std::size_t i = 0; i < kKnownRegions.size(); ++i) {
        if (id == kKnownRegions[i].id) return static_cast<int>(i);
    }
    return 99;
}

} // namespace disc_detail

inline const RegionSpec* find_region_spec(const std::string& id) {
    for (const auto& r : kKnownRegions) {
        if (id == r.id) return &r;
    }
    return nullptr;
}

inline std::string normalize_region_key(const std::string& raw) {
    const std::string t = disc_detail::to_lower_copy(raw);
    if (t == "rmce01" || t == "usa" || t == "ntsc-u" || t == "ntscu" || t == "us" || t == "e")
        return "RMCE01";
    if (t == "rmcp01" || t == "pal" || t == "eur" || t == "eu" || t == "p")
        return "RMCP01";
    if (t == "rmcj01" || t == "jpn" || t == "ntsc-j" || t == "ntscj" || t == "jp" || t == "j")
        return "RMCJ01";
    if (t == "rmck01" || t == "kor" || t == "ntsc-k" || t == "ntsck" || t == "kr" || t == "k")
        return "RMCK01";
    return "auto";
}

inline std::string format_disc_badge(const std::string& id) {
    if (const RegionSpec* spec = find_region_spec(id)) {
        return std::string(spec->short_label) + " / " + spec->id;
    }
    if (id.size() >= 4) {
        if (id[3] == 'E') return "USA / " + id;
        if (id[3] == 'P') return "PAL / " + id;
        if (id[3] == 'J') return "JPN / " + id;
        if (id[3] == 'K') return "KOR / " + id;
    }
    return id;
}

inline std::string format_bytes_short(std::uint64_t bytes) {
    char buf[32];
    if (bytes >= (1024ull * 1024ull * 1024ull)) {
        std::snprintf(buf, sizeof buf, "%.2f GB", double(bytes) / (1024.0 * 1024.0 * 1024.0));
    } else if (bytes >= (1024ull * 1024ull)) {
        std::snprintf(buf, sizeof buf, "%.1f MB", double(bytes) / (1024.0 * 1024.0));
    } else if (bytes >= 1024ull) {
        std::snprintf(buf, sizeof buf, "%llu KB", static_cast<unsigned long long>(bytes / 1024ull));
    } else {
        std::snprintf(buf, sizeof buf, "%llu B", static_cast<unsigned long long>(bytes));
    }
    return buf;
}

inline std::string resolve_baserom_dir(const std::string& game_dir, const std::string& initial_disc) {
    if (!game_dir.empty()) {
        const std::string candidate = game_dir + "/baserom";
        if (disc_detail::is_dir(candidate)) return candidate;
    }
    if (!initial_disc.empty()) {
        const std::string p1 = disc_detail::parent_dir(initial_disc);
        if (disc_detail::base_name(p1) == "baserom") return p1;
        const std::string p2 = disc_detail::parent_dir(p1);
        if (disc_detail::base_name(p2) == "baserom") return p2;
    }
    return game_dir.empty() ? "baserom" : (game_dir + "/baserom");
}

inline void refresh_disc_cache_status(DiscEntry& entry, const std::string& cache_dir) {
    entry.cached = false;
    entry.cache_bytes = 0;
    if (cache_dir.empty() || entry.id.empty()) return;
    std::uint64_t sz = 0;
    if (disc_detail::is_file(cache_dir + "/" + entry.id + ".gcbe", &sz) && sz > 0) {
        entry.cached = true;
        entry.cache_bytes = sz;
    }
}

inline BaseromScan scan_baserom_discs(const std::string& baserom_dir, const std::string& cache_dir,
                                      const std::string& initial_disc = {}) {
    BaseromScan result;
    result.baserom_dir = baserom_dir;
    std::set<std::string> seen_canon;

    auto inspect_candidate = [&](const std::string& path, const std::string& rel) {
        std::uint64_t sz = 0;
        if (!disc_detail::is_file(path, &sz)) return;
        const std::string canon = disc_detail::canonical_or_raw(path);
        if (!seen_canon.insert(canon).second) return;

        const std::string fname = disc_detail::base_name(path);
        static const char* const kUnsupported[] = {
            ".nkit.iso", ".nkit.gcz", ".iso", ".wbfs", ".gcz", ".ciso", ".wdf", ".gcm"
        };
        if (!disc_detail::ends_with_ci(fname, ".rvz") && !disc_detail::ends_with_ci(fname, ".wia")) {
            for (const char* ext : kUnsupported) {
                if (disc_detail::ends_with_ci(fname, ext)) {
                    result.unsupported.push_back(rel);
                    break;
                }
            }
            return;
        }

        DiscEntry e;
        e.path = path;
        e.rel_path = rel;
        e.filename = fname;
        e.size_bytes = sz;
        try {
            auto image = starlet::disc::open_disc_image(path);
            starlet::disc::GameVolume volume(*image);
            const auto hdr = volume.boot();
            std::string id;
            id.reserve(6);
            for (int i = 0; i < 6; ++i) {
                const unsigned char ch = hdr[std::size_t(i)];
                id.push_back((ch >= 0x20 && ch <= 0x7E) ? static_cast<char>(ch) : '?');
            }
            if (id.size() != 6 || id.compare(0, 3, "RMC") != 0) {
                result.invalid.push_back(rel + " (" + id + ")");
                return;
            }
            e.id = id;
            e.revision = static_cast<int>(hdr[7]);
            if (const RegionSpec* spec = find_region_spec(id)) {
                e.region_key = spec->id;
                e.region_label = spec->label;
                e.short_label = spec->short_label;
            } else {
                e.region_key = id;
                e.region_label = (id[3] == 'E') ? "NTSC-U"
                               : (id[3] == 'P') ? "PAL"
                               : (id[3] == 'J') ? "NTSC-J"
                               : (id[3] == 'K') ? "NTSC-K"
                                                : id;
                e.short_label = (id[3] == 'E') ? "USA"
                              : (id[3] == 'P') ? "PAL"
                              : (id[3] == 'J') ? "JPN"
                              : (id[3] == 'K') ? "KOR"
                                               : id.substr(0, 3);
            }
            refresh_disc_cache_status(e, cache_dir);
            result.discs.push_back(std::move(e));
        } catch (const std::exception&) {
            result.invalid.push_back(rel);
        }
    };

    auto scan_dir = [&](const std::string& dir, const std::string& prefix, bool descend) {
        DIR* dp = ::opendir(dir.c_str());
        if (!dp) return;
        std::vector<std::string> names;
        while (dirent* de = ::readdir(dp)) {
            if (de->d_name[0] == '.') continue;
            names.emplace_back(de->d_name);
        }
        ::closedir(dp);
        std::sort(names.begin(), names.end());
        for (const auto& name : names) {
            const std::string full = dir + "/" + name;
            const std::string rel = prefix.empty() ? name : (prefix + "/" + name);
            if (disc_detail::is_dir(full)) {
                if (descend) {
                    DIR* sdp = ::opendir(full.c_str());
                    if (!sdp) continue;
                    std::vector<std::string> subnames;
                    while (dirent* sde = ::readdir(sdp)) {
                        if (sde->d_name[0] == '.') continue;
                        subnames.emplace_back(sde->d_name);
                    }
                    ::closedir(sdp);
                    std::sort(subnames.begin(), subnames.end());
                    for (const auto& sname : subnames) {
                        inspect_candidate(full + "/" + sname, rel + "/" + sname);
                    }
                }
            } else {
                inspect_candidate(full, rel);
            }
        }
    };

    if (!baserom_dir.empty() && disc_detail::is_dir(baserom_dir)) {
        scan_dir(baserom_dir, "", true);
    }
    if (!initial_disc.empty()) {
        inspect_candidate(initial_disc, disc_detail::base_name(initial_disc));
    }

    std::sort(result.discs.begin(), result.discs.end(), [](const DiscEntry& a, const DiscEntry& b) {
        const int ra = disc_detail::region_rank(a.id);
        const int rb = disc_detail::region_rank(b.id);
        if (ra != rb) return ra < rb;
        if (a.id != b.id) return a.id < b.id;
        return a.rel_path < b.rel_path;
    });
    return result;
}

inline const DiscEntry* select_active_disc(const BaseromScan& scan, const std::string& preferred_region,
                                           const std::string& fallback_disc = {}) {
    if (scan.discs.empty()) return nullptr;
    const std::string norm = normalize_region_key(preferred_region);
    if (norm != "auto") {
        for (const auto& d : scan.discs) {
            if (d.id == norm || d.region_key == norm) return &d;
        }
    }
    if (!fallback_disc.empty()) {
        const std::string canon = disc_detail::canonical_or_raw(fallback_disc);
        for (const auto& d : scan.discs) {
            if (d.path == fallback_disc || disc_detail::canonical_or_raw(d.path) == canon) return &d;
        }
    }
    return &scan.discs.front();
}

// Backward-compatible per-region save folder resolution.
// Keeps the existing owner of <saves_root>/nand/ untouched (zero migration/data loss) and
// isolates additional regions under <saves_root>/regions/<ID>/ so rksys.dat and SYSCONF
// default language do not collide when switching releases.
// Custom Mii imports remain shared at <saves_root>/miis/.
inline std::string resolve_region_saves_dir(const std::string& saves_root, const std::string& disc_id,
                                            bool create_if_missing = false) {
    if (saves_root.empty() || disc_id.empty()) return saves_root;
    const RegionSpec* spec = find_region_spec(disc_id);
    const std::string isolated = saves_root + "/regions/" + disc_id;
    if (disc_detail::is_dir(isolated)) return isolated;

    const std::string title_base = saves_root + "/nand/title/00010004";
    std::vector<std::string> present_tids;
    for (const auto& r : kKnownRegions) {
        if (disc_detail::is_dir(title_base + "/" + r.title_lo)) {
            present_tids.emplace_back(r.title_lo);
        }
    }
    const bool has_legacy_rksys = disc_detail::is_file(saves_root + "/nand/data/rksys.dat");
    if (present_tids.empty() && !has_legacy_rksys) {
        // Fresh saves root: keep RMCE01 at saves/ for familiarity, or let the first-played
        // region occupy saves/ directly so single-region setups stay flat.
        return saves_root;
    }
    if (spec) {
        const bool this_present = std::find(present_tids.begin(), present_tids.end(), spec->title_lo) != present_tids.end();
        if (this_present && (present_tids.size() == 1 || disc_id == "RMCE01")) {
            return saves_root;
        }
        if (present_tids.empty() && has_legacy_rksys && disc_id == "RMCE01") {
            return saves_root;
        }
    }
    if (create_if_missing) {
        disc_detail::mkdir_p(isolated);
    }
    return isolated;
}

inline std::string display_saves_rel(const std::string& saves_root, const std::string& saves_dir) {
    if (saves_dir == saves_root) return "SAVES/";
    if (saves_dir.rfind(saves_root + "/", 0) == 0) {
        return "SAVES/" + saves_dir.substr(saves_root.size() + 1) + "/";
    }
    return saves_dir;
}

} // namespace gcrt
