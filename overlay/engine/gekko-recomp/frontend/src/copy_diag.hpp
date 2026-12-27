// Lightweight opt-in diagnostic helpers for dumping EFB and encoded GX texture copies.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

namespace gcrt::diag {

struct RgbaStats {
    int min_r = 255, max_r = 0;
    int min_g = 255, max_g = 0;
    int min_b = 255, max_b = 0;
    int min_a = 255, max_a = 0;
    std::uint64_t sum_r = 0, sum_g = 0, sum_b = 0, sum_a = 0;
    std::uint64_t pixels = 0;
    std::uint64_t nonblack_rgb = 0;
    std::uint64_t alpha_zero = 0;
    std::uint64_t alpha_mid = 0;
    std::uint64_t alpha_full = 0;
};

inline RgbaStats compute_rgba_stats(const std::vector<std::uint8_t>& rgba) {
    RgbaStats s;
    const std::size_t n = rgba.size() / 4;
    s.pixels = n;
    if (n == 0) {
        s.min_r = s.min_g = s.min_b = s.min_a = 0;
        return s;
    }
    for (std::size_t i = 0; i < n; ++i) {
        const int r = rgba[i * 4 + 0];
        const int g = rgba[i * 4 + 1];
        const int b = rgba[i * 4 + 2];
        const int a = rgba[i * 4 + 3];
        s.min_r = std::min(s.min_r, r); s.max_r = std::max(s.max_r, r); s.sum_r += r;
        s.min_g = std::min(s.min_g, g); s.max_g = std::max(s.max_g, g); s.sum_g += g;
        s.min_b = std::min(s.min_b, b); s.max_b = std::max(s.max_b, b); s.sum_b += b;
        s.min_a = std::min(s.min_a, a); s.max_a = std::max(s.max_a, a); s.sum_a += a;
        if (r || g || b) ++s.nonblack_rgb;
        if (a == 0) ++s.alpha_zero;
        else if (a == 255) ++s.alpha_full;
        else ++s.alpha_mid;
    }
    return s;
}

inline std::string format_stats(const RgbaStats& s) {
    if (!s.pixels) return "empty";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "px=%llu rgb_nz=%llu a0=%llu amid=%llu a255=%llu "
                  "R[%d..%d avg=%llu] G[%d..%d avg=%llu] B[%d..%d avg=%llu] A[%d..%d avg=%llu]",
                  static_cast<unsigned long long>(s.pixels),
                  static_cast<unsigned long long>(s.nonblack_rgb),
                  static_cast<unsigned long long>(s.alpha_zero),
                  static_cast<unsigned long long>(s.alpha_mid),
                  static_cast<unsigned long long>(s.alpha_full),
                  s.min_r, s.max_r, static_cast<unsigned long long>(s.sum_r / s.pixels),
                  s.min_g, s.max_g, static_cast<unsigned long long>(s.sum_g / s.pixels),
                  s.min_b, s.max_b, static_cast<unsigned long long>(s.sum_b / s.pixels),
                  s.min_a, s.max_a, static_cast<unsigned long long>(s.sum_a / s.pixels));
    return buf;
}

inline bool write_topdown_ppm(const std::string& path, const std::vector<std::uint8_t>& rgba,
                              int width, int height, bool alpha_gray) {
    if (width <= 0 || height <= 0 || rgba.size() < std::size_t(width) * height * 4) return false;
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return false;
    std::fprintf(f, "P6\n%d %d\n255\n", width, height);
    std::vector<std::uint8_t> row(std::size_t(width) * 3);
    for (int y = 0; y < height; ++y) {
        const std::uint8_t* src = rgba.data() + std::size_t(y) * width * 4;
        for (int x = 0; x < width; ++x) {
            if (alpha_gray) {
                const std::uint8_t a = src[x * 4 + 3];
                row[x * 3 + 0] = a;
                row[x * 3 + 1] = a;
                row[x * 3 + 2] = a;
            } else {
                row[x * 3 + 0] = src[x * 4 + 0];
                row[x * 3 + 1] = src[x * 4 + 1];
                row[x * 3 + 2] = src[x * 4 + 2];
            }
        }
        std::fwrite(row.data(), 1, row.size(), f);
    }
    return std::fflush(f) == 0 && std::fclose(f) == 0;
}

