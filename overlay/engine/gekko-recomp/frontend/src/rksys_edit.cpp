#include "rksys_edit.hpp"

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sys/stat.h>
#include <unistd.h>

namespace gcrt {
namespace {

// Verified rksys.dat layout (NTSC-U / PAL / NTSC-J / NTSC-K):
//   0x0000: "RKSD0006" (8 bytes)
//   0x0008 + slot * 0x8CC0: "RKPD" license block (4 slots)
//     +0x14 (0x001C for slot 0): Mii / license name, 10 UTF-16BE code units (20 bytes)
//     +0x28 (0x0030 for slot 0): Mii avatar ID (uint32 BE)
//     +0x2C (0x0034 for slot 0): Mii client ID (uint32 BE)
//   0x27FFC: IEEE CRC-32 (uint32 BE) over bytes [0x0000, 0x27FFC)
//   Total size: 0x2BC000 (2,867,200 bytes)
constexpr std::size_t kRksysSize = 0x2BC000;
constexpr std::size_t kLicenseBase = 0x0008;
constexpr std::size_t kLicenseStride = 0x8CC0;
constexpr std::size_t kMiiNameRel = 0x14;
constexpr std::size_t kMiiNameUnits = 10;
constexpr std::size_t kAvatarIdRel = 0x28;
constexpr std::size_t kClientIdRel = 0x2C;
constexpr std::size_t kCrc32Offset = 0x27FFC;

std::uint32_t read_be32(const std::uint8_t* p) {
    return (std::uint32_t(p[0]) << 24) | (std::uint32_t(p[1]) << 16) |
           (std::uint32_t(p[2]) << 8) | std::uint32_t(p[3]);
}

void write_be32(std::uint8_t* p, std::uint32_t v) {
    p[0] = static_cast<std::uint8_t>((v >> 24) & 0xFFu);
    p[1] = static_cast<std::uint8_t>((v >> 16) & 0xFFu);
    p[2] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
    p[3] = static_cast<std::uint8_t>(v & 0xFFu);
}

std::uint16_t read_be16(const std::uint8_t* p) {
    return static_cast<std::uint16_t>((unsigned(p[0]) << 8) | unsigned(p[1]));
}

void write_be16(std::uint8_t* p, std::uint16_t v) {
    p[0] = static_cast<std::uint8_t>((v >> 8) & 0xFFu);
    p[1] = static_cast<std::uint8_t>(v & 0xFFu);
}

bool file_exists(const std::string& p) {
    struct stat st{};
    return ::stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode);
}

bool write_all_sync(const std::string& path, const std::vector<std::uint8_t>& buf, std::string& error) {
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) {
        error = "cannot open " + path + ": " + std::strerror(errno);
        return false;
    }
    const std::size_t wrote = std::fwrite(buf.data(), 1, buf.size(), f);
    const bool flush_ok = (std::fflush(f) == 0);
    const bool sync_ok = (::fsync(::fileno(f)) == 0);
    const bool close_ok = (std::fclose(f) == 0);
    if (wrote != buf.size() || !flush_ok || !sync_ok || !close_ok) {
        std::remove(path.c_str());
        error = "failed writing " + path;
        return false;
    }
    return true;
}

void parse_slots(RksysFile& file) {
    for (int i = 0; i < 4; ++i) {
        RksysSlot slot;
        const std::size_t base = kLicenseBase + std::size_t(i) * kLicenseStride;
        const std::uint8_t* blk = file.data.data() + base;
        if (std::memcmp(blk, "RKPD", 4) == 0) {
            slot.avatar_id = read_be32(blk + kAvatarIdRel);
            slot.client_id = read_be32(blk + kClientIdRel);
            const std::uint8_t* name_ptr = blk + kMiiNameRel;
            for (std::size_t c = 0; c < kMiiNameUnits; ++c) {
                const std::uint16_t u = read_be16(name_ptr + c * 2);
                if (u == 0) break;
                if (u >= 0x20 && u <= 0x7E) {
                    slot.name.push_back(static_cast<char>(u));
                } else {
                    slot.has_non_ascii = true;
                    slot.name.push_back('?');
                }
            }
            slot.occupied = (!slot.name.empty() || slot.avatar_id != 0 || slot.client_id != 0);
        }
        file.slots[std::size_t(i)] = std::move(slot);
    }
}

std::string trim_right_spaces(std::string s) {
    while (!s.empty() && s.back() == ' ') s.pop_back();
    return s;
}

} // namespace

