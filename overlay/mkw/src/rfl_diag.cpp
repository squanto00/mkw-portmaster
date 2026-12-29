// RMCE01-only diagnostic wrappers for RFL::DrawXlu (0x800c0d80) and RFL::DrawXluCore (0x800c1400).
// Active only when GCRT_GX_LOGCOPIES is set (auto-enabled by copy_diag = on in Launcher Settings).
#include "gcrt/gx.hpp"
#include "gcrt/gx_starlet.hpp"
#include "gcrt/runtime.hpp"

#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

bool valid_guest_va(std::uint32_t va, std::uint32_t bytes) {
    const std::uint32_t hi = va >> 28;
    return (hi == 8 || hi == 9 || hi == 0xc || hi == 0xd) && (va & 3u) == 0 && gcrt::phys_ok(va, bytes);
}

void read_words(std::uint32_t va, std::uint32_t* out, unsigned count) {
    for (unsigned i = 0; i < count; ++i) out[i] = gcrt::read32(va + i * 4);
}

std::uint32_t fnv1a_words(const std::uint32_t* w, unsigned count) {
    std::uint32_t h = 2166136261u;
    for (unsigned i = 0; i < count; ++i) {
        h ^= w[i];
        h *= 16777619u;
    }
    return h;
}

void format_words(const std::uint32_t* w, unsigned count, char* buf, std::size_t buf_size) {
    std::size_t off = 0;
    for (unsigned i = 0; i < count && off + 10 < buf_size; ++i) {
        const int n = std::snprintf(buf + off, buf_size - off, "%s%08x", i ? " " : "", w[i]);
        if (n <= 0) break;
        off += static_cast<std::size_t>(n);
    }
}

struct XluFrame {
    bool active = false;
    std::uint32_t lr = 0;
    std::uint32_t r3 = 0, r4 = 0, r5 = 0, r6 = 0;
};

thread_local XluFrame g_xlu;

struct HashCache {
    std::uint32_t addr = 0;
    std::uint32_t hash = 0;
    bool valid = false;
};

void log_ptr_snapshot(const char* label, std::uint32_t addr, unsigned word_count,
                      HashCache* cache, unsigned cache_cap) {
    if (!valid_guest_va(addr, word_count * 4)) return;
    std::uint32_t words[64] = {};
    const unsigned n = word_count > 64 ? 64 : word_count;
    read_words(addr, words, n);
    const std::uint32_t h = fnv1a_words(words, n);
    bool seen = false;
    unsigned slot = 0;
    for (unsigned i = 0; i < cache_cap; ++i) {
        if (cache[i].valid && cache[i].addr == addr) {
            slot = i;
            seen = (cache[i].hash == h);
            break;
        }
        if (!cache[i].valid) slot = i;
    }
    if (seen) return;
    cache[slot] = {addr, h, true};
    char hex[200];
    for (unsigned off = 0; off < n; off += 16) {
        const unsigned chunk = (n - off > 16) ? 16 : (n - off);
        format_words(words + off, chunk, hex, sizeof hex);
        gcrt::log("  %s=%08x[%02x..%02x]: %s\n", label, addr, off * 4, off * 4 + chunk * 4 - 1, hex);
    }
}

} // namespace

extern "C" __attribute__((visibility("default"), used)) void wrap_RFLDrawXlu(gc_ctx* c, gc_func run) {
    const XluFrame prev = g_xlu;
    g_xlu = {true, c->lr, c->r[3], c->r[4], c->r[5], c->r[6]};
    run(c);
    g_xlu = prev;
}

