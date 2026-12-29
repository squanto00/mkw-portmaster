// Clean-room baseline 4:2:0 JPEG-to-GameCube/Wii 8x4-tile YCbCr decoder for THPVideoDecode.
// Zero external dependencies (avoids libjpeg.so.8 vs Debian 13 libjpeg.so.62 ABI mismatches).
// THP quirk (omitted 0x00 stuffing after 0xFF in entropy data, 8x4 tiling, and r3-r6 ABI)
// identified from luketucich/mkw-portmaster commit 3bb0b3d.
#pragma once

#include "gcrt/runtime.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace mkw::thp {

inline bool guest_ram_ok(std::uint32_t address, std::uint32_t count) {
    return (address >= 0x80004000u && std::uint64_t(address) + count <= 0x81800000u) ||
           (address >= 0x90000000u && std::uint64_t(address) + count <= 0x94000000u);
}

inline constexpr std::uint8_t kZigZag[64] = {
     0,  1,  8, 16,  9,  2,  3, 10,
    17, 24, 32, 25, 18, 11,  4,  5,
    12, 19, 26, 33, 40, 48, 41, 34,
    27, 20, 13,  6,  7, 14, 21, 28,
    35, 42, 49, 56, 57, 50, 43, 36,
    29, 22, 15, 23, 30, 37, 44, 51,
    58, 59, 52, 45, 38, 31, 39, 46,
    53, 60, 61, 54, 47, 55, 62, 63,
};

struct HuffTable {
    bool valid = false;
    std::uint16_t maxcode[17]{};
    std::int32_t valoffset[17]{};
    std::uint8_t huffval[256]{};
    // 9-bit fast lookup table: (len << 8) | sym, or 0 if code > 9 bits.
    std::uint16_t fast[512]{};

    bool build(const std::uint8_t counts[16], const std::uint8_t* vals, int total) {
        if (total < 0 || total > 256) return false;
        std::memcpy(huffval, vals, std::size_t(total));
        std::memset(fast, 0, sizeof(fast));
        std::uint32_t code = 0;
        int idx = 0;
        maxcode[0] = 0;
        valoffset[0] = 0;
        for (int len = 1; len <= 16; ++len) {
            const int c = counts[len - 1];
            if (idx + c > total) return false;
            valoffset[len] = idx - int(code);
            if (c == 0) {
                maxcode[len] = 0;
            } else {
                for (int k = 0; k < c; ++k) {
                    const std::uint32_t cur = code + std::uint32_t(k);
                    if (cur >= (1u << len)) return false;
                    if (len <= 9) {
                        const std::uint16_t entry = std::uint16_t((len << 8) | huffval[idx + k]);
                        const std::uint32_t shift = std::uint32_t(9 - len);
                        const std::uint32_t base = cur << shift;
                        const std::uint32_t rep = 1u << shift;
                        for (std::uint32_t r = 0; r < rep; ++r) fast[base + r] = entry;
                    }
                }
                code += std::uint32_t(c);
                maxcode[len] = std::uint16_t(code); // exclusive upper bound for len-bit code
                idx += c;
            }
            code <<= 1;
        }
        valid = (idx == total);
        return valid;
    }
};

struct BitReader {
    const std::uint8_t* p;
    const std::uint8_t* end;
    std::uint64_t buf = 0;
    int bits = 0;
    bool overflow = false;

    BitReader(const std::uint8_t* data, const std::uint8_t* data_end) : p(data), end(data_end) {}

    // THP omits 0x00 stuffing after 0xFF in entropy-coded data, so consume bytes verbatim.
    inline void refill() {
        while (bits <= 56) {
            std::uint64_t byte = 0;
            if (p < end) {
                byte = *p++;
            } else {
                // Allow padding reads to finish the final symbol; mark overflow only if way past end.
                if (bits < 0) overflow = true;
            }
            buf = (buf << 8) | byte;
            bits += 8;
        }
    }

    inline int peek9() {
        if (bits < 9) refill();
        return int((buf >> (bits - 9)) & 0x1ffu);
    }

    inline void drop(int n) {
        bits -= n;
    }

    inline std::uint32_t get_bits(int n) {
        if (n == 0) return 0;
        if (bits < n) refill();
        bits -= n;
        if (bits < 0) { overflow = true; return 0; }
        return std::uint32_t((buf >> bits) & ((1ull << n) - 1ull));
    }

