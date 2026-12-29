// Optional RMCE01 rev 0 ARM64 NEON fast math, no-op unified-memory DC/IC cache loops,
// and race-only bloom skip (adapted from luketucich/mkw-portmaster commit f55cf0a).
// Set MKW_LEGACY_MATH=1 to keep the original guest code, or MKW_KEEP_BLOOM=1 to keep bloom in races.
#pragma once

#include "gcrt/runtime.hpp"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string_view>

#if defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace mkw::fast {

inline bool supports(std::string_view id, unsigned revision, std::string_view executable) {
#if defined(__aarch64__)
    return id == "RMCE01" && revision == 0 &&
           executable == "1b367209919fcc225c74a155dc46f29c5d64b9a2";
#else
    (void)id; (void)revision; (void)executable;
    return false;
#endif
}

inline bool guest_ram_ok(std::uint32_t address, std::uint32_t count) {
    return (address >= 0x80004000u && std::uint64_t(address) + count <= 0x81800000u) ||
           (address >= 0x90000000u && std::uint64_t(address) + count <= 0x94000000u);
}

inline bool race_active() {
    const auto race = gcrt::read32(0x809b8f70u);
    if ((race & 3u) || race < 0x80004000u || race > 0x817fffd4u) return false;
    return gcrt::read32(race) == 0x808aeca0u;
}

template <class Map>
inline void install(Map& wraps) {
    wraps.emplace(0x80199c90u, "MkwFastCopy");
    wraps.emplace(0x80199cc4u, "MkwFastConcat");
    wraps.emplace(0x8019a87cu, "MkwFastVec");
    // SDK cache flush/invalidate loops are no-ops under the translator's unified memory model.
    // Never skip DCZeroRange or copy loops.
    for (auto pc : {0x801a1560u, 0x801a158cu, 0x801a15bcu, 0x801a15ecu, 0x801a1618u, 0x801a1670u}) {
        wraps.emplace(pc, "MkwCoherent");
    }
    wraps.emplace(0x8021cc20u, "MkwBloom");
}

#if defined(__aarch64__)
namespace mat {
using V = float32x4_t;
inline V row(unsigned a) {
    return vreinterpretq_f32_u8(vrev32q_u8(vld1q_u8(gcrt::host(a))));
}
inline void put(unsigned a, V v) {
    vst1q_u8(gcrt::host(a), vrev32q_u8(vreinterpretq_u8_f32(v)));
}
inline V product(V a, V x, V y, V z) {
    V t = vmulq_laneq_f32(x, a, 0);
    t = vfmaq_laneq_f32(t, y, a, 1);
    t = vfmaq_laneq_f32(t, z, a, 2);
    // The final paired multiply-add touches only Z and W; touching X/Y would alter zero sign bits.
    V out = vfmaq_laneq_f32(t, (V{0, 0, 0, 1}), a, 3);
    return vcombine_f32(vget_low_f32(t), vget_high_f32(out));
}
inline void concat(unsigned a, unsigned b, unsigned dst) {
    V x = row(b), y = row(b + 16), z = row(b + 32);
    V p = product(row(a), x, y, z);
    V q = product(row(a + 16), x, y, z);
    V r = product(row(a + 32), x, y, z);
    put(dst, p);
    put(dst + 16, q);
    put(dst + 32, r);
}
inline void vector(unsigned a, unsigned b, unsigned dst) {
    V x = row(a), y = row(a + 16), z = row(a + 32);
    auto lo = vtrnq_f32(x, y), hi = vtrnq_f32(z, vdupq_n_f32(0));
    V p = vcombine_f32(vget_low_f32(lo.val[0]), vget_low_f32(hi.val[0]));
    V q = vcombine_f32(vget_low_f32(lo.val[1]), vget_low_f32(hi.val[1]));
    V r = vcombine_f32(vget_high_f32(lo.val[0]), vget_high_f32(hi.val[0]));
    V t = vcombine_f32(vget_high_f32(lo.val[1]), vget_high_f32(hi.val[1]));
    // Preserve the SDK's (x + z) + (y + translation) rounding order.
    V v = vmulq_n_f32(p, gc_u2f(gcrt::read32(b)));
    V w = vmulq_n_f32(q, gc_u2f(gcrt::read32(b + 4)));
    v = vfmaq_n_f32(v, r, gc_u2f(gcrt::read32(b + 8)));
    w = vaddq_f32(w, t);
    auto out = vrev32q_u8(vreinterpretq_u8_f32(vaddq_f32(v, w)));
    std::memcpy(gcrt::host(dst), &out, 12);
}
} // namespace mat
#endif

} // namespace mkw::fast

#if defined(__aarch64__)
extern "C" __attribute__((used, visibility("default"))) void wrap_MkwFastConcat(gc_ctx* c, gc_func orig) {
    if (!mkw::fast::guest_ram_ok(c->r[3], 48) || !mkw::fast::guest_ram_ok(c->r[4], 48) ||
        !mkw::fast::guest_ram_ok(c->r[5], 48)) {
        orig(c);
        return;
    }
    mkw::fast::mat::concat(c->r[3], c->r[4], c->r[5]);
}

extern "C" __attribute__((used, visibility("default"))) void wrap_MkwFastCopy(gc_ctx* c, gc_func orig) {
    if (!mkw::fast::guest_ram_ok(c->r[3], 48) || !mkw::fast::guest_ram_ok(c->r[4], 48)) {
        orig(c);
        return;
    }
    std::memmove(gcrt::host(c->r[4]), gcrt::host(c->r[3]), 48);
}

extern "C" __attribute__((used, visibility("default"))) void wrap_MkwFastVec(gc_ctx* c, gc_func orig) {
    if (!mkw::fast::guest_ram_ok(c->r[3], 48) || !mkw::fast::guest_ram_ok(c->r[4], 12) ||
        !mkw::fast::guest_ram_ok(c->r[5], 12)) {
        orig(c);
        return;
    }
    mkw::fast::mat::vector(c->r[3], c->r[4], c->r[5]);
}

extern "C" __attribute__((used, visibility("default"))) void wrap_MkwCoherent(gc_ctx*, gc_func) {}

extern "C" __attribute__((used, visibility("default"))) void wrap_MkwBloom(gc_ctx* c, gc_func orig) {
    static const bool keep_bloom = std::getenv("MKW_KEEP_BLOOM") != nullptr;
    if (keep_bloom || !mkw::fast::race_active()) orig(c);
}
#endif
