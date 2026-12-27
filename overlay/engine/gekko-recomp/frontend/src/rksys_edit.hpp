// Safe Mario Kart Wii rksys.dat license reader & renamer with magic + CRC-32 validation.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace gcrt {

struct RksysSlot {
    bool occupied = false;
    bool has_non_ascii = false;
    std::uint32_t avatar_id = 0;
    std::uint32_t client_id = 0;
    std::string name; // Up to 10 ASCII chars ('?' substituted for non-ASCII UTF-16BE chars)
};

enum class RksysStatus {
    ok,
    not_found,
    invalid_size,
    bad_magic,
    bad_checksum,
    io_error,
};

struct RksysFile {
    std::string path;
    std::vector<std::uint8_t> data;
    std::array<RksysSlot, 4> slots{};
};

// Standard IEEE 802.3 CRC-32 (polynomial 0xEDB88320).
std::uint32_t rksys_crc32(const std::uint8_t* data, std::size_t len);

// CRC-16/XMODEM (polynomial 0x1021, init 0x0000) used by Wii RFL_DB.dat.
std::uint16_t rfl_crc16(const std::uint8_t* data, std::size_t len);

// Locate rksys.dat under saves_dir (checks Starlet nand/data first, then Dolphin paths).
std::string find_rksys_path(const std::string& saves_dir);

// Locate RFL_DB.dat under Starlet's /shared2/menu/FaceLib mapping (saves_dir/nand/menu/FaceLib/RFL_DB.dat).
std::string find_rfl_db_path(const std::string& saves_dir);

// Load and strictly validate rksys.dat (size 0x2BC000, magic RKSD0006, BE CRC-32 at 0x27FFC).
RksysStatus load_rksys(const std::string& path, RksysFile& out, std::string& error);

// Rename an occupied license slot (0..3) to new_name (1..10 printable ASCII chars),
// recompute CRC-32, create a one-time .bak if missing, and atomically replace rksys.dat.
bool rename_rksys_license(RksysFile& file, int slot_index, const std::string& new_name, std::string& error);

// Same as above, and also syncs the linked Mii name inside RFL_DB.dat (creating a minimal valid
// database + regular Mii entry if missing or if the license points to a built-in Guest Mii).
// Sets rfl_note to a short status string (empty if unchanged/disabled).
bool rename_rksys_license(RksysFile& file, int slot_index, const std::string& new_name,
                          const std::string& saves_dir, std::string& rfl_note, std::string& error);

} // namespace gcrt