    inline bool decode_huff(const HuffTable& h, std::uint8_t& sym) {
        if (bits < 16) refill();
        if (bits < 9) { overflow = true; return false; }
        const int idx9 = int((buf >> (bits - 9)) & 0x1ffu);
        if (const std::uint16_t f = h.fast[idx9]) {
            bits -= (f >> 8);
            if (bits < 0) { overflow = true; return false; }
            sym = std::uint8_t(f & 0xffu);
            return true;
        }
        for (int len = 10; len <= 16; ++len) {
            if (bits < len) continue;
            const std::uint32_t code = std::uint32_t((buf >> (bits - len)) & ((1ull << len) - 1ull));
            if (h.maxcode[len] != 0 && code < h.maxcode[len]) {
                bits -= len;
                const int vi = int(code) + h.valoffset[len];
                if (vi < 0 || vi >= 256) return false;
                sym = h.huffval[vi];
                return true;
            }
        }
        return false;
    }

    static inline std::int32_t extend(std::uint32_t val, int s) {
        if (s == 0) return 0;
        const std::uint32_t vt = 1u << (s - 1);
        return (val < vt) ? std::int32_t(val) - std::int32_t((1u << s) - 1u) : std::int32_t(val);
    }
};

inline std::uint8_t clamp8(std::int32_t v) {
    return static_cast<std::uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

// Loeffler/IJG-style fixed-point 8x8 IDCT (12-bit scaling, exact to ~1 LSB vs libjpeg).
// Writes directly into two vertically adjacent GameCube/Wii 8x4 tiles (32 bytes each).
inline void idct_to_8x4_tiles(const std::int32_t in[64], std::uint8_t* top_tile, std::uint8_t* bot_tile,
                              bool ac_any) {
    if (!ac_any) {
        const std::uint8_t dc = clamp8(((in[0] + 4) >> 3) + 128);
        std::memset(top_tile, dc, 32);
        std::memset(bot_tile, dc, 32);
        return;
    }
    // Loeffler/IJG 12-bit fixed-point multipliers (exact rounded values of constant * 4096).
    constexpr std::int32_t kF0 = 2217;   //  0.541196100 * 4096
    constexpr std::int32_t kF1 = -7568;  // -1.847759065 * 4096
    constexpr std::int32_t kF2 = 3135;   //  0.765366865 * 4096
    constexpr std::int32_t kF3 = 1223;   //  0.298631336 * 4096
    constexpr std::int32_t kF4 = 8410;   //  2.053119869 * 4096
    constexpr std::int32_t kF5 = 12586;  //  3.072711026 * 4096
    constexpr std::int32_t kF6 = 6149;   //  1.501321110 * 4096
    constexpr std::int32_t kF7 = -3686;  // -0.899976223 * 4096
    constexpr std::int32_t kF8 = -10498; // -2.562915447 * 4096
    constexpr std::int32_t kF9 = -8035;  // -1.961570560 * 4096
    constexpr std::int32_t kFA = -1598;  // -0.390180644 * 4096
    constexpr std::int32_t kP5 = 4816;   //  1.175875602 * 4096

    std::int32_t tmp[64];
    for (int r = 0; r < 8; ++r) {
        const std::int32_t* s = in + r * 8;
        std::int32_t* d = tmp + r * 8;
        if ((s[1] | s[2] | s[3] | s[4] | s[5] | s[6] | s[7]) == 0) {
            const std::int32_t dc = s[0] << 2;
            d[0] = d[1] = d[2] = d[3] = d[4] = d[5] = d[6] = d[7] = dc;
            continue;
        }
        std::int32_t p2 = s[2], p3 = s[6];
        std::int32_t p1 = (p2 + p3) * kF0;
        std::int32_t t2 = p1 + p3 * kF1;
        std::int32_t t3 = p1 + p2 * kF2;
        p2 = s[0]; p3 = s[4];
        std::int32_t t0 = (p2 + p3) << 12;
        std::int32_t t1 = (p2 - p3) << 12;
        std::int32_t x0 = t0 + t3;
        std::int32_t x3 = t0 - t3;
        std::int32_t x1 = t1 + t2;
        std::int32_t x2 = t1 - t2;

        t0 = s[7]; t1 = s[5]; t2 = s[3]; t3 = s[1];
        p3 = t0 + t2;
        std::int32_t p4 = t1 + t3;
        p1 = t0 + t3;
        p2 = t1 + t2;
        std::int32_t p5 = (p3 + p4) * kP5; // 1.175875602 * 4096
        t0 = t0 * kF3;
        t1 = t1 * kF4;
        t2 = t2 * kF5;
        t3 = t3 * kF6;
        p1 = p1 * kF7;
        p2 = p2 * kF8;
        p3 = p3 * kF9;
        p4 = p4 * kFA;
        p3 += p5;
        p4 += p5;
        t0 += p1 + p3;
        t1 += p2 + p4;
        t2 += p2 + p3;
        t3 += p1 + p4;

        x0 += 512; x1 += 512; x2 += 512; x3 += 512;
        d[0] = (x0 + t3) >> 10;
        d[7] = (x0 - t3) >> 10;
        d[1] = (x1 + t2) >> 10;
        d[6] = (x1 - t2) >> 10;
        d[2] = (x2 + t1) >> 10;
        d[5] = (x2 - t1) >> 10;
        d[3] = (x3 + t0) >> 10;
        d[4] = (x3 - t0) >> 10;
    }

    for (int col = 0; col < 8; ++col) {
        const std::int32_t s0 = tmp[col + 0],  s1 = tmp[col + 8],  s2 = tmp[col + 16], s3 = tmp[col + 24];
        const std::int32_t s4 = tmp[col + 32], s5 = tmp[col + 40], s6 = tmp[col + 48], s7 = tmp[col + 56];
        std::int32_t p2 = s2, p3 = s6;
        std::int32_t p1 = (p2 + p3) * kF0;
        std::int32_t t2 = p1 + p3 * kF1;
        std::int32_t t3 = p1 + p2 * kF2;
        p2 = s0; p3 = s4;
        std::int32_t t0 = (p2 + p3) << 12;
        std::int32_t t1 = (p2 - p3) << 12;
        std::int32_t x0 = t0 + t3;
        std::int32_t x3 = t0 - t3;
        std::int32_t x1 = t1 + t2;
        std::int32_t x2 = t1 - t2;

        t0 = s7; t1 = s5; t2 = s3; t3 = s1;
        p3 = t0 + t2;
        std::int32_t p4 = t1 + t3;
        p1 = t0 + t3;
        p2 = t1 + t2;
        std::int32_t p5 = (p3 + p4) * kP5;
        t0 = t0 * kF3;
        t1 = t1 * kF4;
        t2 = t2 * kF5;
        t3 = t3 * kF6;
        p1 = p1 * kF7;
        p2 = p2 * kF8;
        p3 = p3 * kF9;
        p4 = p4 * kFA;
        p3 += p5;
        p4 += p5;
        t0 += p1 + p3;
        t1 += p2 + p4;
        t2 += p2 + p3;
        t3 += p1 + p4;

        // Round and add DC level shift (+128) at 17 fractional bits: 128 << 17 + 1 << 16.
        constexpr std::int32_t kBias = 65536 + (128 << 17);
        x0 += kBias; x1 += kBias; x2 += kBias; x3 += kBias;
        top_tile[0 * 8 + col] = clamp8((x0 + t3) >> 17);
        bot_tile[3 * 8 + col] = clamp8((x0 - t3) >> 17);
        top_tile[1 * 8 + col] = clamp8((x1 + t2) >> 17);
        bot_tile[2 * 8 + col] = clamp8((x1 - t2) >> 17);
        top_tile[2 * 8 + col] = clamp8((x2 + t1) >> 17);
        bot_tile[1 * 8 + col] = clamp8((x2 - t1) >> 17);
        top_tile[3 * 8 + col] = clamp8((x3 + t0) >> 17);
        bot_tile[0 * 8 + col] = clamp8((x3 - t0) >> 17);
    }
}

struct Decoder {
    std::int32_t quant[4][64]{};
    bool quant_valid[4]{};
    HuffTable dc_huff[4]{};
    HuffTable ac_huff[4]{};

    bool decode_block(BitReader& br, const HuffTable& dc_t, const HuffTable& ac_t,
                      const std::int32_t qt[64], std::int32_t& dc_pred,
                      std::int32_t block[64], bool& ac_any) {
        std::memset(block, 0, 64 * sizeof(std::int32_t));
        std::uint8_t sym = 0;
        if (!br.decode_huff(dc_t, sym) || sym > 11) return false;
        if (sym) {
            dc_pred += BitReader::extend(br.get_bits(sym), sym);
        }
        block[0] = dc_pred * qt[0];
        ac_any = false;
        for (int k = 1; k < 64;) {
            if (!br.decode_huff(ac_t, sym)) return false;
            if (sym == 0) break; // EOB
            const int run = sym >> 4;
            const int s = sym & 0x0f;
            if (s == 0) {
                if (run != 15) return false;
                k += 16;
                continue;
            }
            if (s > 10) return false;
            k += run;
            if (k >= 64) return false;
            const std::int32_t v = BitReader::extend(br.get_bits(s), s);
            if (v) {
                block[kZigZag[k]] = v * qt[k];
                ac_any = true;
            }
            ++k;
        }
        return !br.overflow;
    }

    bool parse_and_decode(const std::uint8_t* src, std::uint32_t size,
                          std::uint8_t* dst_y, std::uint8_t* dst_u, std::uint8_t* dst_v,
                          unsigned& out_w, unsigned& out_h, bool probe_only = false) {
        if (size < 32 || size > 512 * 1024 || src[0] != 0xff || src[1] != 0xd8) return false;
        std::uint32_t end = size;
        while (end > size - 3 && src[end - 1] == 0) --end;
        if (end < 4 || src[end - 2] != 0xff || src[end - 1] != 0xd9) return false;
        end -= 2;

        std::memset(quant_valid, 0, sizeof(quant_valid));
        for (int i = 0; i < 4; ++i) {
            dc_huff[i].valid = false;
            ac_huff[i].valid = false;
        }

        unsigned width = 0, height = 0;
        int comp_q[3]{}, comp_dc[3]{}, comp_ac[3]{};
        std::uint32_t at = 2;
        std::uint32_t scan_start = 0;

        while (at + 4 <= end && at < 2048 && src[at] == 0xff) {
            const std::uint8_t marker = src[at + 1];
            const unsigned len = (unsigned(src[at + 2]) << 8) | src[at + 3];
            if (len < 2 || at + 2 + len > end) return false;
            const std::uint8_t* p = src + at + 4;
            const unsigned body = len - 2;
            at += 2 + len;

            if (marker == 0xc0) { // SOF0 baseline
                if (width || body != 15 || p[0] != 8 || p[5] != 3) return false;
                height = (unsigned(p[1]) << 8) | p[2];
                width = (unsigned(p[3]) << 8) | p[4];
                if (!width || !height || width > 768 || height > 768 || ((width | height) & 15)) return false;
                if (p[7] != 0x22 || p[10] != 0x11 || p[13] != 0x11) return false;
                if (p[8] > 3 || p[11] > 3 || p[14] > 3) return false;
                comp_q[0] = p[8]; comp_q[1] = p[11]; comp_q[2] = p[14];
            } else if (marker == 0xdb) { // DQT
                unsigned pos = 0;
                while (pos < body) {
                    const std::uint8_t info = p[pos++];
                    const unsigned prec = info >> 4;
                    const unsigned id = info & 0x0f;
                    if (prec != 0 || id > 3 || pos + 64 > body) return false;
                    for (int k = 0; k < 64; ++k) quant[id][k] = p[pos + k];
                    quant_valid[id] = true;
                    pos += 64;
                }
            } else if (marker == 0xc4) { // DHT
                unsigned pos = 0;
                while (pos < body) {
                    const std::uint8_t info = p[pos++];
                    const unsigned cls = info >> 4;
                    const unsigned id = info & 0x0f;
                    if (cls > 1 || id > 3 || pos + 16 > body) return false;
                    std::uint8_t counts[16];
                    int total = 0;
                    for (int i = 0; i < 16; ++i) {
                        counts[i] = p[pos + i];
                        total += counts[i];
                    }
                    pos += 16;
                    if (pos + unsigned(total) > body) return false;
                    HuffTable& ht = (cls == 0) ? dc_huff[id] : ac_huff[id];
                    if (!ht.build(counts, p + pos, total)) return false;
                    pos += unsigned(total);
                }
            } else if (marker == 0xda) { // SOS
                if (!width || body != 10 || p[0] != 3 || at >= end) return false;
                for (int c = 0; c < 3; ++c) {
                    const std::uint8_t td = p[2 + c * 2] >> 4;
                    const std::uint8_t ta = p[2 + c * 2] & 0x0f;
                    if (td > 3 || ta > 3) return false;
                    comp_dc[c] = td;
                    comp_ac[c] = ta;
                }
                if (p[7] != 0 || p[8] != 63 || p[9] != 0) return false;
                scan_start = at;
                break;
            } else {
                return false;
            }
        }

        if (!width || !scan_start) return false;
        for (int c = 0; c < 3; ++c) {
            if (!quant_valid[comp_q[c]] || !dc_huff[comp_dc[c]].valid || !ac_huff[comp_ac[c]].valid) return false;
        }
        out_w = width;
        out_h = height;
        if (probe_only) return true;

        BitReader br(src + scan_start, src + end);
        const unsigned mcu_w = width / 16;
        const unsigned mcu_h = height / 16;
        const unsigned y_tiles_x = width / 8;
        const unsigned c_tiles_x = (width / 2) / 8;
        std::int32_t dc_pred[3]{0, 0, 0};
        std::int32_t block[64];
        bool ac_any = false;

        for (unsigned my = 0; my < mcu_h; ++my) {
            for (unsigned mx = 0; mx < mcu_w; ++mx) {
                // 4 luminance blocks: (0,0), (8,0), (0,8), (8,8) inside the 16x16 MCU.
                for (unsigned yb = 0; yb < 4; ++yb) {
                    if (!decode_block(br, dc_huff[comp_dc[0]], ac_huff[comp_ac[0]],
                                      quant[comp_q[0]], dc_pred[0], block, ac_any)) {
                        return false;
                    }
                    const unsigned bx = mx * 2 + (yb & 1);
                    const unsigned by = my * 2 + (yb >> 1);
                    const unsigned tile_top = (by * 2) * y_tiles_x + bx;
                    idct_to_8x4_tiles(block, dst_y + tile_top * 32u,
                                      dst_y + (tile_top + y_tiles_x) * 32u, ac_any);
                }
                // Cb block (8x8 -> 2 vertically adjacent 8x4 tiles).
                if (!decode_block(br, dc_huff[comp_dc[1]], ac_huff[comp_ac[1]],
                                  quant[comp_q[1]], dc_pred[1], block, ac_any)) {
                    return false;
                }
                const unsigned c_tile_top = (my * 2) * c_tiles_x + mx;
                idct_to_8x4_tiles(block, dst_u + c_tile_top * 32u,
                                  dst_u + (c_tile_top + c_tiles_x) * 32u, ac_any);
                // Cr block (8x8 -> 2 vertically adjacent 8x4 tiles).
                if (!decode_block(br, dc_huff[comp_dc[2]], ac_huff[comp_ac[2]],
                                  quant[comp_q[2]], dc_pred[2], block, ac_any)) {
                    return false;
                }
                idct_to_8x4_tiles(block, dst_v + c_tile_top * 32u,
                                  dst_v + (c_tile_top + c_tiles_x) * 32u, ac_any);
            }
        }
        return true;
    }

    bool run(const gc_ctx* c) {
        const auto src = c->r[3], y = c->r[4], u = c->r[5], v = c->r[6];
        if (!guest_ram_ok(src - 4, 4) || (src & 3)) return false;
        const auto n = gcrt::read32(src - 4);
        if (!guest_ram_ok(src, n)) return false;
        unsigned w = 0, h = 0;
        if (!parse_and_decode(gcrt::host(src), n, nullptr, nullptr, nullptr, w, h, true)) return false;
        const unsigned a = w * h;
        if (!guest_ram_ok(y, a + a / 2) || u != y + a || v != u + a / 4) return false;
        if (src < v + a / 4 && src + n > y) return false;
        return parse_and_decode(gcrt::host(src), n, gcrt::host(y), gcrt::host(u), gcrt::host(v), w, h, false);
    }
};

} // namespace mkw::thp

extern "C" __attribute__((used, visibility("default"))) void wrap_MkwThpDecode(gc_ctx* c, gc_func orig) {
    static mkw::thp::Decoder decoder;
    static bool logged_ok = false, logged_fb = false;
    if (decoder.run(c)) {
        if (!logged_ok) {
            logged_ok = true;
            std::printf("MKW: native THP 4:2:0 JPEG decoder active\n");
            std::fflush(stdout);
        }
        c->r[3] = 0;
    } else {
        if (!logged_fb) {
            logged_fb = true;
            std::printf("MKW: THP decoder fell back to guest code\n");
            std::fflush(stdout);
        }
        orig(c);
    }
}
