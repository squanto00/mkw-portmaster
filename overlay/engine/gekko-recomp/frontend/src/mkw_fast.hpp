// Multi-region rev 0 ARM64 NEON fast math, no-op unified-memory DC/IC cache loops,
// race-only bloom skip (adapted from luketucich/mkw-portmaster commit f55cf0a), and
// optional native THPVideoDecode acceleration (mkw_thp.hpp).
// Region offsets for RMCP01/RMCJ01/RMCK01 cross-checked against mkw-sp port.py and rr-pulsar versions.txt.
// Set MKW_LEGACY_MATH=1 to keep original math/cache/bloom code, MKW_KEEP_BLOOM=1 to keep bloom in races,
// or MKW_LEGACY_VIDEO=1 to keep the guest THP JPEG decoder.
#pragma once

#include "gcrt/runtime.hpp"
#include "mkw_thp.hpp"

#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string_view>

#if defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace mkw::fast {

struct RegionProfile {
    const char* id;
    unsigned revision;
    const char* sha1;
    std::uint32_t mtx_copy;
    std::uint32_t mtx_concat;
    std::uint32_t mtx_vec;
    std::uint32_t dc_inval;
    std::uint32_t dc_flush;
    std::uint32_t dc_store;
    std::uint32_t dc_flush_ns;
    std::uint32_t dc_store_ns;
    std::uint32_t ic_inval;
    std::uint32_t thp_decode;
    std::uint32_t bloom_draw;
    std::uint32_t race_mgr;
    std::uint32_t race_vtable;   // exact vtable check when nonzero (RMCE01)
    std::uint32_t rel_data_lo;   // .rel .data bounds check when race_vtable == 0
    std::uint32_t rel_data_hi;
};

inline constexpr RegionProfile kProfiles[] = {
    {
        "RMCE01", 0, "1b367209919fcc225c74a155dc46f29c5d64b9a2",
        0x80199c90u, 0x80199cc4u, 0x8019a87cu,
        0x801a1560u, 0x801a158cu, 0x801a15bcu, 0x801a15ecu, 0x801a1618u, 0x801a1670u,
        0x801b3b0cu, 0x8021cc20u,
        0x809b8f70u, 0x808aeca0u, 0u, 0u,
    },
    {
        "RMCP01", 0, "ac7d72448630ade7655fc8bc5fd7a6543cb53a49",
        0x80199d30u, 0x80199d64u, 0x8019a91cu,
        0x801a1600u, 0x801a162cu, 0x801a165cu, 0x801a168cu, 0x801a16b8u, 0x801a1710u,
        0x801b3bacu, 0x8021ccc0u,
        0x809bd730u, 0u, 0x808b2bd0u, 0x808dd3d4u,
    },
    {
        "RMCJ01", 0, "3bf9be2e650eaee2dab3b3debc2dc6df7f840c47",
        0x80199c50u, 0x80199c84u, 0x8019a83cu,
        0x801a1520u, 0x801a154cu, 0x801a157cu, 0x801a15acu, 0x801a15d8u, 0x801a1630u,
        0x801b3accu, 0x8021cbe0u,
        0x809bc790u, 0u, 0x808b1d30u, 0x808dc524u,
    },
    {
        "RMCK01", 0, "d88646750f67635e17911cf96920fb28c98e6dfe",
        0x8019a08cu, 0x8019a0c0u, 0x8019ac78u,
        0x801a195cu, 0x801a1988u, 0x801a19b8u, 0x801a19e8u, 0x801a1a14u, 0x801a1a6cu,
        0x801b3f08u, 0x8021d034u,
        0x809abd70u, 0u, 0x808a1030u, 0x808cb86cu,
    },
};

inline const RegionProfile*& active_profile_slot() {
    static const RegionProfile* p = nullptr;
    return p;
}

inline const RegionProfile* find_profile(std::string_view id, unsigned revision, std::string_view executable) {
    for (const auto& p : kProfiles) {
        if (id == p.id && revision == p.revision && executable == p.sha1) return &p;
    }
    return nullptr;
}

inline bool supports_math(std::string_view id, unsigned revision, std::string_view executable) {
#if defined(__aarch64__)
    return find_profile(id, revision, executable) != nullptr;
#else
    (void)id; (void)revision; (void)executable;
    return false;
#endif
}

inline bool supports_video(std::string_view id, unsigned revision, std::string_view executable) {
    return find_profile(id, revision, executable) != nullptr;
}

inline void set_active_profile(const RegionProfile* p) {
    active_profile_slot() = p;
}

inline bool guest_ram_ok(std::uint32_t address, std::uint32_t count) {
    return (address >= 0x80004000u && std::uint64_t(address) + count <= 0x81800000u) ||
           (address >= 0x90000000u && std::uint64_t(address) + count <= 0x94000000u);
}

inline bool race_active() {
    const RegionProfile* p = active_profile_slot();
    if (!p) return false;
    const auto race = gcrt::read32(p->race_mgr);
    if ((race & 3u) || race < 0x80004000u || race > 0x817fffd4u) return false;
    const auto vt = gcrt::read32(race);
    if (p->race_vtable) return vt == p->race_vtable;
    return vt >= p->rel_data_lo && vt < p->rel_data_hi;
}

template <class Map>
inline void install(Map& wraps, const RegionProfile& p, bool fast_math, bool fast_video) {
    if (fast_math) {
        wraps.emplace(p.mtx_copy, "MkwFastCopy");
        wraps.emplace(p.mtx_concat, "MkwFastConcat");
        wraps.emplace(p.mtx_vec, "MkwFastVec");
        // SDK cache flush/invalidate loops are no-ops under the translator's unified memory model.
        // Never skip DCZeroRange or copy loops.
        for (auto pc : {p.dc_inval, p.dc_flush, p.dc_store, p.dc_flush_ns, p.dc_store_ns, p.ic_inval}) {
            wraps.emplace(pc, "MkwCoherent");
        }
        wraps.emplace(p.bloom_draw, "MkwBloom");
    }
    if (fast_video) {
        wraps.emplace(p.thp_decode, "MkwThpDecode");
    }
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