inline std::vector<std::uint8_t> crop_bottomup_to_topdown(const std::vector<std::uint8_t>& efb,
                                                          int efb_w, int efb_h,
                                                          int x, int y, int w, int h) {
    std::vector<std::uint8_t> out(std::size_t(w) * h * 4, 0);
    for (int r = 0; r < h; ++r) {
        const int gy = y + r;
        if (gy < 0 || gy >= efb_h) continue;
        const int src_row = efb_h - 1 - gy;
        const std::uint8_t* src = efb.data() + std::size_t(src_row) * efb_w * 4;
        std::uint8_t* dst = out.data() + std::size_t(r) * w * 4;
        for (int c = 0; c < w; ++c) {
            const int gx = x + c;
            if (gx < 0 || gx >= efb_w) continue;
            for (int k = 0; k < 4; ++k) dst[c * 4 + k] = src[gx * 4 + k];
        }
    }
    return out;
}

// Decode Wii tiled copy formats 2 (IA4), 5 (RGB5A3), and 6 (RGBA8) into top-down RGBA8.
inline bool decode_copy_tiles(unsigned format, const std::uint8_t* data, std::size_t size,
                              int width, int height, std::size_t stride,
                              std::vector<std::uint8_t>& out_rgba) {
    if (!data || width <= 0 || height <= 0) return false;
    if (format != 2 && format != 5 && format != 6) return false;
    const unsigned tw = (format == 2) ? 8u : 4u;
    const unsigned th = 4u;
    const unsigned tb = (format == 6) ? 64u : 32u;
    const std::size_t row_bytes = std::size_t((width + int(tw) - 1) / int(tw)) * tb;
    if (stride < row_bytes) return false;
    const std::size_t need = std::size_t((height + int(th) - 1) / int(th) - 1) * stride + row_bytes;
    if (size < need) return false;

    out_rgba.assign(std::size_t(width) * height * 4, 0);
    auto e4 = [](unsigned v) -> std::uint8_t { return static_cast<std::uint8_t>(v * 17u); };
    auto e5 = [](unsigned v) -> std::uint8_t { return static_cast<std::uint8_t>((v << 3) | (v >> 2)); };

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const std::uint8_t* tile = data + std::size_t(y / int(th)) * stride + std::size_t(x / int(tw)) * tb;
            const unsigned px = unsigned(y % int(th)) * tw + unsigned(x % int(tw));
            std::uint8_t* dst = out_rgba.data() + (std::size_t(y) * width + x) * 4;
            if (format == 2) {
                const std::uint8_t v = tile[px];
                const std::uint8_t i = e4(v & 0x0Fu);
                dst[0] = i; dst[1] = i; dst[2] = i; dst[3] = e4(v >> 4);
            } else if (format == 5) {
                const unsigned w = (unsigned(tile[px * 2]) << 8) | unsigned(tile[px * 2 + 1]);
                if (w & 0x8000u) {
                    dst[0] = e5((w >> 10) & 31u);
                    dst[1] = e5((w >> 5) & 31u);
                    dst[2] = e5(w & 31u);
                    dst[3] = 255;
                } else {
                    const unsigned a = (w >> 12) & 7u;
                    dst[0] = e4((w >> 8) & 15u);
                    dst[1] = e4((w >> 4) & 15u);
                    dst[2] = e4(w & 15u);
                    dst[3] = static_cast<std::uint8_t>((a << 5) | (a << 2) | (a >> 1));
                }
            } else { // format == 6 (RGBA8)
                dst[0] = tile[px * 2 + 1];
                dst[1] = tile[32 + px * 2];
                dst[2] = tile[33 + px * 2];
                dst[3] = tile[px * 2];
            }
        }
    }
    return true;
}

} // namespace gcrt::diag