std::uint32_t rksys_crc32(const std::uint8_t* data, std::size_t len) {
    std::uint32_t crc = 0xFFFFFFFFu;
    for (std::size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            const std::uint32_t mask = -(crc & 1u);
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

std::string find_rksys_path(const std::string& saves_dir) {
    if (saves_dir.empty()) return {};
    // Starlet maps /title/00010004/<tid>/data/ to <saves>/nand/data/ (see ios/fs.cpp).
    const std::string starlet_path = saves_dir + "/nand/data/rksys.dat";
    if (file_exists(starlet_path)) return starlet_path;
    const std::string usa = saves_dir + "/nand/title/00010004/524d4345/data/rksys.dat";
    if (file_exists(usa)) return usa;
    const std::string pal = saves_dir + "/nand/title/00010004/524d4350/data/rksys.dat";
    if (file_exists(pal)) return pal;
    return starlet_path;
}

RksysStatus load_rksys(const std::string& path, RksysFile& out, std::string& error) {
    out = {};
    out.path = path;
    error.clear();

    if (path.empty() || !file_exists(path)) {
        error = "rksys.dat not found (launch game once to create a save)";
        return RksysStatus::not_found;
    }

    struct stat st{};
    if (::stat(path.c_str(), &st) != 0) {
        error = "cannot stat rksys.dat";
        return RksysStatus::io_error;
    }
    if (static_cast<std::size_t>(st.st_size) != kRksysSize) {
        error = "unexpected rksys.dat size (" + std::to_string(st.st_size) + " bytes)";
        return RksysStatus::invalid_size;
    }

    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        error = "cannot open rksys.dat for reading";
        return RksysStatus::io_error;
    }
    out.data.resize(kRksysSize);
    in.read(reinterpret_cast<char*>(out.data.data()), static_cast<std::streamsize>(kRksysSize));
    if (in.gcount() != static_cast<std::streamsize>(kRksysSize)) {
        out.data.clear();
        error = "short read on rksys.dat";
        return RksysStatus::io_error;
    }

    if (std::memcmp(out.data.data(), "RKSD0006", 8) != 0) {
        out.data.clear();
        error = "invalid rksys.dat header magic";
        return RksysStatus::bad_magic;
    }

    const std::uint32_t stored = read_be32(out.data.data() + kCrc32Offset);
    const std::uint32_t computed = rksys_crc32(out.data.data(), kCrc32Offset);
    if (stored != computed) {
        out.data.clear();
        error = "rksys.dat checksum mismatch (refusing to edit)";
        return RksysStatus::bad_checksum;
    }

    parse_slots(out);
    return RksysStatus::ok;
}

bool rename_rksys_license(RksysFile& file, int slot_index, const std::string& raw_name, std::string& error) {
    error.clear();
    if (slot_index < 0 || slot_index >= 4) {
        error = "invalid license slot";
        return false;
    }
    if (file.data.size() != kRksysSize) {
        error = "save file not loaded";
        return false;
    }
    if (!file.slots[std::size_t(slot_index)].occupied) {
        error = "license slot is empty";
        return false;
    }
    const std::string name = trim_right_spaces(raw_name);
    if (name.empty()) {
        error = "name cannot be empty";
        return false;
    }
    if (name.size() > kMiiNameUnits) {
        error = "name exceeds 10 characters";
        return false;
    }
    for (char c : name) {
        if (static_cast<unsigned char>(c) < 0x20 || static_cast<unsigned char>(c) > 0x7E) {
            error = "name contains unsupported character";
            return false;
        }
    }

    // Double-check original integrity before touching disk.
    if (std::memcmp(file.data.data(), "RKSD0006", 8) != 0 ||
        read_be32(file.data.data() + kCrc32Offset) != rksys_crc32(file.data.data(), kCrc32Offset)) {
        error = "save integrity check failed";
        return false;
    }

    // One-time backup of the original unmodified save file.
    const std::string bak_path = file.path + ".bak";
    if (!file_exists(bak_path)) {
        std::string bak_err;
        if (!write_all_sync(bak_path, file.data, bak_err)) {
            error = "backup failed: " + bak_err;
            return false;
        }
    }

    std::vector<std::uint8_t> updated = file.data;
    const std::size_t base = kLicenseBase + std::size_t(slot_index) * kLicenseStride;
    std::uint8_t* name_ptr = updated.data() + base + kMiiNameRel;
    std::memset(name_ptr, 0, kMiiNameUnits * 2);
    for (std::size_t i = 0; i < name.size(); ++i) {
        write_be16(name_ptr + i * 2, static_cast<std::uint16_t>(static_cast<unsigned char>(name[i])));
    }

    const std::uint32_t crc = rksys_crc32(updated.data(), kCrc32Offset);
    write_be32(updated.data() + kCrc32Offset, crc);

    const std::string tmp_path = file.path + ".tmp";
    if (!write_all_sync(tmp_path, updated, error)) {
        return false;
    }
    if (std::rename(tmp_path.c_str(), file.path.c_str()) != 0) {
        std::remove(tmp_path.c_str());
        error = "failed replacing rksys.dat: " + std::string(std::strerror(errno));
        return false;
    }

    file.data = std::move(updated);
    parse_slots(file);
    return true;
}

} // namespace gcrt
