#include "rksys_edit.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <dirent.h>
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

// Verified RFL_DB.dat layout (/shared2/menu/FaceLib/RFL_DB.dat -> saves/nand/menu/FaceLib/RFL_DB.dat):
//   0x00000: "RNOD" magic (4 bytes)
//   0x00004 + slot * 0x4A: 100 Mii records (74 bytes each)
//   0x01CEC: 0x80 database marker byte
//   0x01D00: "RNHD" magic + 0xFFFFFFFF
//   0x1F1DE: CRC-16/XMODEM (uint16 BE) over [0x00000, 0x1F1DE)
//   Total size: 779,968 bytes (0xBE6C0)
constexpr std::size_t kRflSize = 779968;
constexpr std::size_t kRflEntries = 100;
constexpr std::size_t kRflEntryOffset = 0x04;
constexpr std::size_t kRflEntrySize = 0x4A;
constexpr std::size_t kRflMarkerOffset = 0x1CEC;
constexpr std::size_t kRflHeaderOffset = 0x1D00;
constexpr std::size_t kRflCrc16Offset = 0x1F1DE;
// Matches Starlet net_offline.cpp kOfflineMac {0x02, 0x4D, 0x4B, 0x57, 0x00, 0x01}:
// systemID0 = (0x02 + 0x4D + 0x4B) & 0xFF = 0x9A; systemID1..3 = 0x57, 0x00, 0x01.
constexpr std::uint32_t kDefaultClientId = 0x9A570001u;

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