extern "C" __attribute__((visibility("default"), used)) void wrap_RFLDrawXluCore(gc_ctx* c, gc_func run) {
    static const bool enabled = std::getenv("GCRT_GX_LOGCOPIES") != nullptr;
    static unsigned total_checked = 0;
    static unsigned drawn_logs = 0;
    static unsigned empty_logs = 0;
    static HashCache res_cache[8] = {};
    static HashCache texobj_cache[8] = {};
    if (!enabled || (drawn_logs >= 120 && empty_logs >= 20) || total_checked >= 400) {
        run(c);
        return;
    }
    ++total_checked;
    const XluFrame outer = g_xlu;
    const std::uint32_t core_lr = c->lr;
    const std::uint32_t r2 = c->r[2], r13 = c->r[13];
    const std::uint32_t r3 = c->r[3], r4 = c->r[4], r5 = c->r[5], r6 = c->r[6], r7 = c->r[7];
    std::uint32_t cr_in = 0;
    for (unsigned i = 0; i < 32; ++i) cr_in = (cr_in << 1) | (c->cr[i] & 1u);
    const std::uint32_t fpscr_in = c->fpscr;
    const std::uint32_t gp_before = gc_gp.fill;

    std::uint32_t r3_before[64] = {};
    const bool r3_ok = valid_guest_va(r3, sizeof r3_before);
    const bool r3_half_ok = !r3_ok && valid_guest_va(r3, 128);
    if (r3_ok) read_words(r3, r3_before, 64);
    else if (r3_half_ok) read_words(r3, r3_before, 32);

    std::uint32_t r4_before[16] = {};
    const bool r4_ok = valid_guest_va(r4, sizeof r4_before);
    if (r4_ok) read_words(r4, r4_before, 16);

    const std::uint32_t res_ptr = (r3_ok || r3_half_ok) ? r3_before[0x68 / 4] : 0;
    const std::uint32_t texobj_ptr = (r3_ok || r3_half_ok) ? r3_before[0x6c / 4] : 0;
    const std::uint32_t texdata_ptr = (r3_ok || r3_half_ok) ? r3_before[0x70 / 4] : 0;

    std::uint32_t res_words[64] = {};
    const bool res_ok = valid_guest_va(res_ptr, sizeof res_words);
    if (res_ok) read_words(res_ptr, res_words, 64);
    const std::uint32_t res_hash = res_ok ? fnv1a_words(res_words, 64) : 0;

    std::uint32_t texobj_words[16] = {};
    const bool texobj_ok = valid_guest_va(texobj_ptr, sizeof texobj_words);
    if (texobj_ok) read_words(texobj_ptr, texobj_words, 16);
    const std::uint32_t texobj_hash = texobj_ok ? fnv1a_words(texobj_words, 16) : 0;

    std::uint32_t texdata_words[16] = {};
    const bool texdata_ok = valid_guest_va(texdata_ptr, sizeof texdata_words);
    if (texdata_ok) read_words(texdata_ptr, texdata_words, 16);
    const std::uint32_t texdata_hash = texdata_ok ? fnv1a_words(texdata_words, 16) : 0;

    gcrt::gx_drain();
    const gcrt::MiiDrawCounts before = gcrt::mii_draw_counts();
    run(c);
    const std::uint32_t gp_after = gc_gp.fill;
    gcrt::gx_drain();
    const gcrt::MiiDrawCounts after = gcrt::mii_draw_counts();

    const std::uint64_t d_mask = after.mask - before.mask;
    const std::uint64_t d_nl = after.noseline - before.noseline;
    const std::uint64_t d_gl = after.glasses - before.glasses;
    const bool any = (d_mask | d_nl | d_gl) != 0;
    if (any) {
        if (drawn_logs >= 120) return;
        ++drawn_logs;
    } else {
        if (empty_logs >= 20) return;
        ++empty_logs;
    }

    gcrt::log("rfl_xlu #%u f=%llu d=%llu..%llu from_xlu=%d core_lr=%08x r3=%08x r4=%08x r5=%08x r6=%08x r7=%08x r2=%08x r13=%08x cr=%08x fpscr=%08x gp=%u->%u res_h=%08x tobj_h=%08x tdat_h=%08x -> mask=%llu nl=%llu gl=%llu (m=%08x nl=%08x gl=%08x)\n",
              any ? drawn_logs : empty_logs,
              static_cast<unsigned long long>(after.frame),
              static_cast<unsigned long long>(before.draws),
              static_cast<unsigned long long>(after.draws),
              outer.active ? 1 : 0, core_lr, r3, r4, r5, r6, r7,
              r2, r13, cr_in, fpscr_in, gp_before, gp_after,
              res_hash, texobj_hash, texdata_hash,
              static_cast<unsigned long long>(d_mask),
              static_cast<unsigned long long>(d_nl),
              static_cast<unsigned long long>(d_gl),
              after.last_mask_addr, after.last_noseline_addr, after.last_glasses_addr);

    char hex[200];
    if (r3_ok || r3_half_ok) {
        format_words(r3_before + 24, 8, hex, sizeof hex);
        gcrt::log("  r3[60..7f]: %s\n", hex);
        if (r3_ok) {
            format_words(r3_before + 32, 16, hex, sizeof hex);
            gcrt::log("  r3[80..bf]: %s\n", hex);
            format_words(r3_before + 48, 16, hex, sizeof hex);
            gcrt::log("  r3[c0..ff]: %s\n", hex);
        }
    }
    if (r4_ok) {
        format_words(r4_before, 16, hex, sizeof hex);
        gcrt::log("  r4[00..3f]: %s\n", hex);
    }
    if (res_ok) log_ptr_snapshot("res", res_ptr, 64, res_cache, 8);
    if (texobj_ok) log_ptr_snapshot("tobj", texobj_ptr, 16, texobj_cache, 8);
    if (r3_ok || r3_half_ok) {
        const unsigned wc = r3_ok ? 64 : 32;
        std::uint32_t r3_after[64];
        read_words(r3, r3_after, wc);
        std::size_t off = 0;
        hex[0] = '\0';
        for (unsigned i = 0; i < wc && off + 24 < sizeof hex; ++i) {
            if (r3_after[i] != r3_before[i]) {
                const int n = std::snprintf(hex + off, sizeof hex - off, "%s+%02x:%08x->%08x",
                                            off ? " " : "", i * 4, r3_before[i], r3_after[i]);
                if (n > 0) off += static_cast<std::size_t>(n);
            }
        }
        if (off) gcrt::log("  r3_changed: %s\n", hex);
    }
}