bool make_parent_dirs(const std::string& file_path) {
    const std::size_t slash = file_path.find_last_of('/');
    if (slash == std::string::npos || slash == 0) return true;
    const std::string dir = file_path.substr(0, slash);
    for (std::size_t at = 1; at <= dir.size(); ++at) {
        if (at == dir.size() || dir[at] == '/') {
            const std::string part = dir.substr(0, at);
            if (::mkdir(part.c_str(), 0755) != 0 && errno != EEXIST) return false;
        }
    }
    return true;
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

void write_utf16be_name(std::uint8_t* dst, const std::string& name) {
    std::memset(dst, 0, kMiiNameUnits * 2);
    for (std::size_t i = 0; i < name.size() && i < kMiiNameUnits; ++i) {
        write_be16(dst + i * 2, static_cast<std::uint16_t>(static_cast<unsigned char>(name[i])));
    }
}

void init_default_mii(std::uint8_t* entry, int slot_index, const std::string& name,
                      std::uint32_t avatar_id, std::uint32_t client_id) {
    std::memset(entry, 0, kRflEntrySize);
    // 0x00..0x01: invalid=0, isGirl=0, month=0, day=0, favColor=slot%12, isFavorite=0
    write_be16(entry + 0x00, static_cast<std::uint16_t>((slot_index % 12) << 1));
    write_utf16be_name(entry + 0x02, name);
    entry[0x16] = 0x40; // height
    entry[0x17] = 0x40; // weight
    write_be32(entry + 0x18, avatar_id);
    write_be32(entry + 0x1C, client_id);
    // Valid default face/hair/eyebrows/eyes/nose/mouth (WiiBrew Mii_data MSB-first layout).
    write_be16(entry + 0x20, 0x0000);
    write_be16(entry + 0x22, 0x0000);
    write_be32(entry + 0x24, (4u << 22) | (4u << 9) | (10u << 4) | 2u);
    write_be32(entry + 0x28, (2u << 26) | (4u << 21) | (12u << 16) | (4u << 9) | (2u << 5));
    write_be16(entry + 0x2C, static_cast<std::uint16_t>((1u << 12) | (4u << 8) | (9u << 3)));
    write_be16(entry + 0x2E, static_cast<std::uint16_t>((4u << 5) | 13u));
    write_be16(entry + 0x30, static_cast<std::uint16_t>((4u << 5) | 10u));
    write_be16(entry + 0x32, static_cast<std::uint16_t>((4u << 5) | 10u));
    write_be16(entry + 0x34, static_cast<std::uint16_t>((4u << 11) | (20u << 6) | (2u << 1)));
    write_utf16be_name(entry + 0x36, "MKW");
}

bool is_guest_or_empty_id(std::uint32_t avatar_id, std::uint32_t client_id) {
    return avatar_id == 0 || client_id == 0 ||
           (avatar_id >= 0x80000000u && avatar_id <= 0x80000005u);
}

bool sync_rfl_db(const std::string& rfl_path, int slot_index, const std::string& name,
                 std::uint32_t& avatar_id_io, std::uint32_t& client_id_io, std::string& note) {
    note.clear();
    if (rfl_path.empty()) return true;

    std::vector<std::uint8_t> db;
    const bool existed = file_exists(rfl_path);
    if (existed) {
        struct stat st{};
        if (::stat(rfl_path.c_str(), &st) != 0 || static_cast<std::size_t>(st.st_size) != kRflSize) {
            note = "RFL_DB SIZE INVALID; SKIPPED";
            return true;
        }
        std::ifstream in(rfl_path, std::ios::binary);
        db.resize(kRflSize);
        in.read(reinterpret_cast<char*>(db.data()), static_cast<std::streamsize>(kRflSize));
        if (in.gcount() != static_cast<std::streamsize>(kRflSize) ||
            std::memcmp(db.data(), "RNOD", 4) != 0 ||
            read_be16(db.data() + kRflCrc16Offset) != rfl_crc16(db.data(), kRflCrc16Offset)) {
            note = "RFL_DB CHECKSUM BAD; SKIPPED";
            return true;
        }
        const std::string bak_path = rfl_path + ".bak";
        if (!file_exists(bak_path)) {
            std::string bak_err;
            if (!write_all_sync(bak_path, db, bak_err)) {
                note = "RFL_DB BACKUP FAILED";
                return true;
            }
        }
    } else {
        if (!make_parent_dirs(rfl_path)) {
            note = "RFL_DB MKDIR FAILED";
            return true;
        }
        db.assign(kRflSize, 0);
        std::memcpy(db.data(), "RNOD", 4);
        db[kRflMarkerOffset] = 0x80;
        std::memcpy(db.data() + kRflHeaderOffset, "RNHD", 4);
        write_be32(db.data() + kRflHeaderOffset + 4, 0xFFFFFFFFu);
    }

    int match_idx = -1;
    int empty_idx = -1;
    for (std::size_t i = 0; i < kRflEntries; ++i) {
        const std::uint8_t* ent = db.data() + kRflEntryOffset + i * kRflEntrySize;
        const std::uint32_t eid = read_be32(ent + 0x18);
        const std::uint32_t ecid = read_be32(ent + 0x1C);
        if (match_idx < 0 && !is_guest_or_empty_id(avatar_id_io, client_id_io) &&
            eid == avatar_id_io && ecid == client_id_io) {
            match_idx = static_cast<int>(i);
            break;
        }
        if (empty_idx < 0 && eid == 0 && ent[0x02] == 0 && ent[0x03] == 0) {
            empty_idx = static_cast<int>(i);
        }
    }

    if (match_idx >= 0) {
        std::uint8_t* ent = db.data() + kRflEntryOffset + std::size_t(match_idx) * kRflEntrySize;
        write_utf16be_name(ent + 0x02, name);
        note = "RFL MII UPDATED";
    } else if (empty_idx >= 0) {
        std::uint32_t target_id = avatar_id_io;
        std::uint32_t target_cid = client_id_io;
        if (is_guest_or_empty_id(target_id, target_cid)) {
            target_cid = kDefaultClientId;
            target_id = 0x80100001u + static_cast<std::uint32_t>(slot_index);
            // Avoid colliding with any existing Mii ID (keep top 3 bits = 100: normal/editable).
            bool used = true;
            while (used) {
                used = false;
                for (std::size_t i = 0; i < kRflEntries; ++i) {
                    const std::uint8_t* ent = db.data() + kRflEntryOffset + i * kRflEntrySize;
                    if (read_be32(ent + 0x18) == target_id && read_be32(ent + 0x1C) == target_cid) {
                        used = true;
                        target_id = 0x80000000u | ((target_id + 1u) & 0x1FFFFFFFu);
                        break;
                    }
                }
            }
        }
        std::uint8_t* ent = db.data() + kRflEntryOffset + std::size_t(empty_idx) * kRflEntrySize;
        init_default_mii(ent, slot_index, name, target_id, target_cid);
        avatar_id_io = target_id;
        client_id_io = target_cid;
        note = existed ? "RFL MII CREATED" : "RFL_DB CREATED";
    } else {
        note = "RFL_DB FULL; RKSYS ONLY";
        return true;
    }

    write_be16(db.data() + kRflCrc16Offset, rfl_crc16(db.data(), kRflCrc16Offset));
    const std::string tmp_path = rfl_path + ".tmp";
    std::string io_err;
    if (!write_all_sync(tmp_path, db, io_err)) {
        note = "RFL_DB WRITE FAILED";
        return true;
    }
    if (std::rename(tmp_path.c_str(), rfl_path.c_str()) != 0) {
        std::remove(tmp_path.c_str());
        note = "RFL_DB RENAME FAILED";
        return true;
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

std::uint16_t rfl_crc16(const std::uint8_t* data, std::size_t len) {
    std::uint16_t crc = 0x0000u;
    for (std::size_t i = 0; i < len; ++i) {
        crc ^= static_cast<std::uint16_t>(data[i]) << 8;
        for (int b = 0; b < 8; ++b) {
            if (crc & 0x8000u) crc = static_cast<std::uint16_t>((crc << 1) ^ 0x1021u);
            else crc = static_cast<std::uint16_t>(crc << 1);
        }
    }
    return crc;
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
    const std::string jpn = saves_dir + "/nand/title/00010004/524d434a/data/rksys.dat";
    if (file_exists(jpn)) return jpn;
    const std::string kor = saves_dir + "/nand/title/00010004/524d434b/data/rksys.dat";
    if (file_exists(kor)) return kor;
    return starlet_path;
}

std::string find_rfl_db_path(const std::string& saves_dir) {
    if (saves_dir.empty()) return {};
    // Starlet strips the leading "shared2" segment (see engine/starlet/src/ios/fs.cpp:58-60).
    return saves_dir + "/nand/menu/FaceLib/RFL_DB.dat";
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
    std::string note;
    return rename_rksys_license(file, slot_index, raw_name, {}, note, error);
}

bool rename_rksys_license(RksysFile& file, int slot_index, const std::string& raw_name,
                          const std::string& saves_dir, std::string& rfl_note, std::string& error) {
    rfl_note.clear();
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
    std::uint8_t* blk = updated.data() + base;
    write_utf16be_name(blk + kMiiNameRel, name);

    // Sync RFL_DB.dat before replacing rksys.dat so any newly assigned Mii ID is already on disk.
    if (!saves_dir.empty()) {
        std::uint32_t avatar_id = read_be32(blk + kAvatarIdRel);
        std::uint32_t client_id = read_be32(blk + kClientIdRel);
        sync_rfl_db(find_rfl_db_path(saves_dir), slot_index, name, avatar_id, client_id, rfl_note);
        write_be32(blk + kAvatarIdRel, avatar_id);
        write_be32(blk + kClientIdRel, client_id);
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

namespace {

std::string lower_ext(const std::string& name) {
    const std::size_t dot = name.find_last_of('.');
    if (dot == std::string::npos) return {};
    std::string ext = name.substr(dot);
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return ext;
}

bool is_mii_candidate_ext(const std::string& name) {
    const std::string ext = lower_ext(name);
    return ext == ".mii" || ext == ".mae" || ext == ".miigx" ||
           ext == ".rcd" || ext == ".rsd" || ext == ".dat" || ext == ".bin";
}

void decode_utf16be_name(const std::uint8_t* ptr, std::string& out, bool& has_non_ascii) {
    out.clear();
    has_non_ascii = false;
    for (std::size_t c = 0; c < kMiiNameUnits; ++c) {
        const std::uint16_t u = read_be16(ptr + c * 2);
        if (u == 0) break;
        if (u >= 0x20 && u <= 0x7E) {
            out.push_back(static_cast<char>(u));
        } else {
            has_non_ascii = true;
            out.push_back('?');
        }
    }
}

bool read_file_bytes(const std::string& path, std::vector<std::uint8_t>& out, std::size_t max_bytes, std::string& error) {
    out.clear();
    struct stat st{};
    if (::stat(path.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) {
        error = "file not found";
        return false;
    }
    if (st.st_size <= 0 || static_cast<std::size_t>(st.st_size) > max_bytes) {
        error = "unexpected file size (" + std::to_string(st.st_size) + " B)";
        return false;
    }
    const std::size_t sz = static_cast<std::size_t>(st.st_size);
    std::ifstream in(path, std::ios::binary);
    if (!in.is_open()) {
        error = "cannot open file";
        return false;
    }
    out.resize(sz);
    in.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(sz));
    if (in.gcount() != static_cast<std::streamsize>(sz)) {
        out.clear();
        error = "short read";
        return false;
    }
    return true;
}

int count_rfl_db_miis(const std::vector<std::uint8_t>& db) {
    int count = 0;
    for (std::size_t i = 0; i < kRflEntries; ++i) {
        const std::uint8_t* ent = db.data() + kRflEntryOffset + i * kRflEntrySize;
        if ((ent[0] & 0x80u) != 0) continue;
        const std::uint32_t eid = read_be32(ent + 0x18);
        if (eid != 0 || ent[0x02] != 0 || ent[0x03] != 0) ++count;
    }
    return count;
}

bool parse_mii_bytes(const std::vector<std::uint8_t>& buf, MiiImportEntry& out) {
    out.kind = MiiImportKind::unknown;
    out.valid = false;
    out.has_non_ascii = false;
    out.mii_name.clear();
    out.db_mii_count = 0;
    out.avatar_id = 0;
    out.client_id = 0;

    if (buf.size() == kRflSize) {
        out.kind = MiiImportKind::rfl_db;
        if (std::memcmp(buf.data(), "RNOD", 4) != 0) {
            out.detail = "BAD RNOD MAGIC";
            return false;
        }
        if (read_be16(buf.data() + kRflCrc16Offset) != rfl_crc16(buf.data(), kRflCrc16Offset)) {
            out.detail = "BAD RFL_DB CRC-16";
            return false;
        }
        out.db_mii_count = count_rfl_db_miis(buf);
        out.detail = "DB: " + std::to_string(out.db_mii_count) + " MIIS";
        out.valid = true;
        return true;
    }
    if (buf.size() == kRflEntrySize || buf.size() == kRflEntrySize + 2) {
        if (buf.size() == kRflEntrySize + 2) {
            out.kind = MiiImportKind::rsd_76;
            const std::uint16_t stored = read_be16(buf.data() + kRflEntrySize);
            const std::uint16_t computed = rfl_crc16(buf.data(), kRflEntrySize);
            if (stored != computed) {
                out.detail = "BAD RSD CRC-16";
                return false;
            }
        } else {
            out.kind = MiiImportKind::rcd_74;
        }
        bool any_nonzero = false;
        for (std::size_t i = 0; i < kRflEntrySize; ++i) {
            if (buf[i] != 0) { any_nonzero = true; break; }
        }
        if (!any_nonzero) {
            out.detail = "EMPTY MII FILE";
            return false;
        }
        if ((buf[0] & 0x80u) != 0) {
            out.detail = "INVALID FLAG SET";
            return false;
        }
        decode_utf16be_name(buf.data() + 0x02, out.mii_name, out.has_non_ascii);
        out.avatar_id = read_be32(buf.data() + 0x18);
        out.client_id = read_be32(buf.data() + 0x1C);
        out.detail = (out.kind == MiiImportKind::rsd_76) ? "76B RSD" : "74B MII";
        out.valid = true;
        return true;
    }
    out.detail = "SIZE " + std::to_string(buf.size()) + "B (74/76B)";
    return false;
}

bool save_rfl_db_atomic(const std::string& rfl_path, const std::vector<std::uint8_t>& db, std::string& error) {
    if (!make_parent_dirs(rfl_path)) {
        error = "cannot create FaceLib dir";
        return false;
    }
    if (file_exists(rfl_path)) {
        const std::string bak_path = rfl_path + ".bak";
        if (!file_exists(bak_path)) {
            std::vector<std::uint8_t> old_db;
            std::string read_err;
            if (!read_file_bytes(rfl_path, old_db, kRflSize + 1, read_err)) {
                error = "backup read failed: " + read_err;
                return false;
            }
            if (!write_all_sync(bak_path, old_db, error)) {
                return false;
            }
        }
    }
    const std::string tmp_path = rfl_path + ".tmp";
    if (!write_all_sync(tmp_path, db, error)) return false;
    if (std::rename(tmp_path.c_str(), rfl_path.c_str()) != 0) {
        std::remove(tmp_path.c_str());
        error = "failed replacing RFL_DB.dat: " + std::string(std::strerror(errno));
        return false;
    }
    return true;
}

std::uint32_t allocate_unique_avatar_id(const std::vector<std::uint8_t>& db, std::uint32_t client_id) {
    std::uint32_t candidate = 0x80100001u;
    for (unsigned tries = 0; tries < 256; ++tries) {
        bool used = false;
        for (std::size_t i = 0; i < kRflEntries; ++i) {
            const std::uint8_t* ent = db.data() + kRflEntryOffset + i * kRflEntrySize;
            if (read_be32(ent + 0x18) == candidate && read_be32(ent + 0x1C) == client_id) {
                used = true;
                break;
            }
        }
        if (!used) return candidate;
        candidate = 0x80000000u | ((candidate + 1u) & 0x1FFFFFFFu);
    }
    return candidate;
}

} // namespace

std::string get_mii_import_dir(const std::string& saves_dir) {
    if (saves_dir.empty()) return {};
    return saves_dir + "/miis";
}

std::vector<MiiImportEntry> scan_mii_imports(const std::string& saves_dir) {
    std::vector<MiiImportEntry> entries;
    const std::string dir_path = get_mii_import_dir(saves_dir);
    if (dir_path.empty()) return entries;
    make_parent_dirs(dir_path + "/.keep");

    DIR* dp = ::opendir(dir_path.c_str());
    if (!dp) return entries;
    while (struct dirent* de = ::readdir(dp)) {
        const std::string name = de->d_name;
        if (name.empty() || name[0] == '.') continue;
        if (!is_mii_candidate_ext(name)) continue;
        const std::string full = dir_path + "/" + name;
        struct stat st{};
        if (::stat(full.c_str(), &st) != 0 || !S_ISREG(st.st_mode)) continue;

        MiiImportEntry item;
        item.path = full;
        item.filename = name;
        if (static_cast<std::size_t>(st.st_size) == kRflSize ||
            static_cast<std::size_t>(st.st_size) == kRflEntrySize ||
            static_cast<std::size_t>(st.st_size) == kRflEntrySize + 2) {
            std::vector<std::uint8_t> buf;
            std::string err;
            if (read_file_bytes(full, buf, kRflSize, err)) {
                parse_mii_bytes(buf, item);
            } else {
                item.detail = "READ ERROR";
            }
        } else {
            item.detail = "SIZE " + std::to_string(st.st_size) + "B (74/76B)";
        }
        entries.push_back(std::move(item));
    }
    ::closedir(dp);
    std::sort(entries.begin(), entries.end(), [](const MiiImportEntry& a, const MiiImportEntry& b) {
        if (a.valid != b.valid) return a.valid > b.valid;
        return a.filename < b.filename;
    });
    return entries;
}

bool import_mii_entry(const MiiImportEntry& entry, const std::string& saves_dir,
                      int link_slot, RksysFile* rksys_opt, std::string& summary, std::string& error) {
    summary.clear();
    error.clear();
    if (saves_dir.empty()) {
        error = "saves directory unset";
        return false;
    }

    std::vector<std::uint8_t> raw;
    if (!read_file_bytes(entry.path, raw, kRflSize, error)) return false;

    MiiImportEntry parsed;
    if (!parse_mii_bytes(raw, parsed) || !parsed.valid) {
        error = parsed.detail.empty() ? "invalid Mii file" : parsed.detail;
        return false;
    }

    const std::string rfl_path = find_rfl_db_path(saves_dir);
    if (parsed.kind == MiiImportKind::rfl_db) {
        if (!save_rfl_db_atomic(rfl_path, raw, error)) return false;
        summary = "REPLACED RFL_DB (" + std::to_string(parsed.db_mii_count) + " MIIS)";
        return true;
    }

    // Load or initialize RFL_DB.dat.
    std::vector<std::uint8_t> db;
    if (file_exists(rfl_path)) {
        if (!read_file_bytes(rfl_path, db, kRflSize, error) || db.size() != kRflSize) {
            if (error.empty()) error = "existing RFL_DB.dat invalid size";
            return false;
        }
        if (std::memcmp(db.data(), "RNOD", 4) != 0 ||
            read_be16(db.data() + kRflCrc16Offset) != rfl_crc16(db.data(), kRflCrc16Offset)) {
            error = "existing RFL_DB.dat checksum bad";
            return false;
        }
    } else {
        db.assign(kRflSize, 0);
        std::memcpy(db.data(), "RNOD", 4);
        db[kRflMarkerOffset] = 0x80;
        std::memcpy(db.data() + kRflHeaderOffset, "RNHD", 4);
        write_be32(db.data() + kRflHeaderOffset + 4, 0xFFFFFFFFu);
    }

    std::array<std::uint8_t, kRflEntrySize> rec{};
    std::memcpy(rec.data(), raw.data(), kRflEntrySize);
    std::uint32_t avatar_id = read_be32(rec.data() + 0x18);
    std::uint32_t client_id = read_be32(rec.data() + 0x1C);
    if (is_guest_or_empty_id(avatar_id, client_id)) {
        client_id = kDefaultClientId;
        avatar_id = allocate_unique_avatar_id(db, client_id);
        write_be32(rec.data() + 0x18, avatar_id);
        write_be32(rec.data() + 0x1C, client_id);
    }

    int match_idx = -1;
    int empty_idx = -1;
    for (std::size_t i = 0; i < kRflEntries; ++i) {
        const std::uint8_t* ent = db.data() + kRflEntryOffset + i * kRflEntrySize;
        const std::uint32_t eid = read_be32(ent + 0x18);
        const std::uint32_t ecid = read_be32(ent + 0x1C);
        if (match_idx < 0 && eid == avatar_id && ecid == client_id) {
            match_idx = static_cast<int>(i);
            break;
        }
        if (empty_idx < 0 && eid == 0 && ent[0x02] == 0 && ent[0x03] == 0) {
            empty_idx = static_cast<int>(i);
        }
    }

    int dest_idx = (match_idx >= 0) ? match_idx : empty_idx;
    if (dest_idx < 0) {
        error = "RFL_DB.dat is full (100 Miis)";
        return false;
    }
    std::memcpy(db.data() + kRflEntryOffset + std::size_t(dest_idx) * kRflEntrySize, rec.data(), kRflEntrySize);
    write_be16(db.data() + kRflCrc16Offset, rfl_crc16(db.data(), kRflCrc16Offset));
    if (!save_rfl_db_atomic(rfl_path, db, error)) return false;

    const std::string disp_name = parsed.mii_name.empty() ? "MII" : parsed.mii_name;
    summary = (match_idx >= 0 ? "UPDATED " : "IMPORTED ") + disp_name;

    if (link_slot >= 0 && link_slot < 4) {
        if (!rksys_opt || rksys_opt->data.size() != kRksysSize) {
            summary += " (NO RKSYS)";
            return true;
        }
        if (!rksys_opt->slots[std::size_t(link_slot)].occupied) {
            summary += " (SLOT EMPTY)";
            return true;
        }
        if (std::memcmp(rksys_opt->data.data(), "RKSD0006", 8) != 0 ||
            read_be32(rksys_opt->data.data() + kCrc32Offset) != rksys_crc32(rksys_opt->data.data(), kCrc32Offset)) {
            error = "rksys.dat integrity check failed";
            return false;
        }
        const std::string bak_path = rksys_opt->path + ".bak";
        if (!file_exists(bak_path)) {
            std::string bak_err;
            if (!write_all_sync(bak_path, rksys_opt->data, bak_err)) {
                error = "backup failed: " + bak_err;
                return false;
            }
        }
        std::vector<std::uint8_t> updated = rksys_opt->data;
        std::uint8_t* blk = updated.data() + kLicenseBase + std::size_t(link_slot) * kLicenseStride;
        bool has_name_bytes = false;
        for (std::size_t i = 0; i < kMiiNameUnits * 2; ++i) {
            if (rec[0x02 + i] != 0) { has_name_bytes = true; break; }
        }
        if (has_name_bytes) std::memcpy(blk + kMiiNameRel, rec.data() + 0x02, kMiiNameUnits * 2);
        write_be32(blk + kAvatarIdRel, avatar_id);
        write_be32(blk + kClientIdRel, client_id);
        write_be32(updated.data() + kCrc32Offset, rksys_crc32(updated.data(), kCrc32Offset));
        const std::string tmp_path = rksys_opt->path + ".tmp";
        if (!write_all_sync(tmp_path, updated, error)) return false;
        if (std::rename(tmp_path.c_str(), rksys_opt->path.c_str()) != 0) {
            std::remove(tmp_path.c_str());
            error = "failed replacing rksys.dat: " + std::string(std::strerror(errno));
            return false;
        }
        rksys_opt->data = std::move(updated);
        parse_slots(*rksys_opt);
        summary += " -> SLOT " + std::to_string(link_slot + 1);
    }
    return true;
}

} // namespace gcrt
